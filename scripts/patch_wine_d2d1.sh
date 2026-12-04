#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Two fixes in the d2d1.dll (Direct2D) of the Wine runner. The runner is a prebuilt Wine TkG staging build
# (Kron4ek/Wine-Builds, the newest one when install.sh runs), so the fixes are made in the compiled file. Each is
# found by the machine code it changes, not by the SHA-256 of the file: the same bytes are in the builds 11.12 to
# 11.23, and a build whose code differs is left alone, with a line that says which fix was not found.
#
# 1. EndDraw() on a command list target. After Effects 26 and newer draw their panels with Adobe's Drawbot library,
#    which records Direct2D drawing into command lists. Wine's ID2D1DeviceContext::EndDraw() answers a device
#    context whose target is a command list with E_NOTIMPL ("Unimplemented for command list target."), and Drawbot
#    shows the box "After Effects warning: Direct2D Drawbot error. HRESULT: -2147467263". Source form:
#    patches-wine/0001-d2d1-end-drawing-to-a-command-list.patch. Here the 7 bytes of "jump to the FIXME, return
#    E_NOTIMPL" become "return S_OK".
# 2. Streaming a path geometry whose Close() failed. When Wine cannot triangulate a path ("err:d2d:
#    d2d_cdt_insert_segment Triangle not found."), Close() frees the figures of the geometry and keeps their count.
#    Geometry groups and transformed geometries stream their path through an internal function that skips the
#    state test of ID2D1PathGeometry::Stream(), and it reads that many figures from a null pointer. After Effects 27
#    does this while it draws its first window and stops with "Crash in progress" (an access violation in
#    d2d1.dll). Source form: patches-wine/0002-d2d1-reset-the-figure-count-with-the-figures.patch. Here the two loops
#    of that function (with and without a transform) test the figure array (offset 0x128 of struct d2d_geometry)
#    instead of the figure count (0x138) before their first pass, so such a geometry streams as an empty one.
#
#   scripts/patch_wine_d2d1.sh [--check] [d2d1.dll]    default: the d2d1.dll of the runner in WINE_BIN_DIR
# --check changes nothing and says which fixes are in.
# Exit status: 0 both fixes are in, 4 (--check) a fix is missing and can be put in, 3 a fix was not found in this
# file (the other one is put in all the same), 1 error.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$HERE/common.sh"
CHECK=0; [ "${1:-}" = --check ] && { CHECK=1; shift; }
DLL=${1:-$WINE_BIN_DIR/../lib/wine/x86_64-windows/d2d1.dll}
[ -f "$DLL" ] || { echo "no d2d1.dll at $DLL" >&2; exit 1; }
command -v python3 > /dev/null || { echo "python3 is needed" >&2; exit 1; }
python3 -I - "$DLL" "$CHECK" << 'PY'
import os, re, sys

path = sys.argv[1]
check = sys.argv[2] == '1'
data = open(path, 'rb').read()
new = bytearray(data)
missing = unknown = 0

# 1. test byte [rip+x],1 ; jne +7 ; mov eax,E_NOTIMPL ; jmp back ; lea r9,[rip+x]: the FIXME channel test and the
#    return of E_NOTIMPL. Fixed: nop nop ; xor eax,eax ; nop nop nop (no FIXME, return S_OK).
end_old = [m.start() + 7 for m in re.finditer(rb'\xf6\x05....\x01\x75\x07\xb8\x01\x40\x00\x80\xeb.\x4c\x8d\x0d', data, re.S)]
end_new = re.findall(rb'\xf6\x05....\x01\x90\x90\x31\xc0\x90\x90\x90\xeb.\x4c\x8d\x0d', data, re.S)
if len(end_old) == 0 and len(end_new) == 1:
    print('d2d1.dll: EndDraw for command lists: fixed')
elif len(end_old) == 1 and len(end_new) == 0:
    missing += 1
    if check:
        print('d2d1.dll: EndDraw for command lists: not fixed (still returns E_NOTIMPL)')
    else:
        new[end_old[0]:end_old[0] + 7] = b'\x90\x90\x31\xc0\x90\x90\x90'
        print('d2d1.dll: EndDraw for command lists: now returns S_OK (file offset %#x)' % end_old[0])
else:
    unknown += 1
    print('d2d1.dll: EndDraw for command lists: the code of the fix was not found (%d/%d places); this Wine build '
          'differs from the ones the fix was made for (Wine may have fixed it: a "Direct2D Drawbot error" box in '
          'After Effects says it did not)' % (len(end_old), len(end_new)))

# 2. cmpq $0x0,0x138(%rcx) ; je  ->  cmpq $0x0,0x128(%rcx) ; je. The geometry is the first argument (rcx) only at the
#    entry of the two loops of d2d_path_geometry_stream(); each loop then reads the figure array (0x128) within a
#    few instructions, which is checked too.
old, fixed = b'\x48\x83\xb9\x38\x01\x00\x00\x00\x0f\x84', b'\x48\x83\xb9\x28\x01\x00\x00\x00\x0f\x84'
st_old = [m.start() for m in re.finditer(re.escape(old), data)]
st_new = [m.start() for m in re.finditer(re.escape(fixed), data)]
reads = all(b'\x28\x01\x00\x00' in data[p + 10:p + 90] for p in st_old + st_new)
if len(st_old) + len(st_new) == 2 and reads:
    if not st_old:
        print('d2d1.dll: streaming a path geometry whose Close() failed: fixed')
    else:
        missing += 1
        if check:
            print('d2d1.dll: streaming a path geometry whose Close() failed: not fixed (%d of 2 loops)' % len(st_old))
        else:
            for p in st_old:
                new[p + 3] = 0x28
            print('d2d1.dll: streaming a path geometry whose Close() failed: fixed (file offset %s)'
                  % ', '.join('%#x' % (p + 3) for p in st_old))
else:
    unknown += 1
    print('d2d1.dll: streaming a path geometry whose Close() failed: the code of the fix was not found (%d/%d '
          'places); this Wine build differs from the ones the fix was made for (if After Effects 27 stops with '
          '"Crash in progress" before its window is drawn, pin a tested Wine: AEGNUX_WINE_VERSION=11.23 ./install.sh)'
          % (len(st_old), len(st_new)))

if not check and new != data:
    tmp = path + '.nuxfx-tmp'
    with open(tmp, 'wb') as f:
        f.write(new)
    os.replace(tmp, path)
if unknown:
    sys.exit(3)
sys.exit(4 if check and missing else 0)
PY
