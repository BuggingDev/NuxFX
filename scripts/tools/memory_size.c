// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// LD_PRELOAD library for Wine. After Effects fills the memory it finds with preview frames, all but what its preferences
// leave to other programs (3 GB of 32), however much those hold, and the kernel then swaps. This library reports
// NUXFX_MEMORY_MB as the size of the memory (never more than there is) where Wine asks for it: sysinfo(), sysconf() and
// /proc/meminfo. Frames that do not fit stay in After Effects' disk cache.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/sysinfo.h>
#include <unistd.h>

#define PAGE_KB 4
#define EXPORT __attribute__((visibility("default")))

// In KiB, 0 without a limit
static unsigned long long limit(void)
{
    const char *text = getenv("NUXFX_MEMORY_MB");
    char *end;
    if (!text || *text < '0' || *text > '9') return 0;
    unsigned long long mb = strtoull(text, &end, 10);
    return *end || mb > 1ull << 40 ? 0 : mb << 10;
}

// What is left of the limit in KiB: this program's own memory counts as used, or it would never see itself grow.
static unsigned long long left(unsigned long long most)
{
    unsigned long long size, resident, shared, used = 0;
    FILE *file = fopen("/proc/self/statm", "re");
    if (file) {
        if (fscanf(file, "%llu %llu %llu", &size, &resident, &shared) == 3) used = (resident - shared) * PAGE_KB;
        fclose(file);
    }
    return used < most ? most - used : 0;
}

EXPORT int sysinfo(struct sysinfo *info)
{
    int (*next)(struct sysinfo *) = dlsym(RTLD_NEXT, "sysinfo");
    int result = next(info);
    unsigned long long units = info && info->mem_unit ? (limit() << 10) / info->mem_unit : 0;
    if (result || !units) return result;
    if (info->totalram > units) info->totalram = units;
    units = (left(limit()) << 10) / info->mem_unit;
    if (info->freeram > units) info->freeram = units;
    return 0;
}

EXPORT long sysconf(int name)
{
    static long (*next)(int);
    if (!next) next = dlsym(RTLD_NEXT, "sysconf");
    long value = next(name);
    if (name != _SC_PHYS_PAGES && name != _SC_AVPHYS_PAGES) return value;
    unsigned long long most = limit();
    if (!most) return value;
    long pages = (name == _SC_PHYS_PAGES ? most : left(most)) / PAGE_KB;
    return value > pages ? pages : value;
}

static FILE *meminfo(FILE *real)
{
    unsigned long long most = limit(), unused, size;
    if (!real || !most) return real;
    int fd = memfd_create("meminfo", MFD_CLOEXEC);
    FILE *copy = fd < 0 ? NULL : fdopen(fd, "w+");
    if (!copy) {
        if (fd >= 0) close(fd);
        return real;
    }
    char line[256], name[64];
    unused = left(most);
    while (fgets(line, sizeof line, real)) {
        int known = sscanf(line, "%63[^:]: %llu", name, &size) == 2;
        if (known && !strcmp(name, "MemTotal") && size > most)
            fprintf(copy, "%s: %llu kB\n", name, most);
        else if (known && (!strcmp(name, "MemFree") || !strcmp(name, "MemAvailable")) && size > unused)
            fprintf(copy, "%s: %llu kB\n", name, unused);
        else
            fputs(line, copy);
    }
    fclose(real);
    rewind(copy);
    return copy;
}

#define OPEN(function) \
    EXPORT FILE *function(const char *path, const char *mode) \
    { \
        static FILE *(*next)(const char *, const char *); \
        if (!next) next = dlsym(RTLD_NEXT, #function); \
        FILE *file = next(path, mode); \
        return path && *mode == 'r' && !strcmp(path, "/proc/meminfo") ? meminfo(file) : file; \
    }
OPEN(fopen)
OPEN(fopen64)
