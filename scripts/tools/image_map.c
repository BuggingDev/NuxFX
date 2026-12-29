// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// LD_PRELOAD library for Wine. The kernel refuses to map a file at an offset that is not a multiple of the page
// size, and Wine then reads the section instead. This answers such a request from the module cache (images.h).
// Without a copy the request fails as before, and is noted for image_cache.c.
//
// Wine calls mmap with its memory lock held and signals blocked: only system calls here, no allocation.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#include "images.h"

static char folder[1024];
static size_t folder_length;

__attribute__((constructor)) static void start(void)
{
    const char *dir = getenv("AEGNUX_IMAGE_DIR");
    size_t n = dir ? strlen(dir) : 0;
    if (!n || dir[0] != '/' || n + 1 + IMAGE_NAME > sizeof(folder)) return;
    memcpy(folder, dir, n);
    folder[n] = '/';
    folder_length = n + 1;
}

static void *map(void *address, size_t length, int protection, int flags, int fd, off_t offset)
{
    return (void *)syscall(SYS_mmap, address, length, protection, flags, fd, offset);
}

static void note(int fd, size_t length, off_t offset)
{
    char path[1024], link[32] = "/proc/self/fd/", line[64 + 4096], digits[12], *out;
    int n = 0;
    unsigned value = (unsigned)fd;
    do digits[n++] = (char)('0' + value % 10); while (value /= 10);
    for (out = link + 14; n;) *out++ = digits[--n];
    *out = 0;
    out = image_hex(line, (uint64_t)offset);
    *out++ = ' ';
    out = image_hex(out, length);
    *out++ = ' ';
    ssize_t got = readlink(link, out, 4096);
    if (got <= 0 || got >= 4096 || *out != '/' || memchr(out, '\n', (size_t)got)) return;
    out += got;
    *out++ = '\n';
    memcpy(path, folder, folder_length);
    memcpy(path + folder_length, IMAGE_WANTED, sizeof(IMAGE_WANTED));
    int list = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (list < 0) return;
    struct stat st;
    if (!fstat(list, &st) && S_ISREG(st.st_mode) && st.st_size < 1024 * 1024) {
        ssize_t written = write(list, line, (size_t)(out - line));
        (void)written;
    }
    close(list);
}

static void *cached(void *address, size_t length, int protection, int flags, int fd, off_t offset)
{
    char path[1024];
    struct stat source, copy;
    struct image_header header;
    void *result = MAP_FAILED;
    if (fstat(fd, &source) || !S_ISREG(source.st_mode)) return MAP_FAILED;
    memcpy(path, folder, folder_length);
    image_name(path + folder_length, &source);
    int file = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (file >= 0) {
        if (!fstat(file, &copy) && S_ISREG(copy.st_mode) && copy.st_uid == geteuid() &&
            pread(file, &header, sizeof(header), 0) == (ssize_t)sizeof(header) && image_matches(&header, &source)) {
            for (uint32_t i = 0; i < header.count; ++i) {
                const struct image_section *s = &header.section[i];
                if (s->offset != (uint64_t)offset || s->length != length) continue;
                if (s->position % IMAGE_PAGE || s->position + length > (uint64_t)copy.st_size) break;
                result = map(address, length, protection, flags, file, (off_t)s->position);
                break;
            }
        }
        close(file);
    }
    if (result == MAP_FAILED) note(fd, length, offset);
    return result;
}

__attribute__((visibility("default")))
void *mmap(void *address, size_t length, int protection, int flags, int fd, off_t offset)
{
    if (__builtin_expect(folder_length && fd >= 0 && offset > 0 && (offset & (IMAGE_PAGE - 1)) &&
                         length >= IMAGE_MIN_SECTION && !(flags & MAP_ANONYMOUS) && (flags & MAP_TYPE) == MAP_PRIVATE, 0)) {
        int saved = errno;
        void *result = cached(address, length, protection, flags, fd, offset);
        errno = saved;
        if (result != MAP_FAILED) return result;
    }
    return map(address, length, protection, flags, fd, offset);
}

__attribute__((visibility("default")))
void *mmap64(void *address, size_t length, int protection, int flags, int fd, off_t offset)
{
    return mmap(address, length, protection, flags, fd, offset);
}
