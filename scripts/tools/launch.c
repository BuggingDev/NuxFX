// SPDX-License-Identifier: GPL-3.0-or-later
// Warm After Effects' startup files in the page cache, then become Wine.
// The page read-ahead runs in a short-lived child so it never delays exec.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <signal.h>
#include <unistd.h>
#include "images.h"
#include "startup_pages.h"

void configure_gpu(void);
int probe_gpu(void);
void watch_playback(pid_t pid);
int preferences_current(int argc, char **argv);

static unsigned long setting(const char *key, unsigned long fallback, unsigned long limit)
{
    const char *s = getenv(key);
    if (!s || !*s) return fallback;
    char *end;
    errno = 0;
    unsigned long n = strtoul(s, &end, 10);
    return errno || *end || n > limit ? fallback : n;
}

static off_t prefetch_file(const char *path, off_t budget)
{
    if (budget <= 0) return 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    if (fd < 0) return 0;
    off_t used = 0;
    struct stat st;
    // Wine maps the module cache in place of the file when it has a copy.
    const char *images = getenv("AEGNUX_IMAGE_DIR");
    if (images && *images && !fstat(fd, &st)) {
        char copy[PATH_MAX], name[IMAGE_NAME];
        image_name(name, &st);
        int n = snprintf(copy, sizeof(copy), "%s/%s", images, name);
        int cached = n > 0 && n < (int)sizeof(copy) ? open(copy, O_RDONLY | O_CLOEXEC | O_NOFOLLOW) : -1;
        if (cached >= 0) { close(fd); fd = cached; }
    }
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0) {
        off_t bytes = st.st_size < budget ? st.st_size : budget;
        // Linux can silently cap each WILLNEED at the device read-ahead
        // limit. Submit bounded ranges instead of losing the rest of a DLL.
        while (used < bytes) {
            off_t chunk = bytes - used;
            if (chunk > 256 * 1024) chunk = 256 * 1024;
            if (posix_fadvise(fd, used, chunk, POSIX_FADV_WILLNEED)) break;
            used += chunk;
        }
    }
    close(fd);
    return used;
}

static off_t warm_start(off_t budget)
{
    off_t remaining = budget;
    // Core modules first. Never walk project media or presets.
    const char *modules[] = { "AfterFX.exe", "AfterFXLib.dll", "dvacore.dll",
                              "dvaui.dll", "dvawme.dll", "AdobeOwl.dll", NULL };
    for (int i = 0; modules[i] && remaining > 0; ++i)
        remaining -= prefetch_file(modules[i], remaining);
    return budget - remaining;
}

static int wanted(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && (!strcasecmp(dot, ".aex") || !strcasecmp(dot, ".dll") ||
                   !strcasecmp(dot, ".prm"));
}

// Queue sequential reads of plug-in files. The directory depth and the number
// of visited entries are bounded so a large or unusual tree cannot stall launch.
static void prefetch_tree(const char *dir, off_t *budget, int depth,
                          unsigned *seen)
{
    if (*budget <= 0 || depth < 0 || *seen > 4000) return;
    int fd = open(dir, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return;
    DIR *d = fdopendir(fd);
    if (!d) { close(fd); return; }
    struct dirent *ent;
    while (*budget > 0 && *seen < 4000 && (ent = readdir(d))) {
        if (!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, "..")) continue;
        ++*seen;
        unsigned char type = ent->d_type;
        if (type == DT_UNKNOWN) {
            struct stat st;
            if (fstatat(fd, ent->d_name, &st, AT_SYMLINK_NOFOLLOW)) continue;
            type = IFTODT(st.st_mode);
        }
        if (type != DT_DIR && (type != DT_REG || !wanted(ent->d_name))) continue;
        char path[PATH_MAX];
        int n = snprintf(path, sizeof path, "%s/%s", dir, ent->d_name);
        if (n < 0 || n >= (int)sizeof path) continue;
        if (type == DT_DIR) {
            if (depth > 0) prefetch_tree(path, budget, depth - 1, seen);
        } else {
            *budget -= prefetch_file(path, *budget);
        }
    }
    closedir(d);
}

