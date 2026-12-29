#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Runs shader_cache_test.c in a disposable Wine prefix: with an empty cache, a filled one, one with a torn end,
# one with a damaged record, and with the cache off. After Effects is not started and its folder is only read.
# Needs clang and lld or MinGW-w64, the Wine runner, and Adobe's compiler from the After Effects folder.
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../scripts/common.sh"
T=$(mktemp -d "${TMPDIR:-/tmp}/nuxfx-shaders.XXXXXXXX")
trap 'WINEPREFIX="$T/prefix" "$WINE_BIN_DIR/wineserver" -k 2>/dev/null || true; rm -rf -- "$T"' EXIT
LIB="$WINE_BIN_DIR/../lib/wine/x86_64-windows"
mkdir "$T/CEPHtmlEngine"
cp "$AE_DIR/CEPHtmlEngine/d3dcompiler_47.dll" "$T/CEPHtmlEngine/"
"$HERE/../scripts/build_shader_cache.sh" --output "$T/d3dcompiler_47.dll"
if command -v clang > /dev/null; then
    clang --target=x86_64-w64-windows-gnu -fuse-ld=lld -O1 -Wall -Wno-ignored-attributes -Wno-pragma-pack -nostdlib \
        -isystem "$WINE_BIN_DIR/../include/wine/msvcrt" -isystem "$WINE_BIN_DIR/../include/wine/windows" \
        -Wl,-e,start -o "$T/test.exe" "$HERE/shader_cache_test.c" \
        "$LIB"/lib{ucrtbase,kernel32,ntdll}.a "$LIB/libcompiler-rt.a"
else
    x86_64-w64-mingw32-gcc -O1 -o "$T/test.exe" "$HERE/shader_cache_test.c"
fi
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d;d3dcompiler_47=n"
unset DISPLAY WAYLAND_DISPLAY
cd "$T"
file="$T/shaders.bin"
export AEGNUX_SHADER_CACHE_FILE="\\\\?\\unix${file//\//\\}"
"$WINE_BIN_DIR/wineboot" -i > /dev/null 2>&1
go() { echo "== $1"; "$WINE_BIN_DIR/wine" test.exe 2> /dev/null | tr -d '\r' | tee out; grep -qx PASSED out; }
go "empty cache"
full=$(stat -c %s "$file")
go "filled cache"
[ "$(stat -c %s "$file")" = "$full" ] || { echo "FAIL a hit was written again"; exit 1; }
truncate -s -40 "$file"
go "torn end"
[ "$(stat -c %s "$file")" = "$full" ] || { echo "FAIL the torn record was not replaced"; exit 1; }
printf '\377\377\377\377' | dd of="$file" bs=1 seek=$((full / 2)) conv=notrunc status=none
go "damaged record"
head -c 5000 /dev/urandom > "$file"
go "not a cache file"
unset AEGNUX_SHADER_CACHE_FILE
go "cache off"
