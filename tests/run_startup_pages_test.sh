#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Tests scripts/tools/startup_pages.c. DIR (default /var/tmp) must be on a disk, not in memory.
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d "${TMPDIR:-/tmp}/nuxfx-pages-test.XXXXXXXX")
trap 'rm -rf -- "$T"' EXIT
for name in address thread; do
    echo "$name sanitizer"
    flags=(-fsanitize=$name); [ $name = address ] && flags=(-fsanitize=address,undefined -fno-sanitize-recover=undefined)
    "${CC:-cc}" -std=c11 -O1 -g -Wall -Wextra -Werror "${flags[@]}" -o "$T/test" tests/startup_pages_test.c scripts/tools/startup_pages.c -pthread
    "$T/test" "${1:-/var/tmp}"
done
