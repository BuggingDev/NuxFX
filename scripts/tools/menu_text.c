// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// LD_PRELOAD library for Wine. draw_menu_item() in win32u.so draws the text of a disabled menu entry in white, one
// pixel off, and then in grey over it. In After Effects' dark menus that looks like doubled letters. The white text
// has a branch of its own; this turns off the two jumps to it, in the memory of this process. The Wine runner, which
// PremiereNux may share, stays as it is.
//
// The code is found by its bytes, and nothing changes unless both places look as expected:
//     and edx,0x80 (MF_HILITE) ; je WHITE ; ... mov edx,0x808080        WHITE: ... mov edx,0xffffff
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

enum { PLACES = 2 };

static int has(const uint8_t *from, const uint8_t *end, size_t length, const char bytes[5])
{
    return (size_t)(end - from) >= length && memmem(from, length, bytes, 5) != NULL;
}

// The jumps to the white text in this code: their number, or -1 when there are more than expected.
static int find(uint8_t *code, size_t size, uint8_t *jumps[PLACES])
{
    static const uint8_t test[] = {0x81, 0xe2, 0x80, 0, 0, 0, 0x0f, 0x84};
    uint8_t *p = code, *end = code + size;
    int count = 0;
    while ((p = memmem(p, (size_t)(end - p), test, sizeof(test))) && end - p > 40) {
        uint8_t *jump = p + 6, *next = jump + 6;
        int32_t distance;
        memcpy(&distance, jump + 2, 4);
        p = next;
        if (distance < 0 || distance > 0x2000 || distance > end - next) continue;
        if (!has(next, end, 24, "\xba\x80\x80\x80") || !has(next + distance, end, 24, "\xba\xff\xff\xff")) continue;
        if (count == PLACES) return -1;
        jumps[count++] = jump;
    }
    return count;
}

static int visit(struct dl_phdr_info *info, size_t size, void *done)
{
    static const uint8_t nothing[6] = {0x66, 0x0f, 0x1f, 0x44, 0, 0};       // one instruction of six bytes
    const char *name = strrchr(info->dlpi_name, '/');
    (void)size;
    if (!name || strcmp(name, "/win32u.so")) return 0;
    *(int *)done = 1;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *h = &info->dlpi_phdr[i];
        uint8_t *jumps[PLACES];
        if (h->p_type != PT_LOAD || !(h->p_flags & PF_X)) continue;
        if (find((uint8_t *)info->dlpi_addr + h->p_vaddr, h->p_filesz, jumps) != PLACES) continue;
        uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
        uintptr_t from = (uintptr_t)jumps[0] & -page, to = ((uintptr_t)jumps[PLACES - 1] + 6 + page - 1) & -page;
        if (mprotect((void *)from, to - from, PROT_READ | PROT_WRITE | PROT_EXEC)) continue;
        for (int k = 0; k < PLACES; k++) memcpy(jumps[k], nothing, 6);
        mprotect((void *)from, to - from, PROT_READ | PROT_EXEC);
    }
    return 1;
}

// Wine loads win32u.so and then the fonts, the display driver and more: the first load after win32u.so does the work,
// long before a menu opens. The call must end in a jump: dlopen() looks at who called it.
__attribute__((visibility("default"))) void *dlopen(const char *file, int mode)
{
    static _Atomic(void *) next;
    static atomic_int done;
    void *real = atomic_load(&next);
    if (!real) atomic_store(&next, real = dlsym(RTLD_NEXT, "dlopen"));
    if (!atomic_load(&done)) {
        int found = 0;
        dl_iterate_phdr(visit, &found);
        if (found) atomic_store(&done, 1);
    }
    return ((void *(*)(const char *, int))real)(file, mode);
}
