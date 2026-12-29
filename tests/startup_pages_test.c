// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// Checks scripts/tools/startup_pages.c with files on a real disk (a tmpfs is always in memory).
#define _GNU_SOURCE
#include "../scripts/tools/startup_pages.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define PAGE 4096
enum { PAGES = 2000 };
static int failures;
static char dir[3900], folder[4000], list[4000], want[4100], one[4100], two[4100];
static void check(int ok, const char *what) { printf("  %s  %s\n", ok ? "ok  " : "FAIL", what); failures += !ok; }

static void create(const char *path, char fill)
{
    static char page[PAGE];
    memset(page, fill, sizeof(page));
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    for (int i = 0; i < PAGES; ++i) if (write(fd, page, PAGE) != PAGE) exit(2);
    fsync(fd);
    close(fd);
}
static void drop(const char *path) { int fd = open(path, O_RDONLY); posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED); close(fd); }
static void touch(const char *path, long page, long count)
{
    static char b[PAGE];
    int fd = open(path, O_RDONLY);
    posix_fadvise(fd, 0, 0, POSIX_FADV_RANDOM);     // no read-ahead: only these pages
    for (long i = 0; i < count; ++i) if (pread(fd, b, PAGE, (page + i) * PAGE) != PAGE) exit(2);
    close(fd);
}
static int resident(const char *path, long page, long count)
{
    static unsigned char v[PAGES];
    int fd = open(path, O_RDONLY), n = 0;
    void *m = mmap(NULL, PAGES * PAGE, PROT_READ, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED || mincore(m, PAGES * PAGE, v)) exit(2);
    for (long i = page; i < page + count; ++i) n += v[i] & 1;
    munmap(m, PAGES * PAGE);
    close(fd);
    return n;
}
// Each call runs in a process of its own, as in the launcher.
static long run(int record, off_t budget)
{
    char *roots[] = {folder, "/nonexistent/folder", NULL};
    int channel[2];
    long result = -99;
    if (pipe(channel)) exit(2);
    if (!fork()) {
        long r = record ? pages_record(list, roots) : (long)pages_read(list, budget, roots);
        _exit(write(channel[1], &r, sizeof(r)) != sizeof(r));
    }
    close(channel[1]);
    int status;
    wait(&status);
    if (read(channel[0], &result, sizeof(result)) != sizeof(result) || status) result = -99;
    close(channel[0]);
    return result;
}
static int settled(const char *path, long page, long count) { for (int i = 0; i < 200; ++i) { if (resident(path, page, count) == count) return 1; usleep(10000); } return 0; }
static int exists(const char *path) { return !access(path, F_OK); }

int main(int argc, char **argv)
{
    snprintf(dir, sizeof(dir), "%s/nuxfx-pages.XXXXXX", argc > 1 ? argv[1] : "/var/tmp");
    if (!mkdtemp(dir)) return 2;
    snprintf(folder, sizeof(folder), "%s/files", dir);
    snprintf(list, sizeof(list), "%s/startup.pages", dir);
    snprintf(want, sizeof(want), "%s.wanted", list);
    snprintf(one, sizeof(one), "%s/one file", folder);
    snprintf(two, sizeof(two), "%s/two", folder);
    mkdir(folder, 0700);
    create(one, 1);
    create(two, 2);
    const off_t all = 1 << 30;
    check(run(0, all) == -1 && !exists(want), "a start with the files in memory does not ask for a list");
    check(run(1, 0) == -1 && !exists(list), "no list is written when none was asked for");
    drop(one); drop(two);
    if (resident(one, 0, PAGES)) { puts("  SKIP  the file system keeps the files in memory"); goto end; }
    check(run(0, all) == -1 && exists(want), "a start from disk asks for a list");
    touch(one, 100, 50); touch(one, 152, 8); touch(two, 1990, 10);
    check(!run(1, 0) && exists(list) && !exists(want), "the list is written once");
    struct stat st;
    check(!stat(list, &st) && (st.st_mode & 077) == 0, "the list is private");
    drop(one); drop(two);
    check(run(0, all) == 70 * PAGE && !exists(want), "exactly the needed pages are asked for, a small hole included");
    check(settled(one, 100, 60) && settled(two, 1990, 10), "they are read");
    check(resident(one, 400, 1500) == 0 && resident(two, 0, 1900) == 0, "nothing else is read");
    drop(one); drop(two);
    check(run(0, 60 * PAGE) == 60 * PAGE && settled(one, 100, 60) && !resident(two, 1990, 10), "the memory limit is kept");
    create(two, 3);
    drop(one); drop(two);
    check(run(0, all) == 60 * PAGE && exists(want) && !resident(two, 0, PAGES), "a changed file is skipped and a new list is asked for");
    touch(two, 5, 20);
    check(!run(1, 0) && !exists(want), "the new list replaces the old one");
    drop(one); drop(two);
    check(run(0, all) == 80 * PAGE && !exists(want), "it has the changed file");
    FILE *f = fopen(list, "w");
    fputs("nuxfx startup pages 1\n5 5\nf 1 1 relative\nf x\n-1 4\n4 -4\n\nf 1 1 /etc/passwd\n0 99999999999999999\n", f);
    fclose(f);
    check(run(0, all) == -1, "a damaged list is ignored");
end:
    unlink(one); unlink(two); unlink(list); unlink(want); rmdir(folder);
    check(!rmdir(dir), "nothing is left behind");
    puts(failures ? "FAILED" : "PASSED");
    return failures != 0;
}
