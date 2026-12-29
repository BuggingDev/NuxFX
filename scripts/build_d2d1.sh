#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Builds scripts/tools/d2d1_layers.c into After Effects' folder as d2d1.dll. It adds what Wine's Direct2D leaves
# out (layers, correct round corners), so panels stay whole while After Effects redraws parts of them.
# Wine's own library goes next to it as nuxfx_d2d1.dll, with the fixes of patch_wine_d2d1.sh.
#
#   build_d2d1.sh [--remove | --output FILE]
#
# --remove goes back to Wine's Direct2D. --output only builds the library. Needs clang with lld, or MinGW-w64.
set -eu
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$HERE/common.sh"
mark="NuxFX Direct2D layers"
builtin="Wine builtin DLL"
target="$AE_DIR/d2d1.dll"
copy="$AE_DIR/nuxfx_d2d1.dll"
wine_dlls="$WINE_BIN_DIR/../lib/wine/x86_64-windows"
output=
new_copy=
new=
trap 'rm -f -- ${new_copy:+"$new_copy"} ${new:+"$new"}' EXIT

# The library of the runner with both fixes, in a new file next to FILE. A shared runner itself stays as it is.
wine_copy() { # FILE
    new_copy=$(mktemp "$1.XXXXXXXX")
    cat -- "$wine_dlls/d2d1.dll" > "$new_copy"
    "$HERE/patch_wine_d2d1.sh" "$new_copy" || [ $? = 3 ]
    chmod 644 "$new_copy"
}

case "${1:-}" in
    --remove)
        if [ -f "$target" ] && grep -aqF "$mark" "$target"; then
            if aegnux_shared; then
                wine_copy "$target"
                mv -f -- "$new_copy" "$target"
                new_copy=
            else
                rm -f -- "$target"
            fi
        fi
        rm -f -- "$copy"
        echo "Direct2D layers removed"
        exit 0 ;;
    --output) output=${2:?--output needs a file} ;;
    "") ;;
    *) echo "usage: $0 [--remove | --output FILE]" >&2; exit 2 ;;
esac
if [ -z "$output" ]; then
    [ -d "$AE_DIR" ] || { echo "After Effects not found: $AE_DIR" >&2; exit 1; }
    [ -f "$wine_dlls/d2d1.dll" ] || { echo "Wine's Direct2D not found: $wine_dlls/d2d1.dll" >&2; exit 1; }
    # Only replace the copy that install.sh made, or an older build of this library.
    if [ -e "$target" ] && ! grep -aqF -e "$mark" -e "$builtin" "$target"; then
        echo "Left unchanged, this is not a file of NuxFX: $target" >&2
        exit 1
    fi
fi
if command -v clang > /dev/null && command -v ld.lld > /dev/null; then
    compiler=(clang --target=x86_64-w64-windows-gnu -fuse-ld=lld)
elif command -v x86_64-w64-mingw32-gcc > /dev/null; then
    compiler=(x86_64-w64-mingw32-gcc)
else
    echo "Building the Direct2D layers needs clang and lld, or MinGW-w64" >&2
    exit 3
fi
new=$(mktemp "${output:-$target}.XXXXXXXX")
"${compiler[@]}" -std=c11 -O2 -Wall -Wextra -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables \
    -mno-stack-arg-probe -shared -nostdlib -s -Wl,-e,DllMain -Wl,--no-insert-timestamp -o "$new" \
    "$HERE/tools/d2d1_layers.c" "$HERE/tools/d2d1_layers.def" "$wine_dlls/kernel32.dll"
chmod 644 "$new"
if [ -z "$output" ]; then
    wine_copy "$copy"
    # Wine looks for the unix half of a file with this signature and refuses it under another name.
    if [ "$(dd if="$new_copy" bs=1 skip=64 count=${#builtin} status=none | tr -d '\0')" = "$builtin" ]; then
        dd if=/dev/zero of="$new_copy" bs=1 seek=64 count=${#builtin} conv=notrunc status=none
    fi
    mv -f -- "$new_copy" "$copy"                         # first: the library does nothing without it
    new_copy=
fi
mv -f -- "$new" "${output:-$target}"
new=
echo "Direct2D layers built: ${output:-$target}"
