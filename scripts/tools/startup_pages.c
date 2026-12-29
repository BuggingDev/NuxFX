// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// The pages that a start of After Effects needs, for the first start after a boot.
//
// Half a minute after a start that began with its files out of memory, the pages of After Effects, its plug-ins, Wine
// and the module cache that are in memory are the ones the start has read. They are written to a list. The next start
// reads them from several threads while Wine loads, instead of one page fault after another. Only the folders given by
// the launcher are looked at, never projects or media.
//
// The list is text: a header, then "f SIZE MTIME PATH" for a file and "FIRST COUNT" (in 4 KiB pages) for its ranges.
#define _GNU_SOURCE
#include "startup_pages.h"
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#define PAGE 4096L
#define HEADER "nuxfx startup pages 1\n"
enum { GAP = 8, THREADS = 6, MAX_RANGES = 200000, COLD_PERCENT = 30 };

struct range { int file; long first, count; };
struct file { char *path; long long size, mtime; int fd; };
static struct range *ranges;
static struct file *files;
static int range_count, file_count, next_range, next_file, stale;
static long pages_total, pages_resident;
static FILE *out;

static long long mtime_of(const struct stat *st) { return st->st_mtim.tv_sec * 1000000000LL + st->st_mtim.tv_nsec; }

// One byte per page of an open file; its lowest bit says that the page is in memory.
static unsigned char *residency(int fd, off_t size, long *count)
{
    *count = (size + PAGE - 1) / PAGE;
    void *map = mmap(NULL, (size_t)size, PROT_READ, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) return NULL;
    unsigned char *v = malloc((size_t)*count);
    if (v && mincore(map, (size_t)size, v)) { free(v); v = NULL; }
    munmap(map, (size_t)size);
    return v;
}

static int visit(const char *path, const struct stat *st, int type, struct FTW *ftw)
{
    (void)ftw;
    if (type != FTW_F || !S_ISREG(st->st_mode) || st->st_size <= 0 || strchr(path, '\n')) return 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return 0;
    long count;
    unsigned char *v = residency(fd, st->st_size, &count);
    close(fd);
    if (!v) return 0;
    int named = 0;
    pages_total += count;
    for (long i = 0; i < count;) {
        if (!(v[i] & 1)) { ++i; continue; }
        // Small holes are read too: one request is cheaper than two.
        long end = i + 1;
        for (long j = i; j < count && j < end + GAP; ++j) if (v[j] & 1) { end = j + 1; ++pages_resident; }
        if (out) {
            if (!named++) fprintf(out, "f %lld %lld %s\n", (long long)st->st_size, mtime_of(st), path);
            fprintf(out, "%ld %ld\n", i, end - i);
        }
        i = end;
    }
    free(v);
    return 0;
}

static void walk(char **roots)
{
    pages_total = pages_resident = 0;
    for (int i = 0; roots[i]; ++i) {
        char real[PATH_MAX];        // the launcher's folders may be links, for example the shared Wine runner
        if (*roots[i] == '/' && realpath(roots[i], real)) nftw(real, visit, 32, FTW_PHYS);
    }
}

static int marker(char *path, const char *list) { return snprintf(path, PATH_MAX, "%s.wanted", list) < PATH_MAX; }

