// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// Maps a file the way Wine maps a module, with scripts/tools/image_map.c preloaded (tests/run_image_cache_test.sh).
//   image_cache_test hit|miss FILE    "hit" expects the module cache to answer, "miss" expects EINVAL
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
static void check(int ok, const char *what) { if (!ok) { printf("  FAIL  %s (%s)\n", what, strerror(errno)); ++failures; } }

int main(int argc, char **argv)
{
    static const struct { size_t offset, length; } sections[] = {{0x400, 0x94c00}, {0x95000 + 0x200, 0x10000}, {0xa5200 + 0x600, 0x23401 & ~0x1ff}};
    struct stat st;
    if (argc != 3) return 2;
    int hit = !strcmp(argv[1], "hit"), fd = open(argv[2], O_RDONLY | O_CLOEXEC);
    if (fd < 0 || fstat(fd, &st)) return 2;
    char *want = malloc((size_t)st.st_size);
    if (!want || pread(fd, want, (size_t)st.st_size, 0) != st.st_size) return 2;
    size_t room = 0x200000;
    for (int round = 0; round < 2; ++round) {
        char *view = mmap(NULL, room, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        size_t at = 0x1000;
        for (size_t i = 0; i < 3; ++i) {
            size_t n = sections[i].length, whole = (n + 4095) & ~(size_t)4095;
            errno = 0;
            char *p = mmap(view + at, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED, fd, (off_t)sections[i].offset);
            if (!hit) check(p == MAP_FAILED && errno == EINVAL, "without a copy the kernel's answer is kept");
            else if (p != view + at) check(0, "section is mapped");
            else {
                check(!errno, "errno is untouched");
                check(!memcmp(p, want + sections[i].offset, n), "bytes are those of the file");
                int zero = 1;
                for (size_t j = n; j < whole; ++j) zero &= !p[j];
                check(zero, "the rest of the last page is zero");
                memset(p, 0x5a, n);   // relocations; the second round must not see this
                check(!mprotect(p, n, PROT_READ | PROT_EXEC), "code can be made executable");
            }
            at += whole + 0x1000;
        }
        munmap(view, room);
    }
    // Requests that are not a module section.
    check(mmap(NULL, 0x10000, PROT_READ, MAP_SHARED, fd, 0x400) == MAP_FAILED && errno == EINVAL, "shared mappings are refused");
    check(mmap(NULL, 0x1000, PROT_READ, MAP_PRIVATE, fd, 0x400) == MAP_FAILED && errno == EINVAL, "small sections are refused");
    char *p = mmap(NULL, 0x10000, PROT_READ, MAP_PRIVATE, fd, 0x1000);
    check(p != MAP_FAILED && !memcmp(p, want + 0x1000, 0x10000), "aligned mappings work as before");
    p = mmap(NULL, 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    check(p != MAP_FAILED && !*p, "anonymous mappings work as before");
    return failures ? 1 : 0;
}
