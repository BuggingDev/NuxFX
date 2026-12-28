// SPDX-License-Identifier: GPL-3.0-or-later
// Apply CPU hints only to latency-sensitive threads of this editor process.
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/sched.h>
#include <linux/sched/types.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

static int read_name(int dir, const char *path, char name[32])
{
    int fd = openat(dir, path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    ssize_t n = read(fd, name, 31);
    close(fd);
    if (n <= 0) return 0;
    name[n] = 0;
    name[strcspn(name, "\n")] = 0;
    return 1;
}

static int priority(const char *name)
{
    if (!strncmp(name, "audio_client", 12) || !strcmp(name, "winmm_devices")) return -11;
    if (!strcmp(name, "ML::PlayModuleT") || !strcmp(name, "Display Thread") ||
        !strcmp(name, "AR::AudioPrefet") || !strcmp(name, "dxvk-cs")) return -6;
    if (!strcmp(name, "AsyncDisplaySur") || !strcmp(name, "dxvk-submit") ||
        !strcmp(name, "dxvk-queue") ||
        !strcmp(name, "vkd3d_queue") || !strcmp(name, "vkd3d_fence") ||
        !strcmp(name, "gdiplus_flush")) return -5;
    return 0;
}

static void hint(int tid, const char *name, int target)
{
    // Keep kernel policy and existing higher priorities. Neither operation
    // requires realtime scheduling. A denied hint must not block playback.
    errno = 0;
    int current = getpriority(PRIO_PROCESS, tid);
    if (errno) return;
    if (current > target && !setpriority(PRIO_PROCESS, tid, target)) current = target;
    int applied = 0;
#if defined(SYS_sched_setattr) && defined(SCHED_FLAG_UTIL_CLAMP_MIN)
    struct sched_attr attr = { .size = sizeof attr };
    unsigned floor = target == -6 ? 768 : 512;
    if (!syscall(SYS_sched_getattr, tid, &attr, sizeof attr, 0) &&
        attr.sched_policy == SCHED_NORMAL && attr.sched_util_min < floor &&
        attr.sched_util_max >= floor) {
        // Request a shorter slice on kernels supporting per-task slices.
        // Retry just the utilization hint if the kernel refuses the slice.
        attr.sched_flags |= SCHED_FLAG_KEEP_POLICY | SCHED_FLAG_UTIL_CLAMP_MIN;
        attr.sched_util_min = floor;
        if (attr.sched_runtime > 500000) attr.sched_runtime = 500000;
        if (!syscall(SYS_sched_setattr, tid, &attr, 0)) {
            applied = (int)floor;
        } else {
            attr.sched_flags = SCHED_FLAG_KEEP_ALL | SCHED_FLAG_UTIL_CLAMP_MIN;
            if (!syscall(SYS_sched_setattr, tid, &attr, 0)) applied = (int)floor;
        }
    }
#endif
    fprintf(stderr, "%d %s nice=%d util_min_hint=%d\n", tid, name, current, applied);
}

// A pidfd prevents a recycled PID from extending the lifetime of the watcher.
// Keep the task directory open so scans cannot follow a recycled PID either.
void watch_playback(pid_t pid)
{
#ifdef SYS_pidfd_open
    int fd = syscall(SYS_pidfd_open, pid, 0);
    if (fd < 0) return;
    struct pollfd event = { .fd = fd, .events = POLLIN };
    char path[64], name[32];
    snprintf(path, sizeof path, "/proc/%d/task", pid);
    DIR *tasks = opendir(path);
    if (!tasks) { close(fd); return; }
    struct { int tid, target; } seen[128] = {0};
    unsigned next = 0;
    for (unsigned round = 0; poll(&event, 1, round < 80 ? 150 : 1000) == 0; ++round) {
        snprintf(path, sizeof path, "%d/comm", pid);
        if (!read_name(dirfd(tasks), path, name)) break;
        if (strcasecmp(name, "AfterFX.exe")) {
            if (round >= 80) break;
            continue;
        }
        rewinddir(tasks);
        struct dirent *entry;
        while ((entry = readdir(tasks))) {
            int tid = atoi(entry->d_name);
            if (tid <= 0) continue;
            snprintf(path, sizeof path, "%d/comm", tid);
            if (!read_name(dirfd(tasks), path, name)) continue;
            int target = tid == pid ? -4 : priority(name);
            if (!target) continue;
            size_t slot = 0;
            while (slot < 128 && seen[slot].tid != tid && seen[slot].tid) ++slot;
            if (slot < 128 && seen[slot].tid == tid && seen[slot].target == target) continue;
            if (slot == 128) slot = next++ % 128;
            hint(tid, name, target);
            seen[slot].tid = tid;
            seen[slot].target = target;
        }
    }
    closedir(tasks);
    close(fd);
#else
    (void)pid;
#endif
}
