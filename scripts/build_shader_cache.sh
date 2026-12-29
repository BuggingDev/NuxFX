#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Builds scripts/tools/shader_cache.c into After Effects' folder as d3dcompiler_47.dll. The library keeps
# compiled shaders between starts and calls Adobe's copy in CEPHtmlEngine for new ones.
#
#   build_shader_cache.sh [--remove | --output FILE]
#
# --remove puts the link to Adobe's compiler back and deletes the cache. Needs clang with lld, or MinGW-w64.
set -eu
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$HERE/common.sh"
mark="NuxFX shader cache"
target="$AE_DIR/d3dcompiler_47.dll"
adobe="$AE_DIR/CEPHtmlEngine/d3dcompiler_47.dll"
output=
case "${1:-}" in
    --remove)
        if [ -f "$target" ] && grep -aqF "$mark" "$target"; then
            ln -sfn CEPHtmlEngine/d3dcompiler_47.dll "$target"
        fi
        rm -f -- "$AEGNUX_HOME/cache/shaders.bin"
        echo "Shader cache removed"
        exit 0 ;;
    --output) output=${2:?--output needs a file} ;;
    "") ;;
    *) echo "usage: $0 [--remove | --output FILE]" >&2; exit 2 ;;
esac
if [ -z "$output" ]; then
    [ -f "$adobe" ] || { echo "Adobe's compiler not found: $adobe" >&2; exit 1; }
    # Only replace the link or copy that install.sh made, or an older build of this library.
    if [ -f "$target" ] && [ ! -L "$target" ] && ! cmp -s "$target" "$adobe" && ! grep -aqF "$mark" "$target"; then
        echo "Left unchanged, this is not a file of NuxFX: $target" >&2
        exit 1
    fi
    output=$target
fi
if command -v clang > /dev/null && command -v ld.lld > /dev/null; then
    compiler=(clang --target=x86_64-w64-windows-gnu -fuse-ld=lld)
elif command -v x86_64-w64-mingw32-gcc > /dev/null; then
    compiler=(x86_64-w64-mingw32-gcc)
else
    echo "Building the shader cache needs clang and lld, or MinGW-w64" >&2
    exit 3
fi
tmp=$(mktemp "$output.XXXXXXXX")
trap 'rm -f -- "$tmp"' EXIT
"${compiler[@]}" -std=c11 -O2 -Wall -Wextra -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables \
    -mno-stack-arg-probe -shared -nostdlib -s -Wl,-e,DllMain -Wl,--no-insert-timestamp -o "$tmp" \
    "$HERE/tools/shader_cache.c" "$WINE_BIN_DIR/../lib/wine/x86_64-windows/kernel32.dll"
chmod 644 "$tmp"
mv -f -- "$tmp" "$output"
trap - EXIT
echo "Shader cache built: $output"
