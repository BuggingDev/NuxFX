#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Runs d2d1_layers_test.c with the library of scripts/build_d2d1.sh in a disposable Wine prefix. After Effects is not
# started. Needs a Vulkan driver, clang and lld or MinGW-w64, the Wine runner, and DXVK in the prefix of After Effects.
#   run_d2d1_layers_test.sh --plain    Wine's own Direct2D, to see what the library changes
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../scripts/common.sh"
T=$(mktemp -d "${TMPDIR:-/tmp}/nuxfx-d2d1.XXXXXXXX")
trap 'WINEPREFIX="$T/prefix" "$WINE_BIN_DIR/wineserver" -k 2>/dev/null || true; rm -rf -- "$T"' EXIT
LIB="$WINE_BIN_DIR/../lib/wine/x86_64-windows"
if command -v clang > /dev/null; then
    clang --target=x86_64-w64-windows-gnu -fuse-ld=lld -O1 -Wall -Wno-ignored-attributes -Wno-pragma-pack -Wno-unknown-pragmas -nostdlib \
        -isystem "$WINE_BIN_DIR/../include/wine/msvcrt" -isystem "$WINE_BIN_DIR/../include/wine/windows" \
        -Wl,-e,mainCRTStartup -o "$T/test.exe" "$HERE/d2d1_layers_test.c" -x c - -x none \
        "$LIB"/lib{d2d1,d3d11,dwrite,dxguid,uuid,ucrtbase,kernel32,ntdll}.a "$LIB/libcompiler-rt.a" <<'C'
int main(void);
__declspec(dllimport) void exit(int);
int _fltused;
void mainCRTStartup(void) { exit(main()); }
C
else
    x86_64-w64-mingw32-gcc -O1 -o "$T/test.exe" "$HERE/d2d1_layers_test.c" -ld2d1 -ld3d11 -ldwrite -ldxguid -luuid
fi
if [ "${1:-}" != --plain ]; then
    # The same steps as in After Effects' folder
    mkdir "$T/ae"
    cat "$LIB/d2d1.dll" > "$T/ae/d2d1.dll"
    AE_DIR="$T/ae" "$HERE/../scripts/build_d2d1.sh"
    mv "$T/ae/"*d2d1.dll "$T/"
fi
for dll in d3d11 dxgi; do cp "$WINEPREFIX/drive_c/windows/system32/$dll.dll" "$T/"; done
export WINEPREFIX="$T/prefix" WINEDEBUG=-all DXVK_LOG_LEVEL=none
export WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d;d3d11,dxgi=n;d2d1=n,b"
unset DISPLAY WAYLAND_DISPLAY
cd "$T"
"$WINE_BIN_DIR/wineboot" -i > /dev/null 2>&1
rc=0; "$WINE_BIN_DIR/wine" test.exe > out 2> err || rc=$?
tr -d '\r' < out
[ "$rc" != 2 ] || exit 77
[ "$rc" = 0 ] && tr -d '\r' < out | grep -qx PASSED
