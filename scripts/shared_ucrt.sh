#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Supply the system32 API-set target for AE 27. Never set a global Wine override.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
. "$here/common.sh"
aegnux_shared || { echo "Requires shared mode" >&2; exit 1; }
lockfile="$(realpath -e -- "$WINEPREFIX").plugins.lock"
lock=${AEGNUX_UCRT_LOCK_FD:-}
if ! [[ "$lock" =~ ^[0-9]+$ && /proc/self/fd/$lock -ef "$lockfile" ]]; then
    exec {lock}>>"$lockfile"
fi
flock -xn "$lock" || { echo "Close both editors first." >&2; exit 1; }
dst="$WINEPREFIX/drive_c/windows/system32/ucrtbase.dll"
[ -f "$dst" ] && [ ! -L "$dst" ] || exit 1
if ! grep -aq 'Wine builtin DLL' "$dst"; then
    aegnux_pe64_ok "$dst" || exit 1
    echo "Keeping existing native UCRT"
    exit 0
fi
[ -z "$(aegnux_prefix_pids 'Adobe Premiere Pro[.]exe|AfterFX[.]exe|[w]ineserver')" ] ||
    { echo "Close both editors and Wine first." >&2; exit 1; }
temp=$(mktemp -d "$(dirname "$dst")/.nuxfx-runtime.XXXXXXXX")
trap 'rm -rf -- "$temp"' EXIT
if [ "${1:-}" = --download ]; then
    # Same Microsoft redistributable and SHA-256 as Winetricks ucrtbase2019.
    sha=52b196bbe9016488c735e7b41805b651261ffa5d7aa86eb6a1d0095be83687b2
    url="https://download.visualstudio.microsoft.com/download/pr/85d47aa9-69ae-4162-8300-e6b7e4bf3cf3/${sha^^}/VC_redist.x64.exe"
    cache="${XDG_CACHE_HOME:-$HOME/.cache}/winetricks/ucrtbase2019/VC_redist.x64.exe"
    if [ -f "$cache" ]; then
        cp "$cache" "$temp/redist.exe"
    elif [ "${NUX_NETWORK_MODE:-}" = offline ] || [ -e "$WINEPREFIX/.nuxapps-nuxfx.offline" ]; then
        echo "NuxFX is offline and Microsoft UCRT is not cached. Use install.sh --shared --windows DIR or enable editor internet for setup." >&2
        exit 1
    else
        curl --proto '=https' --proto-redir '=https' -fsSL --max-time 90 "$url" -o "$temp/redist.exe"
    fi
    [ "$(sha256sum "$temp/redist.exe" | cut -c1-64)" = "$sha" ] || { echo "UCRT package checksum mismatch" >&2; exit 1; }
    cabextract -q -F a10 -d "$temp" "$temp/redist.exe"
    cabextract -q -F ucrtbase.dll -d "$temp" "$temp/a10"
else
    # install.sh already holds the exclusive prefix lock.
    dd if="${1:?path to Windows/System32/ucrtbase.dll required}" of="$temp/ucrtbase.dll" bs=1M status=none
fi
! grep -aq 'Wine builtin DLL' "$temp/ucrtbase.dll" || exit 1
aegnux_pe64_ok "$temp/ucrtbase.dll" || { echo "Invalid x64 UCRT" >&2; exit 1; }
chmod 644 "$temp/ucrtbase.dll"
if [ ! -e "$dst.nuxfx-original" ]; then cp -p -- "$dst" "$dst.nuxfx-original"; fi
touch "$WINEPREFIX/.nuxfx-ucrt"
mv -f -- "$temp/ucrtbase.dll" "$dst"
echo "Microsoft UCRT installed. Original at $dst.nuxfx-original"
