#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Tests the library for disabled menu entries (scripts/tools/menu_text.c) on a small copy of Wine's code, and shows
# whether it knows the win32u.so of the runner. Neither Wine nor After Effects is started.
set -eu
cd "$(dirname "$0")/.."
. scripts/common.sh
if [ "$(uname -m)" != x86_64 ]; then echo "SKIP: x86-64 only"; exit 0; fi
T=$(mktemp -d "${TMPDIR:-/tmp}/nuxfx-menu.XXXXXXXX")
trap 'rm -rf -- "$T"' EXIT
cc=${CC:-cc}
flags=(-O2 -Wall -Wextra -Werror)
"$cc" -std=c11 "${flags[@]}" -fPIC -shared -fvisibility=hidden -o "$T/menu.so" scripts/tools/menu_text.c -ldl
"$cc" -std=c11 "${flags[@]}" -o "$T/test" tests/menu_text_test.c -ldl
mkdir "$T/two" "$T/one"
"$cc" -std=gnu11 "${flags[@]}" -fPIC -shared -DWIN32U -DPLACES=2 -o "$T/two/win32u.so" tests/menu_text_test.c
"$cc" -std=gnu11 "${flags[@]}" -fPIC -shared -DWIN32U -DPLACES=1 -o "$T/one/win32u.so" tests/menu_text_test.c
LD_PRELOAD="$T/menu.so" "$T/test" "$T/two/win32u.so" 808080
LD_PRELOAD="$T/menu.so" "$T/test" "$T/one/win32u.so" ffffff
"$T/test" "$T/two/win32u.so" ffffff
runner="${WINE_BIN_DIR:-}/../lib/wine/x86_64-unix/win32u.so"
if [ -f "$runner" ] && command -v python3 > /dev/null; then
    python3 - "$runner" <<'PY'
import sys
code, places, at = open(sys.argv[1], "rb").read(), 0, -1
while (at := code.find(b"\x81\xe2\x80\0\0\0\x0f\x84", at + 1)) >= 0:
    distance, start = int.from_bytes(code[at + 8:at + 12], "little", signed=True), at + 12
    if 0 <= distance <= 0x2000 and b"\xba\x80\x80\x80\0" in code[start:start + 24]:
        places += b"\xba\xff\xff\xff\0" in code[start + distance:start + distance + 24]
print("ok     the runner's win32u.so has both places" if places == 2 else
      f"note   the runner's win32u.so has {places} of the 2 places: disabled menu entries stay as Wine draws them")
PY
fi
echo PASSED
