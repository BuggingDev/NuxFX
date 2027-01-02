#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Removes what install.sh put on this machine: After Effects, the install folder (Wine runner, prefix, drivers, caches,
# logs), the menu entry, the settings file and /etc/sysctl.d/99-nuxfx.conf.
# With --shared, After Effects lives in PremiereNux's prefix: then only its own folder is taken out of that prefix, and
# Premiere Pro, its Wine, the plug-ins that both editors use and the C runtime stay as they are.
# Projects and files that the Wine user saved in a prefix of its own are moved to ~/NuxFX-user-files-<time>/ first.
# Windows files, system packages, After Effects' preferences in Documents and this checkout are left alone.
#
#   uninstall.sh [-y|--yes]
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$HERE/common.sh"
YES=0
case "${1:-}" in -y|--yes) YES=1 ;; "") ;; *) echo "usage: uninstall.sh [-y|--yes]" >&2; exit 2 ;; esac

say() { printf '%s\n' "$*"; }
die() { printf 'error: %s\n' "$*" >&2; exit 1; }
ask_yn() {
    local a
    [ "$YES" = 1 ] && return 0
    read -r -p "$1 [y/N] " a < /dev/tty || die "no terminal for questions (use --yes)"
    case "$a" in [yYeE]*) return 0 ;; *) return 1 ;; esac
}
# NuxApps has no terminal for sudo's question; the desktop asks there.
as_root() {
    if [ ! -t 0 ] && command -v pkexec > /dev/null 2>&1; then pkexec "$@"; else sudo "$@"; fi
}