static int load(const char *list)
{
    // Every file of the list is open at the same time.
    struct rlimit limit;
    if (!getrlimit(RLIMIT_NOFILE, &limit)) { limit.rlim_cur = limit.rlim_max; setrlimit(RLIMIT_NOFILE, &limit); }
    FILE *f = fopen(list, "re");
    if (!f) return -1;
    char *line = NULL;
    size_t size = 0;
    ssize_t n = getline(&line, &size, f);
    int ok = n > 0 && !strcmp(line, HEADER);
    ranges = calloc(MAX_RANGES, sizeof(*ranges));
    files = calloc(MAX_RANGES, sizeof(*files));
    while (ok && ranges && files && range_count < MAX_RANGES && (n = getline(&line, &size, f)) > 0) {
        if (line[n - 1] == '\n') line[n - 1] = 0;
        long long bytes, mtime;
        long first, count;
        int at = 0;
        if (sscanf(line, "f %lld %lld %n", &bytes, &mtime, &at) == 2 && at && line[at] == '/' && file_count < MAX_RANGES) {
            char *path = strdup(line + at);
            if (!path) break;
            files[file_count++] = (struct file){path, bytes, mtime, -1};
        } else if (file_count && sscanf(line, "%ld %ld", &first, &count) == 2 && first >= 0 && count > 0 && count < LONG_MAX / PAGE) {
            ranges[range_count++] = (struct range){file_count - 1, first, count};
        }
    }
    free(line);
    fclose(f);
    return ok && range_count ? 0 : -1;
}

static void *open_files(void *unused)
{
    (void)unused;
    for (int i; (i = __atomic_fetch_add(&next_file, 1, __ATOMIC_RELAXED)) < file_count;) {
        struct stat st;
        int fd = open(files[i].path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (fd >= 0 && (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size != files[i].size || mtime_of(&st) != files[i].mtime)) {
            close(fd);
            fd = -1;
        }
        if (fd < 0) __atomic_store_n(&stale, 1, __ATOMIC_RELAXED);
        files[i].fd = fd;
    }
    return NULL;
}

static void *read_ranges(void *unused)
{
    (void)unused;
    for (int i; (i = __atomic_fetch_add(&next_range, 1, __ATOMIC_RELAXED)) < range_count;) {
        int fd = files[ranges[i].file].fd;
        // Linux caps one request at the device's read-ahead size.
        for (long done = 0; done < ranges[i].count; done += 64) {
            long part = ranges[i].count - done < 64 ? ranges[i].count - done : 64;
            if (posix_fadvise(fd, (ranges[i].first + done) * PAGE, part * PAGE, POSIX_FADV_WILLNEED)) break;
        }
    }
    return NULL;
}

static void in_threads(void *(*work)(void *))
{
    pthread_t threads[THREADS];
    int started = 0;
    while (started < THREADS && !pthread_create(&threads[started], NULL, work, NULL)) ++started;
    if (!started) work(NULL);
    while (started) pthread_join(threads[--started], NULL);
}

off_t pages_read(const char *list, off_t budget, char **roots)
{
    char want[PATH_MAX];
    if (!marker(want, list)) return -1;
    int missing = load(list);
    off_t asked = 0;
    if (!missing) in_threads(open_files);
    // Only a start from disk shows which pages are needed.
    if (missing || stale) {
        out = NULL;
        walk(roots);
        if (pages_total && pages_resident * 100 < pages_total * COLD_PERCENT) {
            int fd = open(want, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
            if (fd >= 0) close(fd);
        } else unlink(want);
    }
    if (missing) return -1;
    int kept = 0;
    for (int i = 0; i < range_count && asked + ranges[i].count * PAGE <= budget; ++i) {
        if (files[ranges[i].file].fd < 0) continue;
        asked += ranges[i].count * PAGE;
        ranges[kept++] = ranges[i];
    }
    range_count = kept;
    in_threads(read_ranges);
    return asked;
}

int pages_record(const char *list, char **roots)
{
    char want[PATH_MAX], tmp[PATH_MAX];
    if (!marker(want, list) || unlink(want)) return -1;
    if (snprintf(tmp, sizeof(tmp), "%s.XXXXXX", list) >= (int)sizeof(tmp)) return -1;
    int fd = mkostemp(tmp, O_CLOEXEC);
    if (fd < 0) return -1;
    if (!(out = fdopen(fd, "w"))) { close(fd); unlink(tmp); return -1; }
    fputs(HEADER, out);
    walk(roots);
    int bad = ferror(out) || !pages_resident;
    if (fclose(out) || bad || rename(tmp, list)) { unlink(tmp); return -1; }
    out = NULL;
    return 0;
}
