// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// The files of the module cache, shared by image_map.c, image_cache.c and launch.c.
//
// Adobe's modules store their sections at multiples of 512 bytes. Linux maps files at multiples of 4096, so
// Wine reads such sections into private memory: 2.4 GB on After Effects' main thread at every start. A cache
// file holds the same bytes at positions that can be mapped. Pages then load when they are used, and
// processes share them.
#ifndef NUXFX_IMAGES_H
#define NUXFX_IMAGES_H
#include <stdint.h>
#include <string.h>
#include <sys/stat.h>

#define IMAGE_MAGIC "NUXIMG1"
#define IMAGE_PAGE 4096u
#define IMAGE_DATA (2 * IMAGE_PAGE)      // one page of header, one of the source path
#define IMAGE_SECTIONS 160u
#define IMAGE_MIN_SECTION (64u * 1024)   // reading less than this is as fast as mapping it
#define IMAGE_WANTED "wanted"            // lines of "offset length path", hexadecimal, for sections without a copy
#define IMAGE_NAME 80

struct image_section { uint64_t offset, length, position; };
struct image_header {
    char magic[8];
    uint64_t inode, size, mtime, ctime;  // of the source; nanoseconds
    uint32_t count, reserved;
    struct image_section section[IMAGE_SECTIONS];
};
_Static_assert(sizeof(struct image_header) <= IMAGE_PAGE, "the header is one page");

static inline uint64_t image_time(struct timespec t) { return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }

static inline int image_matches(const struct image_header *h, const struct stat *st)
{
    return !memcmp(h->magic, IMAGE_MAGIC, sizeof(h->magic)) && h->count <= IMAGE_SECTIONS &&
           h->inode == st->st_ino && h->size == (uint64_t)st->st_size &&
           h->mtime == image_time(st->st_mtim) && h->ctime == image_time(st->st_ctim);
}

static inline char *image_hex(char *out, uint64_t value)
{
    char digits[16];
    int n = 0;
    do digits[n++] = "0123456789abcdef"[value & 15]; while (value >>= 4);
    while (n) *out++ = digits[--n];
    return out;
}

// The name changes with the source file, so a copy of an older version is never found.
static inline void image_name(char out[IMAGE_NAME], const struct stat *st)
{
    out = image_hex(out, st->st_ino);
    *out++ = '-';
    out = image_hex(out, (uint64_t)st->st_size);
    *out++ = '-';
    out = image_hex(out, image_time(st->st_mtim));
    *out++ = '-';
    out = image_hex(out, image_time(st->st_ctim));
    memcpy(out, ".img", 5);
}
#endif
