// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// Fills the module cache (images.h) with the sections that image_map.c missed, and drops copies of files that
// were changed or removed.
//
//   nuxfx-images DIR LIMIT_MIB     update the cache; the total stays below the limit and 4 GiB of the disk stay free
//   nuxfx-images --status DIR      print the number of copies and their size
//   nuxfx-images --verify DIR      compare every copy with its source
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include "images.h"

struct request { char *path; uint64_t offset, length; };
static int cache;               // directory
static char block[1024 * 1024];

static int by_path(const void *a, const void *b)
{
    const struct request *x = a, *y = b;
    int order = strcmp(x->path, y->path);
    if (order) return order;
    return x->offset != y->offset ? (x->offset < y->offset ? -1 : 1) : (x->length > y->length) - (x->length < y->length);
}

static size_t read_requests(const char *name, struct request **list)
{
    int fd = openat(cache, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    FILE *in = fd < 0 ? NULL : fdopen(fd, "r");
    size_t count = 0, room = 0, size = 0;
    char *line = NULL;
    *list = NULL;
    while (in && getline(&line, &size, in) > 0) {
        unsigned long long offset, length;
        int at = 0;
        char *end = strchr(line, '\n');
        if (!end) break;        // a torn last line
        *end = 0;
        if (sscanf(line, "%llx %llx %n", &offset, &length, &at) != 2 || !at || line[at] != '/') continue;
        if (count == room) {
            struct request *more = realloc(*list, (room = room ? 2 * room : 256) * sizeof(**list));
            if (!more) break;
            *list = more;
        }
        struct request *r = &(*list)[count];
        if (!(r->path = strdup(line + at))) break;
        r->offset = offset;
        r->length = length;
        ++count;
    }
    free(line);
    if (in) fclose(in);
    if (count) qsort(*list, count, sizeof(**list), by_path);
    return count;
}

static int read_header(int fd, struct image_header *h, char path[IMAGE_PAGE])
{
    if (pread(fd, h, sizeof(*h), 0) != (ssize_t)sizeof(*h) || memcmp(h->magic, IMAGE_MAGIC, sizeof(h->magic)) ||
        pread(fd, path, IMAGE_PAGE, IMAGE_PAGE) != IMAGE_PAGE || !memchr(path, 0, IMAGE_PAGE)) return -1;
    return 0;
}

static int is_image(const char *name)
{
    size_t n = strlen(name);
    return n > 4 && !strcmp(name + n - 4, ".img");
}

// Counts the copies. With PRUNE, removes those whose source is gone or changed, and files of an interrupted update.
static uint64_t survey(int prune, unsigned *count)
{
    int fd = openat(cache, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *dir = fd < 0 ? NULL : fdopendir(fd);
    struct dirent *ent;
    uint64_t total = 0;
    *count = 0;
    while (dir && (ent = readdir(dir))) {
        if (prune && !strncmp(ent->d_name, "new.", 4)) { unlinkat(cache, ent->d_name, 0); continue; }
        if (!is_image(ent->d_name)) continue;
        int file = openat(cache, ent->d_name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (file < 0) continue;
        struct image_header h;
        struct stat source, st;
        char path[IMAGE_PAGE];
        int valid = !read_header(file, &h, path) && !stat(path, &source) && image_matches(&h, &source);
        if (prune && !valid) unlinkat(cache, ent->d_name, 0);
        else if (!fstat(file, &st)) { total += (uint64_t)st.st_blocks * 512; ++*count; }
        close(file);
    }
    if (dir) closedir(dir);
    return total;
}

static int copy_bytes(int in, int out, uint64_t from, uint64_t to, uint64_t length)
{
    while (length) {
        size_t want = length < sizeof(block) ? (size_t)length : sizeof(block);
        ssize_t got = pread(in, block, want, (off_t)from);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return -1;
        for (ssize_t done = 0; done < got;) {
            ssize_t n = pwrite(out, block + done, (size_t)(got - done), (off_t)to + done);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return -1;
            done += n;
        }
        from += (uint64_t)got;
        to += (uint64_t)got;
        length -= (uint64_t)got;
    }
    return 0;
}

static uint64_t rounded(uint64_t n) { return (n + IMAGE_PAGE - 1) & ~(uint64_t)(IMAGE_PAGE - 1); }

// Adds the sections of LIST (all of one file) to its copy. Returns the bytes added, 0 if nothing was, or -1.
static int64_t add(const struct request *list, size_t count, uint64_t room)
{
    char name[IMAGE_NAME], temporary[32], path[IMAGE_PAGE] = {0}, page[IMAGE_PAGE] = {0};
    struct image_header h = {0};
    struct stat st, after;
    size_t length = strlen(list->path);
    uint64_t old = 0;
    if (length >= sizeof(path)) return 0;
    int in = open(list->path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (in < 0) return 0;
    if (fstat(in, &st) || !S_ISREG(st.st_mode)) { close(in); return 0; }
    image_name(name, &st);
    int previous = openat(cache, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (previous >= 0) {
        if (read_header(previous, &h, path) || !image_matches(&h, &st)) memset(&h, 0, sizeof(h));
        close(previous);
    }
    uint32_t before = h.count;
    for (uint32_t i = 0; i < before; ++i) old += rounded(h.section[i].length);
    for (size_t i = 0; i < count; ++i) {
        uint64_t offset = list[i].offset, size = list[i].length;
        int known = size < IMAGE_MIN_SECTION || size > (uint64_t)st.st_size || offset > (uint64_t)st.st_size - size;
        for (uint32_t j = 0; j < h.count && !known; ++j) known = h.section[j].offset == offset && h.section[j].length == size;
        if (!known && h.count < IMAGE_SECTIONS) h.section[h.count++] = (struct image_section){offset, size, 0};
    }
    uint64_t end = IMAGE_DATA;
    for (uint32_t i = 0; i < h.count; ++i) {
        h.section[i].position = end;
        end += rounded(h.section[i].length);
    }
    if (h.count == before || end - IMAGE_DATA - old > room) { close(in); return 0; }
    memcpy(h.magic, IMAGE_MAGIC, sizeof(h.magic));
    h.inode = st.st_ino;
    h.size = (uint64_t)st.st_size;
    h.mtime = image_time(st.st_mtim);
    h.ctime = image_time(st.st_ctim);
    memset(path, 0, sizeof(path));
    memcpy(path, list->path, length);
    memcpy(page, &h, sizeof(h));
    snprintf(temporary, sizeof(temporary), "new.%d", (int)getpid());
    int out = openat(cache, temporary, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    int failed = out < 0 || ftruncate(out, (off_t)end) || pwrite(out, page, IMAGE_PAGE, 0) != IMAGE_PAGE ||
                 pwrite(out, path, IMAGE_PAGE, IMAGE_PAGE) != IMAGE_PAGE;
    for (uint32_t i = 0; i < h.count && !failed; ++i)
        failed = copy_bytes(in, out, h.section[i].offset, h.section[i].position, h.section[i].length);
    // The name must not appear before the bytes are on the disk: Wine runs them.
    failed = failed || fstat(in, &after) || !image_matches(&h, &after) || fdatasync(out) ||
             renameat(cache, temporary, cache, name);
    if (failed && out >= 0) unlinkat(cache, temporary, 0);
    if (out >= 0) close(out);
    close(in);
    return failed ? -1 : (int64_t)(end - IMAGE_DATA - old);
}

static int same_bytes(int a, uint64_t at, int b, uint64_t other, uint64_t length)
{
    static char second[sizeof(block)];
    while (length) {
        size_t want = length < sizeof(block) ? (size_t)length : sizeof(block);
        if (pread(a, block, want, (off_t)at) != (ssize_t)want || pread(b, second, want, (off_t)other) != (ssize_t)want ||
            memcmp(block, second, want)) return 0;
        at += want;
        other += want;
        length -= want;
    }
    return 1;
}

static int verify(void)
{
    int fd = openat(cache, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    DIR *dir = fd < 0 ? NULL : fdopendir(fd);
    struct dirent *ent;
    unsigned good = 0, old = 0, bad = 0;
    while (dir && (ent = readdir(dir))) {
        if (!is_image(ent->d_name)) continue;
        struct image_header h;
        struct stat st;
        char path[IMAGE_PAGE];
        int file = openat(cache, ent->d_name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW), source = -1, ok = 0;
        if (file >= 0 && !read_header(file, &h, path) && h.count <= IMAGE_SECTIONS) {
            source = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
            // Never used: Wine asks for the present version of the file.
            if (source < 0 || fstat(source, &st) || !image_matches(&h, &st)) { ++old; goto next; }
            ok = 1;
            for (uint32_t i = 0; i < h.count && ok; ++i)
                ok = same_bytes(file, h.section[i].position, source, h.section[i].offset, h.section[i].length);
        }
        if (ok) ++good;
        else { ++bad; printf("damaged: %s\n", ent->d_name); }
next:
        if (source >= 0) close(source);
        if (file >= 0) close(file);
    }
    if (dir) closedir(dir);
    printf("%u modules match, %u outdated, %u damaged\n", good, old, bad);
    return bad ? 1 : 0;
}

int main(int argc, char **argv)
{
    int status = argc == 3 && !strcmp(argv[1], "--status"), check = argc == 3 && !strcmp(argv[1], "--verify");
    if (argc != 3) { fprintf(stderr, "usage: %s DIR LIMIT_MIB | --status DIR | --verify DIR\n", argv[0]); return 2; }
    cache = open(argv[status || check ? 2 : 1], O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    unsigned count;
    if (cache < 0) {
        if (status && errno == ENOENT) { puts("0 modules, 0 MiB"); return 0; }
        perror(argv[status || check ? 2 : 1]);
        return 1;
    }
    if (status) {
        uint64_t total = survey(0, &count);
        printf("%u modules, %llu MiB\n", count, (unsigned long long)(total >> 20));
        return 0;
    }
    if (check) return verify();
    char *tail;
    uint64_t limit = strtoull(argv[2], &tail, 10) << 20;
    if (!*argv[2] || *tail) return 2;
    int lock = openat(cache, "lock", O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0) { perror("lock"); return 1; }
    if (flock(lock, LOCK_EX | LOCK_NB)) return errno == EWOULDBLOCK ? 0 : 1;
    uint64_t total = survey(1, &count);
    // Requests that arrive from here on go to a new list.
    struct request *list = NULL;
    if (renameat(cache, IMAGE_WANTED, cache, "work") && errno != ENOENT) { perror(IMAGE_WANTED); return 1; }
    size_t n = read_requests("work", &list);
    int failures = 0;
    unsigned added = 0;
    for (size_t i = 0, j; i < n; i = j) {
        for (j = i + 1; j < n && !strcmp(list[i].path, list[j].path); ++j);
        struct statvfs disk;
        uint64_t room = limit > total ? limit - total : 0, reserve = (uint64_t)4 << 30;
        uint64_t space = fstatvfs(cache, &disk) ? 0 : (uint64_t)disk.f_bavail * disk.f_frsize;
        // Extending a copy writes it again next to the old one.
        space = space > reserve ? (space - reserve) / 2 : 0;
        int64_t bytes = add(&list[i], j - i, room < space ? room : space);
        if (bytes < 0) ++failures;
        else if (bytes) { total += (uint64_t)bytes; ++added; }
    }
    if (!failures) unlinkat(cache, "work", 0);
    survey(0, &count);
    printf("%u modules added or extended, %u in the cache, %llu MiB\n", added, count, (unsigned long long)(total >> 20));
    if (failures) fprintf(stderr, "%d modules could not be copied\n", failures);
    return failures ? 1 : 0;
}
