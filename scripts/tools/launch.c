// SPDX-License-Identifier: GPL-3.0-or-later
// Apply scheduling hints only to the process about to become Wine. No daemon.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

static unsigned long setting(const char *key, unsigned long fallback, unsigned long limit)
{
    const char *s = getenv(key);
    if (!s || !*s) return fallback;
    char *end;
    errno = 0;
    unsigned long n = strtoul(s, &end, 10);
    return errno || *end || n > limit ? fallback : n;
}

static void warm_start(off_t budget)
{
    // Queue sequential reads of startup modules. Never walk project media or plug-in trees.
    const char *modules[] = { "AfterFX.exe", "AfterFXLib.dll", "dvacore.dll",
                              "dvaui.dll", "dvawme.dll", "AdobeOwl.dll", NULL };
    for (int i = 0; modules[i] && budget > 0; ++i) {
        int fd = open(modules[i], O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
        if (fd < 0) continue;
        struct stat st;
        if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size > 0) {
            off_t bytes = st.st_size < budget ? st.st_size : budget;
            if (!posix_fadvise(fd, 0, bytes, POSIX_FADV_WILLNEED)) budget -= bytes;
        }
        close(fd);
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    unsigned long slack = setting("AEGNUX_TIMER_SLACK_NS", 1, 1000000000);
    if (slack && prctl(PR_SET_TIMERSLACK, slack, 0L, 0L, 0L)) perror("PR_SET_TIMERSLACK");
    warm_start((off_t)setting("AEGNUX_PREFETCH_MB", 64, 256) << 20);
    execvp(argv[1], argv + 1);
    perror(argv[1]);
    return 127;
}