// Runs after fork while Wine starts. The budget is the same read-ahead setting,
// applied to the shared MediaCore effects and After Effects' own plug-ins.
static void prefetch_plugins(off_t budget)
{
    if (budget <= 0) return;
    unsigned seen = 0;
    const char *media = getenv("AEGNUX_MEDIA_CORE");
    if (media && *media) prefetch_tree(media, &budget, 4, &seen);
    if (budget > 0) prefetch_tree("Plug-ins", &budget, 4, &seen);
}

// 0 when unknown.
static off_t available_memory(void)
{
    FILE *f = fopen("/proc/meminfo", "re");
    char line[128];
    unsigned long kib = 0;
    while (f && fgets(line, sizeof line, f)) if (sscanf(line, "MemAvailable: %lu kB", &kib) == 1) break;
    if (f) fclose(f);
    return (off_t)kib * 1024;
}

// Leave the RAM preview cache and other applications room on a busy system.
static off_t read_budget(void)
{
    off_t budget = (off_t)setting("AEGNUX_PREFETCH_MB", 64, 1024) << 20, available = available_memory();
    if (!available) return budget;
    off_t cap = available < (1L << 30) ? 0 : available / 16;
    return budget > cap ? cap : budget;
}

// These pages are read by the start in any case, so they may take more of the free memory.
static off_t list_budget(void)
{
    off_t cap = available_memory() / 4;
    return cap > (3L << 30) ? 3L << 30 : cap;
}

static int follow_parent(const char *arg)
{
    char *end;
    long parent = strtol(arg, &end, 10);
    if (*end || parent <= 1 || parent > INT_MAX) return 0;
    return !prctl(PR_SET_PDEATHSIG, SIGTERM) && getppid() == parent;
}

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    if (!strcmp(argv[1], "--gpu")) return probe_gpu();
    if (!strcmp(argv[1], "--prefs-current")) return preferences_current(argc - 2, argv + 2);
    if (!strcmp(argv[1], "--watch")) {
        if (argc != 4 || !follow_parent(argv[2])) return 2;
        char *end;
        long pid = strtol(argv[3], &end, 10);
        if (*end || pid <= 1 || pid > INT_MAX) return 2;
        watch_playback((pid_t)pid);
        return 0;
    }
    // --settle PARENT SCOPE|- [LIST FOLDERS...]: when the start is over, note the pages it needed and lower the priority
    // that it has over other applications. A larger share of the processor stays (the usual one is 100):
    // with twice as much work as cores, previews showed 9 to 11 frames a second without it and 16 to 21 with it.
    if (!strcmp(argv[1], "--settle")) {
        if (argc < 4 || !follow_parent(argv[2])) return 2;
        sleep(30);
        setpriority(PRIO_PROCESS, 0, 10);
        if (argc > 5) pages_record(argv[4], argv + 5);
        if (!strcmp(argv[3], "-")) return 0;
        execlp("systemctl", "systemctl", "--user", "--quiet", "set-property", "--runtime", argv[3],
               "CPUWeight=1000", "IOWeight=100", (char *)NULL);
        return 127;
    }
    if (!strcmp(argv[1], "--prefetch")) {
        if (argc < 3 || !follow_parent(argv[2])) return 2;
        // Former strategy:
        // Double fork: the worker is reaped by init and never becomes a
        // zombie of the Wine process after this process execs.
        // The shell now owns and reaps this worker even on interrupted starts.
        prctl(PR_SET_NAME, "nuxfx-prefetch", 0, 0, 0);
        setpriority(PRIO_PROCESS, 0, 10);
        alarm(5);
        // The list of an earlier start says exactly what to read (--prefetch PARENT LIST FOLDERS...).
        if (argc > 4 && setting("AEGNUX_PREFETCH_MB", 64, 1024) && pages_read(argv[3], list_budget(), argv + 4) >= 0) return 0;
        off_t budget = read_budget();
        off_t core = budget * 3 / 4;
        budget -= warm_start(core < (128L << 20) ? core : (128L << 20));
        prefetch_plugins(budget);
        return 0;
    }
    unsigned long slack = setting("AEGNUX_TIMER_SLACK_NS", 1, 1000000000);
    if (slack && prctl(PR_SET_TIMERSLACK, slack, 0L, 0L, 0L)) perror("PR_SET_TIMERSLACK");
    configure_gpu();
    execvp(argv[1], argv + 1);
    perror(argv[1]);
    return 127;
}
