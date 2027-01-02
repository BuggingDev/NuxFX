#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs scripts/uninstall.sh on made-up installations in a temporary home folder: one that shares PremiereNux's prefix,
# one of its own, and folders that it has to refuse.
set -eu
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
home="$tmp/my home"
fx="$home/.local/share/aegnux"
pr="$home/.local/share/premierenux"
apps="$home/.local/share/applications"
conf="$home/.config/aegnux/aegnux.conf"
adobe="drive_c/Program Files/Adobe"
mkdir -p "$tmp/bin" "$home/Documents" "$tmp/outside"
for tool in sudo pkexec; do printf '#!/bin/sh\necho "$*" >> "%s/root.log"\n' "$tmp" > "$tmp/bin/$tool"; done
chmod +x "$tmp/bin/"*
uninstall() {
    env -i HOME="$home" PATH="$tmp/bin:$PATH" LANG=C "$@" bash scripts/uninstall.sh --yes < /dev/null > "$tmp/out" 2>&1
}
entry() {
    mkdir -p "$apps" "$(dirname "$conf")"
    printf '[Desktop Entry]\nExec="%s/scripts/launch_ae.sh"\n' "$PWD" > "$apps/nuxfx-after-effects.desktop"
    echo other > "$apps/other.desktop"
}

# refusals
echo mine > "$home/Documents/mine.txt"
for dir in / "$home" "$tmp"; do
    if uninstall AEGNUX_HOME="$dir"; then echo "removed $dir" >&2; exit 1; fi
    grep -q "refusing to remove" "$tmp/out"
done
entry
if uninstall AEGNUX_HOME="$home/Documents"; then echo "removed a folder that is not an installation" >&2; exit 1; fi
[ -f "$home/Documents/mine.txt" ] && [ -f "$apps/nuxfx-after-effects.desktop" ]

# shared: only After Effects leaves the prefix
pfx="$pr/wineprefix"
ae="$pfx/$adobe/Adobe After Effects 2027/Support Files"
mkdir -p "$ae/Scripts/Startup" "$pfx/$adobe/Adobe Premiere Pro 2027" "$pfx/$adobe/Common/Plug-ins" "$fx/lib" "$fx/logs" \
    "$pr/runner/bin" "$home/.config/premierenux" "$home/.local/share/nuxlink/jobs/render"
touch "$ae/AfterFX.exe" "$pfx/$adobe/Adobe Premiere Pro 2027/Adobe Premiere Pro.exe" "$pfx/$adobe/Common/Plug-ins/a.aex" \
    "$pfx/.nuxfx-shared" "$pfx/.nuxfx-ucrt" "$fx/lib/nuxfx-launch" "$home/.config/premierenux/premierenux.conf"
printf '#!/bin/sh\ntouch "%s/killed"\n' "$tmp" > "$pr/runner/bin/wineserver"; chmod +x "$pr/runner/bin/wineserver"
ln -s "$PWD/nuxlink/NuxLink.jsx" "$ae/Scripts/Startup/NuxLink.jsx"
ln -s "$home/.local/share/nuxlink/jobs" "$pfx/drive_c/NuxLink"
echo clip > "$home/.local/share/nuxlink/jobs/render/a.mov"
printf '{"%s":"%s","%s":"%s"}' "$ae/Scripts/Startup/NuxLink.jsx" "$PWD/nuxlink/NuxLink.jsx" \
    "$pfx/drive_c/NuxLink" "$home/.local/share/nuxlink/jobs" > "$home/.local/share/nuxlink/links.json"
printf 'AEGNUX_SHARED=1\nAEGNUX_HOME=%s\nAE_DIR=%s\nWINE_BIN_DIR=%s\nWINEPREFIX=%s\n' "$fx" "$ae" "$pr/runner/bin" "$pfx" > "$conf"
exec 8>"$pfx.plugins.lock"; flock -x 8
if uninstall; then echo "removed while an editor holds the prefix" >&2; exit 1; fi
[ -f "$ae/AfterFX.exe" ] && [ -d "$fx" ]
exec 8>&-
uninstall || { cat "$tmp/out" >&2; exit 1; }
[ ! -e "$pfx/$adobe/Adobe After Effects 2027" ] && [ ! -e "$fx" ] && [ ! -e "$conf" ] && [ ! -e "$pfx/.nuxfx-shared" ]
[ -f "$pfx/$adobe/Adobe Premiere Pro 2027/Adobe Premiere Pro.exe" ] && [ -f "$pfx/$adobe/Common/Plug-ins/a.aex" ]
[ -f "$pfx/.nuxfx-ucrt" ] && [ -x "$pr/runner/bin/wineserver" ] && [ ! -e "$tmp/killed" ]
[ ! -L "$pfx/drive_c/NuxLink" ] && [ "$(cat "$home/.local/share/nuxlink/jobs/render/a.mov")" = clip ]
[ ! -e "$apps/nuxfx-after-effects.desktop" ] && [ -f "$apps/other.desktop" ] && [ ! -e "$tmp/root.log" ]
uninstall; grep -q "nothing to remove" "$tmp/out"

# its own prefix: files of the user come out first, links are not followed
entry
pfx="$fx/wineprefix"
mkdir -p "$fx/runner/bin" "$fx/AE" "$pfx/drive_c/users/me/Videos" "$pfx/drive_c/My Work" "$pfx/drive_c/windows" "$pfx/dosdevices"
touch "$fx/AE/AfterFX.exe" "$pfx/drive_c/windows/template.aep"
echo project > "$pfx/drive_c/My Work/film.aep"
echo clip > "$pfx/drive_c/users/me/Videos/clip.mp4"
ln -s "$home/Documents" "$pfx/drive_c/users/me/Documents"
echo outside > "$tmp/outside/sentinel"; ln -s "$tmp/outside" "$pfx/dosdevices/z:"
printf 'AEGNUX_HOME=%s\n' "$fx" > "$conf"
uninstall || { cat "$tmp/out" >&2; exit 1; }
[ ! -e "$fx" ] && [ ! -e "$conf" ]
[ "$(cat "$home/Documents/mine.txt")" = mine ] && [ "$(cat "$tmp/outside/sentinel")" = outside ]
set -- "$home"/NuxFX-user-files-*
[ $# = 1 ] && [ "$(cat "$1/My Work/film.aep")" = project ] && [ "$(cat "$1/users/me/Videos/clip.mp4")" = clip ]
[ ! -e "$1/windows" ] && [ ! -e "$1/users/me/Documents" ]

# After Effects in a folder that NuxFX only points to stays
entry
mkdir -p "$tmp/windows/Support Files" "$fx/runner/bin"
touch "$tmp/windows/Support Files/AfterFX.exe"
printf 'AEGNUX_HOME=%s\nAE_DIR=%s\n' "$fx" "$tmp/windows/Support Files" > "$conf"
uninstall || { cat "$tmp/out" >&2; exit 1; }
[ -f "$tmp/windows/Support Files/AfterFX.exe" ] && [ ! -e "$fx" ]
echo "uninstall: passed"
