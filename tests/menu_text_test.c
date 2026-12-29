// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 NuxFX contributors
// Test for scripts/tools/menu_text.c. With -DWIN32U this file is a small win32u.so with Wine's code for the two places
// (PLACES=1: with one of them, which must stay as it is). Otherwise: menu_text_test LIBRARY EXPECTED
#ifdef WIN32U
#define PLACE(name) \
    __asm__(".globl " name "\n.type " name ",@function\n" name ":\n" \
            "mov %edi,%edx\nand $0x80,%edx\n.byte 0x0f,0x84\n.long 1f-(.+4)\n" \
            "mov $0x808080,%edx\nmov %edx,%eax\nret\n.skip 200,0x90\n" \
            "1: mov $0xffffff,%edx\nmov %edx,%eax\nret\n.skip 64,0x90\n");
PLACE("first")
#if PLACES == 2
PLACE("second")
#else
int second(int flags) { return flags & 0x80 ? 0x808080 : 0xffffff; }
#endif
#else
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv)
{
    if (argc != 3) return 2;
    int expected = (int)strtol(argv[2], NULL, 16), failed = 0;
    void *library = dlopen(argv[1], RTLD_NOW);
    if (!library) { puts(dlerror()); return 1; }
    int (*first)(int) = (int (*)(int))dlsym(library, "first"), (*second)(int) = (int (*)(int))dlsym(library, "second");
    failed |= first(0) != 0xffffff || second(0) != 0xffffff;        // the load of the library itself changes nothing
    if (!dlopen("libm.so.6", RTLD_NOW)) return 1;
    failed |= first(0) != expected || second(0) != expected;
    failed |= first(0x80) != 0x808080 || second(0x80) != 0x808080;
    printf("%s   %s\n", failed ? "FAIL" : "ok  ", argv[1]);
    return failed;
}
#endif
