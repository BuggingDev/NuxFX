#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Launches After Effects (24.6, 26.5 or 27.0) under Wine with the dzn ICD. The apiVersion layer is optional
# (AEGNUX_APIVER_LAYER=1).
#
#   launch_ae.sh [SECONDS] [AFTERFX ARGS...]   stop AE after SECONDS (default 0: no limit); extra arguments go to AfterFX.exe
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
# Desktop entries and NuxApps share one network policy. Apply it before
# starting Wine so a new wineserver and all editor children inherit it.
if [ -e "$WINEPREFIX/.nuxapps-nuxfx.offline" ] && [ "${NUX_NETWORK_MODE:-}" != offline ]; then
    net="$HOME/.local/share/nuxapps/nux-run"
    if [ ! -x "$net" ]; then
        echo "Offline mode requires the NuxApps network helper. Open NuxApps first." >&2
        exit 125
    fi
    exec "$net" offline "$BASH" "${BASH_SOURCE[0]}" "$@"
fi
# Optional native CSS profile. Re-enter once inside the per-launch mount namespace.
control="${XDG_CONFIG_HOME:-$HOME/.config}/nuxcontrol"
profile="$HOME/.local/lib/nuxcontrol/profile"
if [ "${NUX_PROFILE:-1}" = 1 ] && [ -s "$control/ae.css" ] && [ -x "$profile" ]; then
    export NUX_PROFILE=0
    exec "$profile" ae "$control/ae.css" "$control" "$WINEPREFIX/drive_c" "$AE_DIR" \
        "$BASH" "$HERE/launch_ae.sh" "$@"
fi
SECS=${1:-0}
shift || true

ae_version=$(aegnux_ae_version)
if [ "${AEGNUX_FETCH_UCRT:-0}" = 1 ] &&
        [[ "$ae_version" == 27.* ]] && grep -aq "Wine builtin DLL" "$WINEPREFIX/drive_c/windows/system32/ucrtbase.dll"; then
    if ! "$HERE/shared_ucrt.sh" --download; then
        msg="After Effects needs Microsoft UCRT. Close both editors and retry with internet access or run install.sh --windows DIR."
        echo "$msg" >&2
        command -v notify-send >/dev/null && notify-send NuxFX "$msg"
        exit 1
    fi
fi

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
if aegnux_shared; then
    # A session lock belongs to this launcher. A Wine helper can outlive the editor.
    exec {ae_lock}<"$AE_DIR" && flock -n "$ae_lock" || {
        echo "After Effects is already starting in this prefix." >&2
        exit 1
    }
elif "$WINE_BIN_DIR/wineserver" -k > /dev/null 2>&1; then
    timeout 8 "$WINE_BIN_DIR/wineserver" -w || exit 1
fi
# RAM preview breaks on a sound server with an RDP sink unless something keeps its output awake (see
# common.sh, aegnux_audio_plan, and doctor.sh, Audio). This script starts that and stops it again at the end,
# also when it is interrupted.
prefetch=
watcher=
settle=
editor=
native=
if [ "${AEGNUX_NATIVE_LAUNCH:-1}" = 1 ] && [ -x "$AEGNUX_HOME/lib/nuxfx-launch" ]; then
    native="$AEGNUX_HOME/lib/nuxfx-launch"
fi
cleanup_ae() {
    local pid
    trap '' INT TERM HUP
    # A short-lived worker may have finished hours ago. Only signal live
    # jobs owned by this shell, never a new process using its old PID.
    for pid in $(jobs -pr); do
        if [[ $pid == "$watcher" || $pid == "$settle" || $pid == "$prefetch" || $pid == "$editor" ]]; then
            kill -TERM "$pid" 2>/dev/null || true
        fi
    done
    for pid in "$watcher" "$settle" "$prefetch" "$editor"; do
        if [ -n "$pid" ]; then wait "$pid" 2>/dev/null || true; fi
    done
    aegnux_audio_down
    if [ -n "${plugin_lock:-}" ]; then flock -u "$plugin_lock"; fi
    if [ -n "${ae_lock:-}" ]; then flock -u "$ae_lock"; fi
}
trap cleanup_ae EXIT
trap 'exit 130' INT
trap 'exit 143' TERM HUP
if aegnux_shared; then
    media_core="$WINEPREFIX/drive_c/Program Files/Adobe/Common/Plug-ins/7.0/MediaCore"
    [ -d "$media_core" ] && export AEGNUX_MEDIA_CORE="$media_core"
