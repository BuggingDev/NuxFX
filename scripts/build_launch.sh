#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -eu
here=$(cd "$(dirname "$0")" && pwd)
. "$here/common.sh"
out="$AEGNUX_HOME/lib/nuxfx-launch"
mkdir -p "$(dirname "$out")"
tmp=$(mktemp "$out.XXXXXXXX")
trap 'rm -f -- "$tmp"' EXIT
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -o "$tmp" "$here"/tools/{launch,gpu,playback,prefs}.c -ldl
chmod 755 "$tmp"
mv -f -- "$tmp" "$out"
