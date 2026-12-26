#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Launches After Effects (24.6, 26.5 or 27.0) under Wine with the dzn ICD. The apiVersion layer is optional
# (AEGNUX_APIVER_LAYER=1).
#
#   launch_ae.sh [SECONDS]   stop AE after SECONDS (default 0: no limit)
#
# If After Effects is already running in this prefix, nothing is started. AEGNUX_RESTART=1
# stops the running copy first; AE is then closed without saving. On the sound server of the Direct3D
# 12 route a silent stream keeps the sound output awake while After Effects runs (scripts/sound_keepalive.sh),
# otherwise RAM preview breaks; AEGNUX_NULL_AUDIO=1 gives After Effects a silent audio output of its
# own instead (scripts/null_audio.sh).
# Logs go to $AEGNUX_LOG_DIR/ae_<timestamp>/ (out.log, err.log, rc). The directory
# name is also written to $AEGNUX_LOG_DIR/LATEST.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$HERE/common.sh"
SECS=${1:-0}

# NuxLink changes shared plug-in paths only while both editors are closed.
if command -v flock >/dev/null && [ -d "$WINEPREFIX" ]; then
    lock_root=$(realpath -e -- "$WINEPREFIX") || exit 1
    if ! exec {plugin_lock}>>"$lock_root.plugins.lock" || ! flock -sn "$plugin_lock"; then
        echo "NuxLink is updating this prefix. Try again after pairing finishes." >&2
        exit 1
    fi
fi

RUNNING=$(aegnux_prefix_pids 'AfterFX[.]exe' | paste -sd ' ' -)
if [ -n "$RUNNING" ]; then
    if [ "${AEGNUX_RESTART:-0}" = 1 ]; then
        "$HERE/stop_ae.sh" > /dev/null 2>&1
        sleep 2
    else
        echo "After Effects is already running in this prefix (pid: $RUNNING). Close it, or run again with AEGNUX_RESTART=1 to stop it." >&2
        exit 1
    fi
fi
# The server writes user.reg when it stops, which would undo the edits made by
# clear_crash_state.sh. Stop it while no After Effects is running.
"$WINE_BIN_DIR/wineserver" -k > /dev/null 2>&1 || true
sleep 1
"$HERE/clear_crash_state.sh" > /dev/null
if [ "$(aegnux_wine_driver)" = wayland ]; then
    MISSING=$(aegnux_wayland_missing_symbols)
    if [ -n "$MISSING" ]; then
        echo "Wine's Wayland driver cannot load here: libwayland-client lacks $MISSING." >&2
        echo "Start After Effects in a session that has XWayland (DISPLAY is set; $(aegnux_pkg_hint xwayland)), or in an X11 session." >&2
        exit 1
    fi
fi
"$HERE/ae_prefs.sh"
# RAM preview breaks on a sound server with an RDP sink unless something keeps its output awake (see
# common.sh, aegnux_audio_plan, and doctor.sh, Audio). This script starts that and stops it again at the end,
# also when it is interrupted.
trap 'aegnux_audio_down' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP
aegnux_audio_up
aegnux_env
if [ "$(aegnux_vulkan_mode)" = dzn ] && [ ! -f "$VK_ICD_FILENAMES" ]; then
    echo "dzn ICD not found: $VK_ICD_FILENAMES" >&2
    echo "Run scripts/build_dzn.sh or set DZN_PREFIX; scripts/doctor.sh shows what is missing." >&2
    exit 1
fi
if [ ! -f "$AE_DIR/AfterFX.exe" ]; then
    echo "AfterFX.exe not found in $AE_DIR (set AE_DIR)" >&2
    exit 1
fi

TS=$(date +%Y%m%d_%H%M%S)
LOGD="$AEGNUX_LOG_DIR/ae_$TS"
mkdir -p "$LOGD"
echo "$LOGD" > "$AEGNUX_LOG_DIR/LATEST"
cd "$AE_DIR"

VD_SIZE=$(aegnux_virtual_desktop)
if [ -n "$VD_SIZE" ]; then
    # Wine virtual desktop: popup menus stay inside Wine's desktop window instead of becoming
    # compositor windows (on Hyprland each popup used to end the main window's fullscreen).
    echo "Launching in a Wine virtual desktop ($VD_SIZE); AEGNUX_VIRTUAL_DESKTOP=0 turns this off"
    if [ "$SECS" -gt 0 ]; then
        timeout -s TERM "$SECS" wine explorer /desktop=AfterEffects,"$VD_SIZE" AfterFX.exe > "$LOGD/out.log" 2> "$LOGD/err.log" < /dev/null
    else
        wine explorer /desktop=AfterEffects,"$VD_SIZE" AfterFX.exe > "$LOGD/out.log" 2> "$LOGD/err.log" < /dev/null
    fi
elif [ "$SECS" -gt 0 ]; then
    timeout -s TERM "$SECS" wine AfterFX.exe > "$LOGD/out.log" 2> "$LOGD/err.log" < /dev/null
else
    wine AfterFX.exe > "$LOGD/out.log" 2> "$LOGD/err.log" < /dev/null
fi
rc=$?
echo "rc=$rc" > "$LOGD/rc"
"$HERE/stop_ae.sh" > /dev/null 2>&1
echo "log directory: $LOGD (rc=$rc; 124 means the time limit ended)"