fi
preload=()
# Adobe's modules are mapped from the module cache instead of being read into memory (scripts/tools/images.h).
images="$AEGNUX_HOME/cache/images"
image_map="$AEGNUX_HOME/lib/nuxfx_images.so"
unset AEGNUX_IMAGE_DIR
if [ "${AEGNUX_IMAGE_CACHE_MB:-6144}" != 0 ] && [ -f "$image_map" ] && [[ "$image_map" != *[[:space:]:]* ]] &&
        mkdir -p -m 700 "$images"; then
    export AEGNUX_IMAGE_DIR="$images"
    preload+=("$image_map")
fi
# Disabled menu entries without Wine's white shadow, which looks like doubled letters (scripts/tools/menu_text.c).
menu_text="$AEGNUX_HOME/lib/nuxfx_menu.so"
if [ "${AEGNUX_MENU_TEXT:-1}" = 1 ] && [ -f "$menu_text" ] && [[ "$menu_text" != *[[:space:]:]* ]]; then
    preload+=("$menu_text")
fi

# Direct2D reads its brushes back from the constant buffers it writes. In memory of the graphics card that takes about
# 3 ms for each step of the time indicator; in ordinary memory it takes none that shows. A setting of yours stays.
case "${DXVK_CONFIG:-}" in
    *cachedDynamicResources*) ;;
    *) export DXVK_CONFIG="${DXVK_CONFIG:+$DXVK_CONFIG;}d3d11.cachedDynamicResources = c" ;;
esac
# The first start after a boot reads the pages that an earlier one needed (scripts/tools/startup_pages.c).
startup_pages=()
if mkdir -p "$AEGNUX_HOME/cache"; then
    startup_pages=("$AEGNUX_HOME/cache/startup.pages" "$AEGNUX_HOME/cache/images" "$WINE_BIN_DIR/.." "$AE_DIR"
        "$WINEPREFIX/drive_c/windows" "$WINEPREFIX/drive_c/Program Files/Adobe/Common" "$WINEPREFIX/drive_c/Program Files/Common Files/Adobe")
fi
if [ -n "$native" ] && [ "${AEGNUX_PREFETCH_MB:-64}" != 0 ]; then
    (cd "$AE_DIR" && exec "$native" --prefetch "$$" "${startup_pages[@]}") </dev/null >/dev/null 2>&1 &
    prefetch=$!
fi
"$HERE/clear_crash_state.sh" > /dev/null
if [ "$(aegnux_wine_driver)" = wayland ]; then
    MISSING=$(aegnux_wayland_missing_symbols)
    if [ -n "$MISSING" ]; then
        echo "Wine's Wayland driver cannot load here: libwayland-client lacks $MISSING." >&2
        echo "Start After Effects in a session that has XWayland (DISPLAY is set; $(aegnux_pkg_hint xwayland)), or in an X11 session." >&2
        exit 1
    fi
fi
audio_plan=$(aegnux_audio_plan)
AEGNUX_LAUNCH_AUDIO="$audio_plan" "$HERE/ae_prefs.sh" || exit 1
aegnux_audio_up "$audio_plan"
aegnux_env "$ae_version"
# Compiled interface shaders are kept between starts (scripts/build_shader_cache.sh).
unset AEGNUX_SHADER_CACHE_FILE
if [ "${AEGNUX_SHADER_CACHE:-1}" = 1 ] && mkdir -p "$AEGNUX_HOME/cache"; then
    shader_file="$AEGNUX_HOME/cache/shaders.bin"
    export AEGNUX_SHADER_CACHE_FILE="\\\\?\\unix${shader_file//\//\\}"
