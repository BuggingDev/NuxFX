#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Tests the Vulkan layer in scripts/tools/vk_startup.c without a graphics card, also with the thread sanitizer.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d "${TMPDIR:-/tmp}/nuxfx-vk.XXXXXXXX")
trap 'rm -rf -- "$T"' EXIT
flags=(-std=c11 -O1 -g -Wall -Wextra -Werror -D_GNU_SOURCE)
cc=${CC:-cc}
"$cc" "${flags[@]}" -fPIC -shared -DX11 -Wl,-soname,libX11.so.6 -o "$T/libX11.so.6" tests/vk_startup_test.c
run() { # NAME FLAGS...
    local name=$1; shift
    "$cc" "${flags[@]}" "$@" -fPIC -shared -fvisibility=hidden -o "$T/$name.so" scripts/tools/vk_startup.c -pthread -ldl
    "$cc" "${flags[@]}" "$@" -o "$T/$name" tests/vk_startup_test.c -pthread -ldl
    echo "$name, with a display"; LD_LIBRARY_PATH="$T" "$T/$name" "$T/$name.so" display
    echo "$name, without a display"; TEST_NO_DISPLAY=1 LD_LIBRARY_PATH="$T" "$T/$name" "$T/$name.so"
}
run plain
run address -fsanitize=address,undefined -fno-sanitize-recover=undefined
if "$cc" -fsanitize=thread -o "$T/probe" -x c - <<< 'int main(void){return 0;}' 2>/dev/null && "$T/probe" 2>/dev/null; then
    run thread -fsanitize=thread
else echo "SKIP thread sanitizer"; fi