AEGNUX_HOME=$(realpath -m -- "$AEGNUX_HOME")
DRIVE=$(realpath -m -- "$WINEPREFIX/drive_c")
case "$AEGNUX_HOME" in /) die "refusing to remove '/'" ;; esac
case "$(realpath -m -- "$HOME")/" in "$AEGNUX_HOME"/*) die "refusing to remove '$AEGNUX_HOME'" ;; esac
SHARED=0
if aegnux_shared; then
    SHARED=1
    case "$DRIVE/" in "$AEGNUX_HOME"/*) die "PremiereNux's prefix is inside $AEGNUX_HOME; nothing was removed" ;; esac
fi

# The install folder has to look like one. In a shared setup it may hold little.
OURS=""
for f in wineprefix/drive_c runner/bin AE/AfterFX.exe lib/nuxfx-launch lib/nuxfx_images.so; do
    [ -e "$AEGNUX_HOME/$f" ] && OURS=$AEGNUX_HOME
done

# After Effects' own folder, unless it is in the install folder anyway. One that AE_DIR names elsewhere, such as the
# folder of a Windows installation, is not ours.
APP=""
if [ -f "$AE_DIR/AfterFX.exe" ]; then
    app=$(realpath -e -- "$AE_DIR")
    case "$app" in "$DRIVE/Program Files/Adobe/Adobe After Effects"*/"Support Files") app=${app%/Support Files} ;; esac
    case "$app/" in
        "$AEGNUX_HOME"/*) [ -n "$OURS" ] || APP=$app ;;
        "$DRIVE/Program Files/Adobe/Adobe After Effects"*) APP=$app ;;
        *) say "  not touched      $AE_DIR (not installed by NuxFX)" ;;
    esac
fi
APPS="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
MENU=""
grep -qF "/scripts/launch_ae.sh" "$APPS/nuxfx-after-effects.desktop" 2> /dev/null && MENU="$APPS/nuxfx-after-effects.desktop"
[ -n "$OURS$APP$MENU" ] || [ -f "$AEGNUX_CONFIG" ] || { say "nothing to remove: no NuxFX in $AEGNUX_HOME"; exit 0; }
[ -n "$OURS" ] || [ ! -d "$AEGNUX_HOME" ] || [ "$SHARED" = 1 ] \
    || die "$AEGNUX_HOME does not look like a NuxFX installation (no runner, wineprefix or AE)"

# Premiere Pro needs the same limit, and its installer does not write a file of its own where this one is enough.
SYSCTL=/etc/sysctl.d/99-nuxfx.conf
[ -f "$SYSCTL" ] && [ ! -f "${PRNUX_CONFIG:-${XDG_CONFIG_HOME:-$HOME/.config}/premierenux/premierenux.conf}" ] || SYSCTL=""

[ -z "$(aegnux_prefix_pids 'AfterFX[.]exe')" ] || die "Close After Effects first."

# What the Wine user saved inside the prefix that goes: folders, and projects anywhere else on its drive C:.
KEEP=()
if [ -n "$OURS" ] && case "$DRIVE/" in "$AEGNUX_HOME"/*) true ;; *) false ;; esac; then
    for u in "$DRIVE"/users/*; do
        [ -d "$u" ] && [ ! -L "$u" ] || continue
        case "$(basename "$u")" in Public|"All Users") continue ;; esac
        for d in Documents Desktop Videos Music Pictures Downloads; do
            [ -d "$u/$d" ] && [ ! -L "$u/$d" ] && [ -n "$(find "$u/$d" -mindepth 1 -print -quit 2> /dev/null)" ] && KEEP+=("$u/$d")
        done
    done
    while IFS= read -r -d '' f; do KEEP+=("$f"); done < <(find "$DRIVE" \( -path "$DRIVE/Program Files*" -o -path "$DRIVE/ProgramData" \
        -o -path "$DRIVE/windows" -o -path "$DRIVE/users" \) -prune -o -type f \( -iname '*.aep' -o -iname '*.aepx' -o -iname '*.prproj' \) -print0 2> /dev/null)
fi

say "NuxFX uninstall"
[ -n "$APP" ] && say "  After Effects    $APP ($(du -sh "$APP" 2> /dev/null | cut -f1))"
[ -n "$OURS" ] && say "  install folder   $OURS ($(du -sh "$OURS" 2> /dev/null | cut -f1))"
[ -n "$MENU" ] && say "  menu entry       $MENU"
[ -f "$AEGNUX_CONFIG" ] && say "  settings         $AEGNUX_CONFIG"
[ -n "$SYSCTL" ] && say "  /etc file        $SYSCTL (asks for your password)"
[ ${#KEEP[@]} -gt 0 ] && say "  your files       moved to ~/NuxFX-user-files-<time>/ first (${#KEEP[@]})"
[ "$SHARED" = 1 ] && say "  not touched      Premiere Pro and its Wine in $WINEPREFIX"
ask_yn "Remove all of this?" || { say "cancelled"; exit 1; }

if [ "$SHARED" = 1 ]; then
    # The same lock as the plug-in installers of both editors.
    exec {plugin_lock}>>"$(realpath -e -- "$WINEPREFIX").plugins.lock" && flock -xn "$plugin_lock" \
        || die "Close both editors and plug-in installers first."
fi
# NuxLink's links into After Effects, while both sides are still there. Sent clips and renders stay.
if [ -f "${NUXLINK_HOME:-$HOME/.local/share/nuxlink}/links.json" ]; then
    [ "$SHARED" = 1 ] && flock -u "$plugin_lock"
    AEGNUX_PREFIX="$WINEPREFIX" python3 -IB "$HERE/nuxlink.py" --unlink || say "  warn  NuxLink could not be disconnected"
    [ "$SHARED" = 1 ] && { flock -xn "$plugin_lock" || die "Close both editors and plug-in installers first."; }
fi
if [ "$SHARED" = 0 ] && [ -x "$WINE_BIN_DIR/wineserver" ]; then "$WINE_BIN_DIR/wineserver" -k > /dev/null 2>&1 || true; fi

if [ ${#KEEP[@]} -gt 0 ]; then
    SAVE="$HOME/NuxFX-user-files-$(date +%Y%m%d_%H%M%S)"
    for k in "${KEEP[@]}"; do
        dest="$SAVE/${k#"$DRIVE"/}"
        { mkdir -p -- "$(dirname "$dest")" && mv -- "$k" "$dest"; } || die "cannot move $k to $dest; nothing else was removed"
    done
    say "  ok    your files are in $SAVE"
fi
if [ -n "$APP" ]; then rm -rf -- "$APP" || die "cannot remove $APP"; fi
if [ -n "$OURS" ]; then rm -rf -- "$OURS" || die "cannot remove $OURS"; fi
[ "$SHARED" = 1 ] && rm -f -- "$WINEPREFIX/.nuxfx-shared"
rm -f -- "$AEGNUX_CONFIG"
rmdir "$(dirname "$AEGNUX_CONFIG")" 2> /dev/null || true
if [ -n "$MENU" ]; then
    rm -f -- "$MENU"
    command -v update-desktop-database > /dev/null 2>&1 && update-desktop-database "$APPS" > /dev/null 2>&1
fi
if [ -n "$SYSCTL" ]; then
    as_root rm -f "$SYSCTL" || say "  warn  $SYSCTL is still there; remove it with: sudo rm $SYSCTL"
fi
say "  ok    After Effects and NuxFX are removed"