fi
# Adobe's crash reporter waits a second at every start for a helper that does not work under Wine. This switch is Adobe's.
if [ "${AEGNUX_CRASH_REPORTER:-0}" != 1 ]; then export DVA_DISABLE_CRASH_REPORTER="${DVA_DISABLE_CRASH_REPORTER:-1}"; fi
# Panels open faster with a Vulkan layer for NVIDIA's swapchains (scripts/tools/vk_startup.c).
vk_layer="$AEGNUX_HOME/lib/vulkan"
if [ "${AEGNUX_VK_STARTUP:-1}" = 1 ] && [ -f "$vk_layer/nuxfx_startup.json" ] && [ -e /proc/driver/nvidia/version ] &&
        [ "$(aegnux_vulkan_mode)" != dzn ] && [ "$(aegnux_wine_driver)" != wayland ] && [[ "$vk_layer" != *:* ]]; then
    export VK_ADD_LAYER_PATH="$vk_layer${VK_ADD_LAYER_PATH:+:$VK_ADD_LAYER_PATH}"
    export VK_INSTANCE_LAYERS="VK_LAYER_NUXFX_startup${VK_INSTANCE_LAYERS:+:$VK_INSTANCE_LAYERS}"
fi
# A panel or dialog shows its frame with the present that brings it (scripts/tools/vk_present.c).
if [ "${AEGNUX_PRESENT_WAIT:-1}" = 1 ] && [ -f "$vk_layer/nuxfx_present.json" ] && [ -f "$vk_layer/nuxfx_present.so" ] &&
        [ "$(aegnux_vulkan_mode)" != dzn ] && [ "$(aegnux_wine_driver)" = x11 ] && [[ "$vk_layer" != *:* ]]; then
    case ":${VK_ADD_LAYER_PATH:-}:" in
        *":$vk_layer:"*) ;;
        *) export VK_ADD_LAYER_PATH="$vk_layer${VK_ADD_LAYER_PATH:+:$VK_ADD_LAYER_PATH}" ;;
    esac
    export VK_INSTANCE_LAYERS="VK_LAYER_NUXFX_present${VK_INSTANCE_LAYERS:+:$VK_INSTANCE_LAYERS}" NUXFX_PRESENT=1
fi
if aegnux_shared; then
    export PRNUX_UI_TEXT="${PRNUX_UI_TEXT:-1}" PRNUX_SURFACE_FLUSH_MS="${PRNUX_SURFACE_FLUSH_MS:-1}"
fi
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
cd "$AE_DIR" || exit 1
if [ -n "${NUX_COLORS:-}" ]; then
    "$WINE_BIN_DIR/wine" "$HOME/.local/lib/nuxcontrol/palette.exe" || echo "Cannot apply Wine colors" >&2
    unset NUX_COLORS
fi

command_line=()
if [ "$SECS" -gt 0 ]; then command_line+=(timeout -s TERM "$SECS"); fi
if [ -n "$native" ]; then command_line+=("$native"); fi
frames="${AEGNUX_PR_HOME:-$HOME/.local/share/premierenux}/lib/premierenux_frames.so"
if aegnux_shared && [ "${AEGNUX_DISABLE_CUDA:-0}" != 1 ] && [ -f "$WINEPREFIX/drive_c/windows/system32/nvcuda.dll" ] &&
        [ -f "$frames" ] && [[ "$frames" != *[[:space:]:]* ]]; then
    export PRNUX_CUDA_CACHE="${AEGNUX_CUDA_CACHE:-0}" PRNUX_GL_UPLOAD="${AEGNUX_GL_UPLOAD:-0}"
    if [ "$PRNUX_CUDA_CACHE" = 1 ] || [ "$PRNUX_GL_UPLOAD" = 1 ]; then
        preload+=("$frames")
    fi
fi
# After Effects sizes its previews by the memory that is available now, not by all of it.
memory="$AEGNUX_HOME/lib/nuxfx_memory.so"
unset NUXFX_MEMORY_MB
if [ -f "$memory" ] && [[ "$memory" != *[[:space:]:]* ]]; then
    NUXFX_MEMORY_MB=$(aegnux_memory_size)
    if [ -n "$NUXFX_MEMORY_MB" ]; then
        export NUXFX_MEMORY_MB
        preload+=("$memory")
    fi
fi
if [ "${#preload[@]}" -gt 0 ]; then
    libraries=$(IFS=:; echo "${preload[*]}")
    command_line+=(env "LD_PRELOAD=$libraries${LD_PRELOAD:+:$LD_PRELOAD}")
