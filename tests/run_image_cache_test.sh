#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# The module cache (scripts/tools/images.h) with a made-up module: learning, use, a changed source, damaged and
# foreign files, the size limit, several updates at once. Neither Wine nor After Effects is started.
set -eu
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
SRC="$HERE/../scripts/tools"
# The cache keeps 4 GiB of the disk free; a /tmp in memory is often smaller.
T=$(mktemp -d "${TMPDIR:-/var/tmp}/nuxfx-images.XXXXXXXX")
trap 'rm -rf -- "$T"' EXIT
cc=${CC:-cc}
"$cc" -std=c11 -O2 -Wall -Wextra -Werror -o "$T/images" "$SRC/image_cache.c" &
"$cc" -std=c11 -O2 -Wall -Wextra -Werror -fPIC -shared -fvisibility=hidden -o "$T/map.so" "$SRC/image_map.c" &
"$cc" -std=c11 -O2 -Wall -Wextra -Werror -o "$T/test" "$HERE/image_cache_test.c" &
wait
C="$T/cache dir"
mkdir -m 700 "$C"
M="$T/a module ü.dll"
head -c 1000000 /dev/urandom > "$M"
failed=0
step() { local what=$1; shift; if "$@"; then echo "  ok    $what"; else echo "  FAIL  $what"; failed=1; fi; }
view() { AEGNUX_IMAGE_DIR="$C" LD_PRELOAD="$T/map.so" "$T/test" "$1" "$M"; }
update() { "$T/images" "$C" "${1:-64}" > "$T/log"; }
copies() { [ "$(find "$C" -name '*.img' | wc -l)" = "$1" ]; }

step "no copy yet: requests fail as without the library" view miss
step "the misses are listed" test "$(sort -u "$C/wanted" | wc -l)" = 3
step "copies are made" update
step "mapped sections equal the file" view hit
step "nothing new is listed" test ! -e "$C/wanted"
step "verify" "$T/images" --verify "$C"
step "without the setting nothing changes" env LD_PRELOAD="$T/map.so" "$T/test" miss "$M"

img=$(find "$C" -name '*.img')
cp "$img" "$T/good"
truncate -s 9000 "$img"
step "a cut copy is not used" view miss
cp "$T/good" "$img"; printf 'XXXX' | dd of="$img" conv=notrunc status=none
step "a file without the header is not used" view miss
cp "$T/good" "$img"; printf 'XXXX' | dd of="$img" bs=1 seek=20000 conv=notrunc status=none
step "verify finds changed bytes" test "$("$T/images" --verify "$C" | grep -c '^damaged')" = 1
cp "$T/good" "$img"
rm -f "$C/wanted"

sleep 0.02; head -c 1000000 /dev/urandom > "$M"
step "a changed module does not use the old copy" view miss
step "its copy is replaced" update
step "only the new copy is left" copies 1
step "the new bytes are mapped" view hit

rm -f "$C"/*.img; view miss
printf 'garbage\n1 2\nzz zz /x\n400 fffffffffffffff0 %s\n400 20000 /nonexistent\n400 100' "$M" >> "$C/wanted"
step "a damaged list is survived" update
step "the module is mapped" view hit
rm -f "$C"/*.img; view miss
step "the limit is kept" update 0
step "nothing was stored" copies 0
view miss
for i in 1 2 3 4 5 6 7 8; do "$T/images" "$C" 64 > /dev/null & done; wait
"$T/images" "$C" 64 > /dev/null
step "8 updates at once leave one good copy" copies 1
step "it is mapped" view hit
touch "$C/new.1"; mv "$M" "$M.away"
step "copies of removed modules are dropped" update
step "the folder is clean" test "$(ls "$C")" = lock
[ "$failed" = 0 ] && echo PASSED || { echo FAILED; exit 1; }