fi
command_line+=("$WINE_BIN_DIR/wine")
VD_SIZE=$(aegnux_virtual_desktop)
if [ -n "$VD_SIZE" ]; then
    # Wine virtual desktop: popup menus stay inside Wine's desktop window instead of becoming
    # compositor windows (on Hyprland each popup used to end the main window's fullscreen).
    echo "Launching in a Wine virtual desktop ($VD_SIZE); AEGNUX_VIRTUAL_DESKTOP=0 turns this off"
    command_line+=(explorer "/desktop=AfterEffects,$VD_SIZE")
fi
# While it starts, After Effects goes before other applications (not before the desktop itself). It gets a systemd scope of
# its own for that; without one it starts as before. The slice is named, or systemd nests the scope in one more slice
# and the weight has nothing to compete with. The scope also keeps all but 2 GB of After Effects out of the swap: under load
# the kernel moved cached preview frames there while a third of the memory was free.
scope=
if [ "${AEGNUX_START_BOOST:-1}" = 1 ] && command -v busctl > /dev/null 2>&1; then scope="app-nuxfx-$$.scope"; fi
(
    if [ -n "$scope" ]; then
        timeout 2 busctl --user --quiet call org.freedesktop.systemd1 /org/freedesktop/systemd1 org.freedesktop.systemd1.Manager \
            StartTransientUnit 'ssa(sv)a(sa(sv))' "$scope" fail 7 PIDs au 1 "$BASHPID" Description s "After Effects" Slice s app.slice \
            CollectMode s inactive-or-failed CPUWeight t 10000 IOWeight t 10000 \
            MemorySwapMax t 2147483648 0 > /dev/null 2>&1
    fi
    if [ -n "${ae_lock:-}" ]; then exec {ae_lock}<&-; fi
    if [ -n "${plugin_lock:-}" ]; then exec {plugin_lock}>&-; fi
    export NUXFX_EDITOR=1                                # NuxLink listens in this After Effects
    if [ "${NUX_HIDE_LINK:-0}" = 1 ]; then unset NUXFX_EDITOR; fi
    exec "${command_line[@]}" AfterFX.exe "$@"
) > "$LOGD/out.log" 2> "$LOGD/err.log" < /dev/null &
editor=$!
if [ -n "$native" ]; then
    "$native" --settle "$$" "${scope:--}" "${startup_pages[@]}" > /dev/null 2>&1 < /dev/null &
    settle=$!
fi
if [ -n "$native" ] && [ "${AEGNUX_THREAD_HINTS:-1}" = 1 ] &&
        [ "$SECS" = 0 ] && [ -z "$VD_SIZE" ]; then
    "$native" --watch "$$" "$editor" > "$LOGD/threads.log" 2>&1 < /dev/null &
    watcher=$!
fi
# Fonts installed while After Effects is open reach its font menu through this helper of NuxApps. It ends with
# After Effects.
font_helper="$HOME/.local/share/nuxapps/nux-fonts"
if [ "$SECS" = 0 ] && [ -x "$font_helper" ]; then
    "$font_helper" 1 "$editor" "$WINE_BIN_DIR/wine" > "$LOGD/fonts.log" 2>&1 < /dev/null &
fi
wait "$editor"
rc=$?
editor=
echo "rc=$rc" > "$LOGD/rc"
# Copy the modules that this session had to read. After Effects has closed; this ends by itself.
if [ -n "${AEGNUX_IMAGE_DIR:-}" ] && [ -s "$AEGNUX_IMAGE_DIR/wanted" ] && [ -x "$AEGNUX_HOME/lib/nuxfx-images" ]; then
    # A new start need not wait for this.
    if [ -n "${ae_lock:-}" ]; then flock -u "$ae_lock"; fi
    "$AEGNUX_HOME/lib/nuxfx-images" "$AEGNUX_IMAGE_DIR" "${AEGNUX_IMAGE_CACHE_MB:-6144}" > "$LOGD/images.log" 2>&1
fi
if ! aegnux_shared || [ "$rc" = 124 ]; then "$HERE/stop_ae.sh" > /dev/null 2>&1; fi
echo "log directory: $LOGD (rc=$rc; 124 means the time limit ended)"
exit "$rc"
