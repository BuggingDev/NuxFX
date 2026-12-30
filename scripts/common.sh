#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Shared settings for the aegnux scripts.
#
# Each value is taken from the environment if it is set there, otherwise from the
# config file (default ~/.config/aegnux/aegnux.conf, plain KEY=value lines, written by
# build_dzn.sh), otherwise from the defaults below, which follow the aegnux layout.

AEGNUX_CONFIG="${AEGNUX_CONFIG:-${XDG_CONFIG_HOME:-$HOME/.config}/aegnux/aegnux.conf}"
# Keys read from the config file. Other lines are ignored; doctor.sh reports them.
AEGNUX_CONFIG_KEYS="AEGNUX_CACHE_BEFORE_PLAYBACK AEGNUX_THREAD_HINTS AEGNUX_FORCE_ENGLISH AEGNUX_SHARED AEGNUX_NATIVE_LAUNCH AEGNUX_SHADER_CACHE AEGNUX_IMAGE_CACHE_MB AEGNUX_VK_STARTUP AEGNUX_PRESENT_WAIT AEGNUX_MENU_TEXT AEGNUX_START_BOOST AEGNUX_CRASH_REPORTER AEGNUX_TIMER_SLACK_NS AEGNUX_PREFETCH_MB AEGNUX_CUDA_CACHE AEGNUX_GL_UPLOAD AEGNUX_FETCH_UCRT AEGNUX_PR_HOME AEGNUX_HOME AEGNUX_LAYER_DIR AEGNUX_LOG_DIR AEGNUX_TEST_DIR AEGNUX_VULKAN AEGNUX_DISABLE_CUDA AEGNUX_OPENCL AEGNUX_FORCE_DIRECTX_COMPUTE AEGNUX_VIRTUAL_DESKTOP AEGNUX_DIRECTX_DISPLAY AEGNUX_GL_DISPLAY AEGNUX_SCR_AT_STARTUP AEGNUX_GL_PREFIX AEGNUX_SYSTEM_GL AEGNUX_REP_MOVSB AEGNUX_HIDE_HOME_SCREEN AEGNUX_COACHMARKS AEGNUX_EXTRA_OVERRIDES AEGNUX_WINEDEBUG AEGNUX_APIVER_LAYER AEGNUX_WAYLAND AEGNUX_D3D12_LIBDIR AEGNUX_DEFAULT_FONT AEGNUX_NULL_AUDIO AEGNUX_SOUND_KEEPALIVE AEGNUX_AUDIO_DEVICES AEGNUX_AUDIO_LATENCY AEGNUX_MEMORY_MB AEGNUX_WINE_VERSION WINE_BIN_DIR WINEPREFIX AE_DIR MESA_SRC MESA_BUILD DZN_PREFIX AE_VERSION"
if [ -f "$AEGNUX_CONFIG" ]; then
    while IFS= read -r _aegnux_line || [ -n "$_aegnux_line" ]; do
        _aegnux_line=${_aegnux_line%$'\r'}
        case "$_aegnux_line" in *=*) ;; *) continue ;; esac
        _aegnux_key=${_aegnux_line%%=*}
        _aegnux_value=${_aegnux_line#*=}
        case " $AEGNUX_CONFIG_KEYS " in *" $_aegnux_key "*) ;; *) continue ;; esac
        case "$_aegnux_value" in
            \"*\") _aegnux_value=${_aegnux_value#\"}; _aegnux_value=${_aegnux_value%\"} ;;
            \'*\') _aegnux_value=${_aegnux_value#\'}; _aegnux_value=${_aegnux_value%\'} ;;
        esac
        if [ -z "${!_aegnux_key+x}" ]; then export "$_aegnux_key=$_aegnux_value"; fi
    done < "$AEGNUX_CONFIG"
    unset _aegnux_line _aegnux_key _aegnux_value
fi

AEGNUX_SCRIPTS_DIR=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
AEGNUX_REPO=$(cd "$AEGNUX_SCRIPTS_DIR/.." && pwd)
AEGNUX_HOME="${AEGNUX_HOME:-$HOME/.local/share/aegnux}"
WINE_BIN_DIR="${WINE_BIN_DIR:-$AEGNUX_HOME/runner/bin}"
WINEPREFIX="${WINEPREFIX:-$AEGNUX_HOME/wineprefix}"
AE_DIR="${AE_DIR:-$AEGNUX_HOME/AE}"
MESA_SRC="${MESA_SRC:-$HOME/src/mesa-25.2.8}"
MESA_BUILD="${MESA_BUILD:-$MESA_SRC/build}"
DZN_PREFIX="${DZN_PREFIX:-$AEGNUX_HOME/dzn}"
# Mesa's EGL and Direct3D 12 OpenGL driver that build_gl.sh installs (Direct3D 12 route).
AEGNUX_GL_PREFIX="${AEGNUX_GL_PREFIX:-$AEGNUX_HOME/mesa-gl}"
AEGNUX_LAYER_DIR="${AEGNUX_LAYER_DIR:-$AEGNUX_HOME/layer}"
AEGNUX_LOG_DIR="${AEGNUX_LOG_DIR:-$AEGNUX_HOME/logs}"
AEGNUX_TEST_DIR="${AEGNUX_TEST_DIR:-$AEGNUX_HOME/tests}"
# Runtime folder of the silent PulseAudio server that scripts/null_audio.sh starts, and of the
# pid files of scripts/sound_keepalive.sh.
AEGNUX_AUDIO_RUN="${AEGNUX_AUDIO_RUN:-$AEGNUX_HOME/audio/run}"
aegnux_shared() {
    [ "${AEGNUX_SHARED:-0}" = 1 ] || [ -f "$WINEPREFIX/.nuxfx-shared" ]
}

# Vulkan driver: auto (dzn on the Direct3D 12 route, the host's own driver elsewhere), dzn or system.
AEGNUX_VULKAN="${AEGNUX_VULKAN:-auto}"
# Where the GPU driver of the Direct3D 12 route installs its user-space libraries (libd3d12.so,
# libdxcore.so and libcuda.so.1).
AEGNUX_D3D12_LIBDIR="${AEGNUX_D3D12_LIBDIR:-/usr/lib/wsl/lib}"
# After Effects 26 and newer run with Microsoft's vcruntime140_1.dll (C++ exception handling) next to AfterFX.exe: Wine's
# own mishandles the C++ exceptions of the Photoshop engine (TIFF and Photoshop output, Vibrance and Brightness & Contrast in
# software mode failed). SHA-256 of the file in Microsoft's Visual C++ 14.44 redistributable (install.sh unpacks it).
AEGNUX_VCRUNTIME140_1_SHA=1f2d41c4aa5db0bc33ebf7b66d72943a817d7ce6cbe880502a9403823633093f
# Wine runner: install.sh takes the newest Wine TkG staging build of Kron4ek/Wine-Builds (amd64-wow64) and looks it up
# on GitHub every time it runs, so running it again updates the runner. AEGNUX_WINE_VERSION pins a version (for example
# 11.23). The version below is the newest one this checkout was tested with; install.sh takes it when GitHub cannot be
# asked.
AEGNUX_WINE_TESTED=11.23
AEGNUX_WINE_TESTED_SHA=ff46fd9db0feeeadef682062eabfece270e3ef5da910a7092725a18505c07ab8

export AEGNUX_CONFIG AEGNUX_HOME WINE_BIN_DIR WINEPREFIX AE_DIR MESA_SRC MESA_BUILD
export DZN_PREFIX AEGNUX_GL_PREFIX AEGNUX_LAYER_DIR AEGNUX_LOG_DIR AEGNUX_TEST_DIR AEGNUX_VULKAN AEGNUX_D3D12_LIBDIR AEGNUX_AUDIO_RUN

# aegnux_wine_release [VERSION]: prints "VERSION SHA256 URL" of a Wine TkG staging build (amd64-wow64) of
# Kron4ek/Wine-Builds: VERSION, or the newest one when it is empty. Only releases named N.N or N.N-rcN that have the
# package count (the repository also holds other builds, such as Proton), and only with the SHA-256 that GitHub
# publishes for the file. Prints nothing and fails when GitHub cannot be asked or has no such build (needs curl and
# python3).
aegnux_wine_release() {
    local api="https://api.github.com/repos/Kron4ek/Wine-Builds/releases"
    command -v curl > /dev/null 2>&1 && command -v python3 > /dev/null 2>&1 || return 1
    if [ -n "${1:-}" ]; then api="$api/tags/$1"; else api="$api?per_page=60"; fi
    curl -fsSL --max-time 30 -H 'Accept: application/vnd.github+json' "$api" 2> /dev/null | python3 -I -c '
import json, re, sys
want = sys.argv[1]
try:
    releases = json.load(sys.stdin)
except ValueError:
    sys.exit(1)
if isinstance(releases, dict):
    releases = [releases]
best = None
for r in releases:
    if not isinstance(r, dict) or r.get("draft"):
        continue
    tag = r.get("tag_name") or ""
    m = re.fullmatch(r"(\d+)\.(\d+)(?:-rc(\d+))?", tag)
    if not m or (want and tag != want):
        continue
    name = "wine-%s-staging-tkg-amd64-wow64.tar.xz" % tag
    for a in r.get("assets") or []:
        digest = a.get("digest") or ""
        if a.get("name") == name and re.fullmatch(r"sha256:[0-9a-f]{64}", digest):
            # a release candidate comes before the release of the same number
            key = (int(m[1]), int(m[2]), m[3] is None, int(m[3] or 0))
            if best is None or key > best[0]:
                best = (key, tag, digest[7:], a.get("browser_download_url") or "")
if best is None or not best[3].startswith("https://github.com/Kron4ek/Wine-Builds/releases/download/"):
    sys.exit(1)
print(best[1], best[2], best[3])
' "${1:-}"
}

# True when FILE is a complete x86-64 Windows DLL: MZ and PE headers, machine x86-64, every section inside the file, and
# the checksum of the PE header (Microsoft's system files carry one) equal to the one computed over the file. A copy
# from a Windows partition can be damaged without any error (a file the NTFS driver cannot decompress, a partition of a
# hibernated Windows): Wine then fails with "error c000012f" for every program, as the file is in system32.
aegnux_pe64_ok() {
    [ -f "$1" ] && command -v python3 > /dev/null 2>&1 || return 1
    python3 -I -c '
import struct, sys
try:
    b = open(sys.argv[1], "rb").read()
    if b[:2] != b"MZ":
        sys.exit(1)
    o = struct.unpack_from("<I", b, 0x3c)[0]
    if b[o:o + 4] != b"PE\0\0":
        sys.exit(1)
    machine, nsec = struct.unpack_from("<HH", b, o + 4)
    optsize = struct.unpack_from("<H", b, o + 20)[0]
    if machine != 0x8664 or struct.unpack_from("<H", b, o + 24)[0] != 0x20b:
        sys.exit(1)
    for i in range(nsec):
        rawsize, rawoff = struct.unpack_from("<II", b, o + 24 + optsize + 40 * i + 16)
        if rawoff + rawsize > len(b):
            sys.exit(1)
    want = struct.unpack_from("<I", b, o + 88)[0]
    if want:
        data = b[:o + 88] + b"\0\0\0\0" + b[o + 92:]
        if len(data) % 2:
            data += b"\0"
        total = sum(struct.unpack("<%dH" % (len(data) // 2), data))
        while total >> 16:
            total = (total & 0xffff) + (total >> 16)
        if total + len(b) != want:
            sys.exit(1)
except (OSError, struct.error):
    sys.exit(1)
' "$1" 2> /dev/null
}

# True on the Direct3D 12 route: the GPU is reachable through Direct3D 12 (/dev/dxg), so Vulkan
# comes from Mesa's dzn and OpenGL from Mesa's d3d12 driver. False on a host with a native GPU
# driver (the host-driver route).
is_d3d12_host() {
    [ -e /dev/dxg ]
}

# Prints "dzn" or "system".
aegnux_vulkan_mode() {
    case "$AEGNUX_VULKAN" in
        dzn|system) echo "$AEGNUX_VULKAN" ;;
        *) if is_d3d12_host; then echo dzn; else echo system; fi ;;
    esac
}

aegnux_dzn_icd() {
    echo "$DZN_PREFIX/share/vulkan/icd.d/dzn_icd.x86_64.json"
}

# Writes the ICD manifest of the dzn library in DZN_PREFIX (build_dzn.sh and fetch_prebuilt.sh both install one).
aegnux_write_dzn_icd() {
    mkdir -p "$DZN_PREFIX/share/vulkan/icd.d"
    cat > "$(aegnux_dzn_icd)" <<EOF
{
    "ICD": {
        "api_version": "1.3.318",
        "library_arch": "64",
        "library_path": "$DZN_PREFIX/lib/libvulkan_dzn.so"
    },
    "file_format_version": "1.0.1"
}
EOF
}

# The key that ties a prebuilt Mesa package (prebuilt/manifest.txt) to the patches it was built with: the sha256 of
# the "hash  name" lines of patches/*.patch in name order. A changed, added or removed patch gives another key.
aegnux_series_hash() {
    (cd "$AEGNUX_REPO/patches" && LC_ALL=C sha256sum -- *.patch) | sha256sum | cut -d' ' -f1
}

# The display server Wine talks to: "x11" or "wayland". After Effects was verified with Wine's
# X11 driver, which on a Wayland desktop runs through XWayland (GNOME, KDE Plasma, sway and the
# others start it). Wine's own Wayland driver is only used when asked for or when there is no X
# display at all.
#   AEGNUX_WAYLAND=auto (default)  x11 when DISPLAY is set, wayland when only WAYLAND_DISPLAY is set
#   AEGNUX_WAYLAND=0               always x11
#   AEGNUX_WAYLAND=1               always wayland (experimental)
# The Wine virtual desktop size to launch After Effects in ("1920x1080"), or empty for a plain window.
# On Hyprland a context menu is a managed top-level window, and the moment it maps Hyprland drops the
# main window's fullscreen state (measured: fullscreen>>1, then openwindow for the popup and
# fullscreen>>0 in the same millisecond). Inside a Wine virtual desktop the popup never becomes a
# compositor window, so fullscreen survives right-clicks and menus sit at the requested position.
# AEGNUX_VIRTUAL_DESKTOP=0 turns it off, "WxH" forces that size, "1" forces it on (1920x1080 unless
# hyprctl reports the focused monitor). Unset: on only in a Hyprland session
# (HYPRLAND_INSTANCE_SIGNATURE set), where the measured failure occurs.
aegnux_virtual_desktop() {
    case "${AEGNUX_VIRTUAL_DESKTOP:-auto}" in
        0|off|none) return 0 ;;
        *x*) echo "${AEGNUX_VIRTUAL_DESKTOP}" ;;
        *)
            if [ "${AEGNUX_VIRTUAL_DESKTOP:-auto}" = 1 ] || [ -n "${HYPRLAND_INSTANCE_SIGNATURE:-}" ]; then
                local wh=""
                if command -v hyprctl > /dev/null 2>&1; then
                    wh=$(hyprctl monitors -j 2>/dev/null | python3 -c "
import json, sys
try:
    ms = [m for m in json.load(sys.stdin) if m.get('focused')] or []
    if ms: print('%dx%d' % (ms[0]['width'], ms[0]['height']))
except Exception:
    pass
" 2>/dev/null)
                fi
                echo "${wh:-1920x1080}"
            fi
            ;;
    esac
}

aegnux_wine_driver() {
    case "${AEGNUX_WAYLAND:-auto}" in
        1|wayland) echo wayland ;;
        0|x11) echo x11 ;;
        *)
            if [ -n "${DISPLAY:-}" ]; then
                echo x11
            elif [ -n "${WAYLAND_DISPLAY:-}" ]; then
                echo wayland
            else
                echo x11
            fi
            ;;
    esac
}

# Prints the libwayland-client symbols that Wine's Wayland driver needs and the installed library
# lacks (nothing when it can load). The runner is built against libwayland 1.23 or newer and calls
# wl_display_create_queue_with_name; with an older libwayland (Ubuntu 24.04 has 1.22) the driver does
# not load and Wine says "no driver could be loaded". The X11 driver is not affected.
aegnux_wayland_missing_symbols() {
    local so="$WINE_BIN_DIR/../lib/wine/x86_64-unix/winewayland.so"
    [ -f "$so" ] || return 0
    command -v ldd > /dev/null 2>&1 || return 0
    ldd -r "$so" 2>&1 | sed -n 's/^undefined symbol: \(wl_[A-Za-z0-9_]*\).*/\1/p' | sort -u | paste -sd ' ' -
}

# Wine names the user folder of the prefix after the Unix login name.
aegnux_win_user() {
    id -un
}

# Wine's Documents folder may point to a localized XDG directory such as Belgeler.
aegnux_english_marker() {
    printf '%s/drive_c/users/%s/Documents/ae_force_english.txt\n' "$WINEPREFIX" "$(aegnux_win_user)"
}

aegnux_ae_roaming() {
    echo "$WINEPREFIX/drive_c/users/$(aegnux_win_user)/AppData/Roaming/Adobe/After Effects"
}

# major.minor of the installed AE (the name of its preferences folder, e.g. 24.6),
# read from AMT/application.xml. Prints nothing if it cannot be found.
aegnux_product_version() {
    local xml="$1/AMT/application.xml" line version=''
    local product='<Data key="ProductVersion">([0-9][0-9.]*)'
    local specifier='<Data key="Specifier">aftereffects-([0-9][0-9.]*)<'
    [ -f "$xml" ] && [ -r "$xml" ] || return 0
    # The AEFT payload has a BridgeTalk specifier before Adobe setup writes ProductVersion.
    while IFS= read -r line || [ -n "$line" ]; do
        if [[ $line =~ $product ]]; then
            version=${BASH_REMATCH[1]}
            break
        elif [[ -z $version && $line =~ $specifier ]]; then
            version=${BASH_REMATCH[1]}
        fi
    done < "$xml"
    if [[ ${2:-} == short && $version =~ ^([0-9]+[.][0-9]+) ]]; then
        version=${BASH_REMATCH[1]}
    fi
    printf '%s\n' "$version"
}

aegnux_ae_version() {
    aegnux_product_version "$AE_DIR" short
}

# Prints each AE preferences folder in the prefix, one per AE version (24.6, ...).
aegnux_ae_pref_dirs() {
    local d
    for d in "$(aegnux_ae_roaming)"/[0-9]*.[0-9]*/; do
        if [ -d "$d" ]; then printf '%s\n' "${d%/}"; fi
    done
}

# aegnux_set_pref FILE SECTION KEY VALUE: sets KEY = VALUE inside ["SECTION"] of an AE preferences
# file (a string value is passed with its quotes, '"1"'), adding the key or the section when it is
# missing. AE's files end lines with CRLF.
aegnux_set_pref() {
    local file=$1 section=$2 key=$3 value=$4 tmp
    tmp=$(mktemp) || return 1
    tr -d '\r' < "$file" | awk -v sec="[\"$section\"]" -v key="$key" -v val="$value" '
        function out() { print "\t\"" key "\" = " val }
        $0 == sec { insec = 1; seen = 1; print; next }
        /^\[/ { if (insec && !done) { out(); done = 1 } insec = 0; print; next }
        insec && index($0, "\t\"" key "\" = ") == 1 { out(); done = 1; next }
        { print }
        END { if (insec && !done) out(); if (!seen) { print ""; print sec; out() } }
    ' | sed 's/$/\r/' > "$tmp" && cat "$tmp" > "$file"
    rm -f "$tmp"
}

# aegnux_memory_size [MEMINFO]: the memory in MiB that After Effects is told the machine has (scripts/tools/memory_size.c),
# or nothing to tell it the truth. It fills all of it with previews but what its preferences leave to other programs (3 GB
# of 32), however much those hold. So this is half of what is available at the start, 8 GB at least, and what it leaves.
# AEGNUX_MEMORY_MB sets how much After Effects may fill, 0 tells the truth.
aegnux_memory_size() {
    local version file reserved=
    version=$(aegnux_ae_version)
    file="$(aegnux_ae_roaming)"
    file="${file%/*}/dynamiclinkmanager/$version/memorybalancer${version%%.*}.xml"
    if [ -f "$file" ]; then
        reserved=$(tr -d '\r\n' < "$file" |
            sed -n 's/.*<key>memorytouseforotherapplications<\/key> *<int [^>]*>\([0-9]*\)<.*/\1/p')
    fi
    awk -v chosen="${AEGNUX_MEMORY_MB:-}" -v reserved="${reserved:-3221225472}" '
        /^MemTotal:/ { total = int($2 / 1024) }
        /^MemAvailable:/ { size = int($2 / 2048) }
        END {
            if (chosen ~ /^[0-9]+$/) size = chosen + 0
            else if (size > 0 && size < 8192) size = 8192
            if (size > 0) size += int(reserved / 1048576)
            if (size > 0 && size < total) print size
        }' "${1:-/proc/meminfo}"
}

# aegnux_get_pref FILE SECTION KEY: prints the value of KEY in ["SECTION"] as it is written in the file (nothing
# when it is not there).
aegnux_get_pref() {
    tr -d '\r' < "$1" | awk -v sec="[\"$2\"]" -v key="$3" '
        $0 == sec { insec = 1; next }
        /^\[/ { insec = 0 }
        insec && index($0, "\t\"" key "\" = ") == 1 { sub(/^[^=]*= /, ""); print; exit }
    '
}

# PIDs of this user's processes whose command line matches the pgrep pattern $1 and whose
# environment has this prefix's WINEPREFIX. Other prefixes and other programs do not match.
aegnux_prefix_pids() {
    local pid helper="${AEGNUX_PR_HOME:-$HOME/.local/share/premierenux}/lib/premierenux-latency"
    if [ "$1" = 'AfterFX[.]exe' ] && [ "${AEGNUX_NATIVE_LAUNCH:-1}" = 1 ] && aegnux_shared && [ -x "$helper" ]; then
        "$helper" afterfx-pids && return 0
    fi
    for pid in $(pgrep -u "$(id -u)" -f "$1" 2> /dev/null); do
        # (2> first: the error of a process that is gone, or one that is not ours, comes from the < redirection)
        if tr '\0' '\n' 2> /dev/null < "/proc/$pid/environ" | grep -qxF "WINEPREFIX=$WINEPREFIX"; then
            echo "$pid"
        fi
    done
}

# The GPUs that Wine shows to Windows programs, one "vendor id<TAB>name" line each (for example
# "10de<TAB>NVIDIA GeForce RTX 4060 Ti 8GB"): the PCI devices it writes into the prefix registry when it starts
# with a display. Nothing before that.
aegnux_wine_gpus() {
    [ -f "$WINEPREFIX/system.reg" ] || return 0
    tr -d '\r' < "$WINEPREFIX/system.reg" | awk '
        /^\[/ { ven = ""; i = index($0, "\\\\Enum\\\\PCI\\\\VEN_"); if (i > 0) ven = tolower(substr($0, i + 17, 4)); next }
        ven != "" && index($0, "\"DeviceDesc\"=\"") == 1 { name = substr($0, 15); sub(/"$/, "", name); print ven "\t" name; ven = "" }
    ' | sort -u
}

# The name of a PCI vendor id as aegnux_wine_gpus prints it.
aegnux_gpu_vendor_name() {
    case "$1" in
        10de) echo NVIDIA ;;
        1002|1022) echo AMD ;;
        8086) echo Intel ;;
        1414) echo Microsoft ;;
        *) echo "vendor $1" ;;
    esac
}

# The vendor of the host's display GPU (AMD, NVIDIA, Intel or empty when lspci cannot tell):
# the first VGA/3D controller's id in lspci -nn output, for example "[1002:73df]".
aegnux_host_gpu_vendor() {
    local ven
    ven=$(lspci -nn 2>/dev/null | grep -iE "VGA compatible controller|3D controller|Display controller" \
        | grep -oE "\[[0-9a-fA-F]{4}:[0-9a-fA-F]{4}\]" | tail -n 1 | tr -d '[]' | cut -d: -f1 | tr 'A-F' 'a-f')
    [ -n "$ven" ] || return 0
    aegnux_gpu_vendor_name "$ven"
}

# An AMD OpenCL ICD is installed (ROCm's amdocl64, amdgpu-pro's, or Mesa's Rusticl for an AMD
# GPU): an *.icd file under an OpenCL vendors directory whose name says amd, rocm or amdocl.
# Wine's opencl.dll is a thunk to the host's libOpenCL, so such an ICD is what After Effects
# sees as its OpenCL device.
aegnux_amd_opencl() {
    local f
    for f in /usr/share/OpenCL/vendors/*.icd /etc/OpenCL/vendors/*.icd; do
        [ -e "$f" ] || continue
        case "$(basename "$f" .icd)" in
            *amd*|*rocm*|*amdocl*) return 0 ;;
        esac
        grep -qiE "amdocl|rocm|amdgpu" "$f" 2>/dev/null && return 0
    done
    return 1
}

# The ROCm/amdgpu-pro OpenCL ICD file, when it is installed. After Effects' device check
# requires the platform vendor to be AMD's, which Mesa's Rusticl ("Mesa/X.org") fails
# (measured with GPUSniffer on an RX 6700 XT), so only this ICD is offered to AE; Rusticl
# alone is reported by doctor.sh but not pinned.
aegnux_rocm_opencl_icd() {
    local f
    for f in /etc/OpenCL/vendors/amdocl64.icd /usr/share/OpenCL/vendors/amdocl64.icd \
             /etc/OpenCL/vendors/amdocl*.icd /usr/share/OpenCL/vendors/amdocl*.icd; do
        [ -e "$f" ] && { echo "$f"; return 0; }
    done
    return 1
}

# The OpenCL device names clinfo reports, one per line (for example the ROCm device
# "gfx1031" and Mesa Rusticl's "AMD Radeon RX 6700 XT ..."), empty without clinfo.
aegnux_opencl_device_name() {
    command -v clinfo > /dev/null 2>&1 || return 0
    clinfo -l 2>/dev/null | sed -n 's/^.*Device #[0-9]*: //p'
}

# OpenCL acceleration on this host: an AMD GPU with its OpenCL ICD installed, unless
# AEGNUX_OPENCL=0. After Effects 2024's GPUFoundation has an OpenCL backend next to CUDA
# and DirectX, so this is the AMD counterpart of the CUDA bridge (Advanced 3D still
# needs CUDA and stays unavailable).
aegnux_amd_opencl_enabled() {
    [ "${AEGNUX_OPENCL:-1}" = 0 ] && return 1
    aegnux_amd_opencl && [ "$(aegnux_host_gpu_vendor)" = AMD ]
}

aegnux_env() {
    export PATH="$WINE_BIN_DIR:$PATH"
    export WINEPREFIX
    if [ "${AEGNUX_FORCE_ENGLISH:-0}" = 1 ]; then
        export LANGUAGE=en_US:en
        if LC_ALL=C locale -a 2>/dev/null | LC_ALL=C grep -Eix 'en_US\.utf-?8' >/dev/null; then
            export LC_ALL=en_US.UTF-8 LANG=en_US.UTF-8
        fi
    fi
    local overrides="mscoree,mshtml=" ae_version
    ae_version=${1:-$(aegnux_ae_version)}
    if aegnux_shared; then
        overrides="$overrides;winemenubuilder.exe=d;d2d1,d3dcompiler_47=n,b"
        if [ "$(aegnux_wine_driver)" = x11 ]; then
            overrides="$overrides;winewayland.drv=d"
        else
            overrides="$overrides;winex11.drv=d"
        fi
        if [[ "$ae_version" == 27.* ]]; then overrides="$overrides;ucrtbase=n,b"; fi
    elif [ -f "$AE_DIR/nuxfx_d2d1.dll" ]; then
        overrides="$overrides;d2d1=n,b"                 # the library of build_d2d1.sh
    fi
    # AEGNUX_DISABLE_CUDA=1: AE gets no CUDA (nvcuda and nvcuvid are disabled), and dzn does
    # not query CUDA (DZN_DEBUG=nocudauuid, patch 18). AE then renders in software and
    # reports Advanced 3D as unsupported.
    if [ "${AEGNUX_DISABLE_CUDA:-0}" = 1 ]; then
        overrides="$overrides;nvcuda,nvcuvid=d"
        case ",${DZN_DEBUG:-}," in
            *,nocudauuid,*) ;;
            *) export DZN_DEBUG="${DZN_DEBUG:+$DZN_DEBUG,}nocudauuid" ;;
        esac
    fi
    # AMD + ROCm OpenCL: Wine's opencl.dll is the thunk to the host's libOpenCL, so After
    # Effects enumerates the ROCm device (GPUSniffer measured on an RX 6700 XT: the Rusticl
    # device is there too but AE rejects its platform vendor). The builtin must not be
    # forced when the OpenCL shim is in the AE folder: "opencl=b" alone would load Wine's
    # builtin and never the shim in $AE_DIR, and the Advanced 3D gate would stay shut.
    # AEGNUX_OPENCL=0 leaves the enumeration alone, as on a host without the ROCm ICD.
    if aegnux_amd_opencl_enabled && aegnux_rocm_opencl_icd > /dev/null; then
        if [ -f "$AE_DIR/opencl.dll" ]; then
            overrides="$overrides;opencl=n,b"
        else
            overrides="$overrides;opencl=b"
        fi
        [ -z "${OCL_ICD_VENDORS:-}" ] && export OCL_ICD_VENDORS="$(aegnux_rocm_opencl_icd)"
    fi
    if [ -n "${AEGNUX_EXTRA_OVERRIDES:-}" ]; then overrides="$overrides;$AEGNUX_EXTRA_OVERRIDES"; fi
    # Overrides already set in the caller's environment come last, so they take precedence.
    if [ -n "${WINEDLLOVERRIDES:-}" ]; then overrides="$overrides;$WINEDLLOVERRIDES"; fi
    export WINEDLLOVERRIDES="$overrides"
    # After Effects 2026's mochaAE plug-in (mochashape4ae_adobe.aex) finds its Qt libraries through a side-by-side
    # ".config" file (probing privatePath=".\Resources\mochaui\bin"), which Wine does not read: the plug-in fails to
    # load and After Effects stops at a box "The following plugins have failed to load" behind its splash screen.
    # Putting that folder on the Windows PATH lets the libraries be found.
    # (After Effects 24 does not need it and is left as it was tested.)
    local mocha_bin="$AE_DIR/Plug-ins/Effects/mochaAE/Resources/mochaui/bin"
    case "$ae_version" in 2[6-9].*|[3-9][0-9].*) ;; *) mocha_bin="" ;; esac
    if [ -n "$mocha_bin" ] && [ -d "$mocha_bin" ]; then
        case ";${WINEPATH:-};" in
            *";Z:${mocha_bin//\//\\};"*) ;;
            *) export WINEPATH="Z:${mocha_bin//\//\\}${WINEPATH:+;$WINEPATH}" ;;
        esac
    fi
    export WINEDEBUG="${WINEDEBUG:-${AEGNUX_WINEDEBUG:-err+module,err+d3d,err+dxgi,err+vulkan,warn+d3d,err+seh}}"
    # With the X11 driver the Wayland socket is hidden from Wine and from the programs it starts:
    # that is the setup the tests ran in, and a Wine that sees both prefers its Wayland driver.
    if [ "$(aegnux_wine_driver)" = x11 ]; then unset WAYLAND_DISPLAY; fi
    if [ "$(aegnux_vulkan_mode)" = dzn ]; then
        export VK_ICD_FILENAMES="$(aegnux_dzn_icd)"
        # DXVK 3.0.1 refuses a device without storageBuffer8BitAccess, and dzn reports it
        # only when this driconf option is on. Without it DXVK fails to start ("No adapters
        # found") and After Effects shows a black window. Mesa reads *.conf from here as well
        # as from ~/.config/drirc.
        local drirc_dir="$DZN_PREFIX/share/drirc.d"
        if [ -d "$DZN_PREFIX" ]; then
            mkdir -p "$drirc_dir" 2> /dev/null
            if [ ! -f "$drirc_dir/50-nuxfx-dzn.conf" ]; then
                cat > "$drirc_dir/50-nuxfx-dzn.conf" 2> /dev/null <<'EOF'
<driconf>
    <device driver="dzn">
        <application name="Default">
            <option name="dzn_enable_8bit_loads_stores" value="true" />
        </application>
    </device>
</driconf>
EOF
            fi
            if [ ! -f "$drirc_dir/00-mesa-defaults.conf" ] && [ -f "$MESA_SRC/src/util/00-mesa-defaults.conf" ]; then
                cp "$MESA_SRC/src/util/00-mesa-defaults.conf" "$drirc_dir/" 2> /dev/null
            fi
            export DRIRC_CONFIGDIR="$drirc_dir"
        fi
        # Optional apiVersion layer. Patch 04 made it unnecessary in all tests.
        if [ "${AEGNUX_APIVER_LAYER:-0}" = 1 ]; then
            export VK_LAYER_PATH="$AEGNUX_LAYER_DIR"
            export VK_LOADER_LAYERS_ENABLE=VK_LAYER_AEGNUX_apiversion
        fi
    elif [ "$(aegnux_host_gpu_vendor)" = AMD ] && [ -z "${VK_ICD_FILENAMES:-}" ]; then
        # Native AMD host: name the RADV ICD so Wine (DXVK, vkd3d-proton, AE's DirectX
        # display) gets the real GPU and not a software device the loader might list first.
        # A preset VK_ICD_FILENAMES always wins.
        local icd
        for icd in /usr/share/vulkan/icd.d/radeon_icd.x86_64.json /usr/share/vulkan/icd.d/radeon_icd.json \
                   /usr/lib64/libvulkan_radeon.so /usr/share/vulkan/icd.d/radeon_icd*.json; do
            case "$icd" in *".json") [ -e "$icd" ] && { export VK_ICD_FILENAMES="$icd"; break; } ;; esac
        done
    fi
    # On the Direct3D 12 route OpenGL must go through Mesa's D3D12 Gallium driver; without it the
    # UI falls back to llvmpipe (CPU). Hosts with a native driver keep their own GL driver.
    if is_d3d12_host && [ -z "${GALLIUM_DRIVER:-}" ]; then export GALLIUM_DRIVER=d3d12; fi
    # Wine draws After Effects' Composition panel with OpenGL through EGL. The distribution's
    # Mesa is not used when build_gl.sh installed Mesa 25.2.8's EGL and d3d12 driver: with
    # Mesa 26 (Arch Linux, Fedora 44) the panel stayed empty, and the Mesa of every
    # distribution differs. The private libEGL.so.1 comes first in the library path.
    # AEGNUX_SYSTEM_GL=1 keeps the distribution's OpenGL.
    if is_d3d12_host && [ "${AEGNUX_SYSTEM_GL:-0}" != 1 ] && [ -f "$AEGNUX_GL_PREFIX/lib/libEGL.so.1" ]; then
        case ":${LD_LIBRARY_PATH:-}:" in
            *":$AEGNUX_GL_PREFIX/lib:"*) ;;
            *) export LD_LIBRARY_PATH="$AEGNUX_GL_PREFIX/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" ;;
        esac
    fi
    # Wine turns every EGL device into a GPU. Besides the real one, Mesa lists a software "vgem"
    # render node (the display stack of this route has one), and when the user can open
    # /dev/dri/card0 (the video group on Arch Linux) it starts that device too. Wine then reports
    # a second NVIDIA adapter, "D3D12 (NVIDIA ...)", that After Effects' System Compatibility
    # Report rejects (a dialog on every start that waits for a click). Naming the driver stops
    # Mesa from building a screen for vgem, so the device is skipped; the display's own EGL path
    # (software winsys) does not change.
    if is_d3d12_host && [ -z "${MESA_LOADER_DRIVER_OVERRIDE:-}" ]; then export MESA_LOADER_DRIVER_OVERRIDE=d3d12; fi
    # After Effects shows every frame with glTexSubImage2D, and Mesa's d3d12 driver copies the
    # frame into its upload buffer one row (about 5 KB) at a time. From 4 KB up glibc's memcpy
    # uses "rep movsb", and on the shared-memory mappings of the Direct3D 12 route that
    # instruction runs at about 45 MB/s (vector loops: about 2 GB/s). RAM preview then showed
    # about 7 frames a second, a fifth of real time. Raising glibc's rep movsb threshold keeps
    # memcpy on the vector loops. AEGNUX_REP_MOVSB=1 keeps glibc's default.
    if is_d3d12_host && [ "${AEGNUX_REP_MOVSB:-0}" != 1 ]; then
        case ":${GLIBC_TUNABLES:-}:" in
            *:glibc.cpu.x86_rep_movsb_threshold=*) ;;
            *) export GLIBC_TUNABLES="${GLIBC_TUNABLES:+$GLIBC_TUNABLES:}glibc.cpu.x86_rep_movsb_threshold=0x40000000" ;;
        esac
    fi
    aegnux_audio_env
}

# Audio. RAM preview works with a sound server that works and with no audio device at all. The sound
# server of the Direct3D 12 route's display stack (its output is an RDP sink) is neither: it suspends its output after
# 5 idle seconds, and a stream that was created corked meanwhile (After Effects opens its stream when it
# starts and uncorks it when a preview starts) is not resumed properly. The uncork is answered after
# two seconds or never and the stream never asks for data, so After Effects' audio thread hangs, stopping a
# preview takes a second longer, and the next preview does not start (docs/troubleshooting.md,
# tests/run_pulse_resume_test.sh). aegnux_audio_plan says what is done about it:
#   host       nothing: the machine's sound server as it is (or none, which works as well)
#   keepalive  a silent stream keeps the RDP sink awake (scripts/sound_keepalive.sh; sound works)
#   nodevice   After Effects is told there is no audio device (dvaaudiodevice.ForceNoDevices, set by
#              ae_prefs.sh): an RDP sink and nothing to play the silent stream (neither pacat nor python3),
#              or AEGNUX_AUDIO_DEVICES=0
#   null       a silent PulseAudio server of its own (AEGNUX_NULL_AUDIO=1, scripts/null_audio.sh)
# AEGNUX_SOUND_KEEPALIVE=auto (default) uses keepalive for an RDP sink only; 0 never, 1 always.
#
# A PULSE_SERVER that names a socket which is not there is dropped: it keeps libpulse, and so Wine's
# audio driver, from looking at the default location (the Direct3D 12 route's display stack sets one even
# when it has no audio).
aegnux_audio_env() {
    if [ "${AEGNUX_NULL_AUDIO:-0}" = 1 ]; then
        export PULSE_SERVER="unix:$AEGNUX_AUDIO_RUN/native"
        return 0
    fi
    case "${PULSE_SERVER:-}" in
        unix:*) [ -S "${PULSE_SERVER#unix:}" ] || unset PULSE_SERVER ;;
    esac
    return 0
}

# True when an output of the sound server After Effects will use is an RDP sink (the sound server of
# the Direct3D 12 route's display stack has one).
aegnux_sound_sink_is_rdp() {
    aegnux_audio_env
    if command -v pactl > /dev/null 2>&1; then
        local sinks
        if sinks=$(timeout -k 0.2 1 pactl list short sinks 2>/dev/null); then
            [[ "$sinks" == *module-rdp-sink* ]]
            return $?
        fi
    fi
    [ "${PULSE_SERVER:-}" = "unix:/mnt/wslg/PulseServer" ]
}

# Prints host, keepalive, nodevice or null (see above).
aegnux_audio_plan() {
    if [ "${AEGNUX_NULL_AUDIO:-0}" = 1 ]; then echo null; return 0; fi
    if [ "${AEGNUX_AUDIO_DEVICES:-1}" = 0 ]; then echo nodevice; return 0; fi
    case "${AEGNUX_SOUND_KEEPALIVE:-auto}" in
        0) echo host; return 0 ;;
        1) ;;
        *) aegnux_sound_sink_is_rdp || { echo host; return 0; } ;;
    esac
    # Wine without libpulse has no PulseAudio driver, so there is nothing to keep awake
    aegnux_have_lib libpulse.so.0 || { echo host; return 0; }
    if aegnux_can_play_silence; then echo keepalive; else echo nodevice; fi
}

# True when something can play the silent stream: pacat, or python3 with scripts/tools/silent_stream.py.
aegnux_can_play_silence() {
    # AEGNUX_SILENCE_PLAYER=python uses the python3 player even when pacat is installed (the tests use it)
    [ "${AEGNUX_SILENCE_PLAYER:-auto}" != python ] && command -v pacat > /dev/null 2>&1 && return 0
    command -v python3 > /dev/null 2>&1 && [ -f "$AEGNUX_SCRIPTS_DIR/tools/silent_stream.py" ]
}

# Starts what the audio plan needs and remembers it for aegnux_audio_down. The caller is the process
# the silent stream lives for.
aegnux_audio_up() {
    local was
    AEGNUX_AUDIO_STARTED=""
    case "${1:-$(aegnux_audio_plan)}" in
        null)
            was=1
            "$AEGNUX_SCRIPTS_DIR/null_audio.sh" --check > /dev/null 2>&1 || was=0
            if "$AEGNUX_SCRIPTS_DIR/null_audio.sh" > /dev/null; then
                [ "$was" = 0 ] && AEGNUX_AUDIO_STARTED=null
            else
                echo "note: scripts/null_audio.sh could not start the silent audio output" >&2
            fi
            ;;
        keepalive)
            if "$AEGNUX_SCRIPTS_DIR/sound_keepalive.sh" --parent "$$" > /dev/null; then
                AEGNUX_AUDIO_STARTED=keepalive
            else
                echo "note: scripts/sound_keepalive.sh could not start the silent stream; RAM preview may break (docs/troubleshooting.md)" >&2
            fi
            ;;
    esac
    return 0
}
aegnux_audio_down() {
    case "${AEGNUX_AUDIO_STARTED:-}" in
        null) "$AEGNUX_SCRIPTS_DIR/null_audio.sh" --stop > /dev/null 2>&1 ;;
        keepalive) "$AEGNUX_SCRIPTS_DIR/sound_keepalive.sh" --release "$$" > /dev/null 2>&1 ;;
    esac
    AEGNUX_AUDIO_STARTED=""
    return 0
}

# Prints what gives After Effects an audio output on this machine and returns 0, or returns 1
# when there is none (After Effects then plays no sound; RAM preview works without).
aegnux_sound_found() {
    local sock
    aegnux_audio_env
    if [ "${AEGNUX_NULL_AUDIO:-0}" = 1 ]; then
        if command -v pactl > /dev/null 2>&1 && timeout 5 pactl info > /dev/null 2>&1; then
            echo "the silent output of scripts/null_audio.sh (a PulseAudio server of its own)"
            return 0
        fi
        return 1
    fi
    if aegnux_have_lib libpulse.so.0; then
        if command -v pactl > /dev/null 2>&1; then
            # pactl speaks to PulseAudio and to PipeWire's PulseAudio server alike
            if timeout 5 pactl info > /dev/null 2>&1; then echo "a PulseAudio or PipeWire server answers"; return 0; fi
        else
            case "${PULSE_SERVER:-}" in
                unix:*) sock=${PULSE_SERVER#unix:} ;;
                "") sock="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/pulse/native" ;;
                *) echo "PULSE_SERVER=$PULSE_SERVER (not checked)"; return 0 ;;
            esac
            if [ -S "$sock" ]; then echo "a PulseAudio or PipeWire socket exists: $sock"; return 0; fi
        fi
    fi
    if grep -q '[0-9]' /proc/asound/cards 2> /dev/null && aegnux_have_lib libasound.so.2; then
        echo "an ALSA sound card is present"
        return 0
    fi
    return 1
}

# For the tests that start After Effects. AEGNUX_TEST_AUDIO chooses its audio output:
#   auto (default)  what launch_ae.sh does (aegnux_audio_plan): the machine's sound server, with the silent
#                   stream when it is an RDP sink
#   host            the machine's sound server as it is, no silent stream (the sound server of the Direct3D
#                   12 route breaks RAM preview then: tests/run_ae_ram_preview_cycles_test.sh fails)
#   null            a silent PulseAudio server of its own (scripts/null_audio.sh, needs pulseaudio and pactl)
#   none            no audio device (a PULSE_SERVER that refuses connections)
# aegnux_test_audio_down stops what aegnux_test_audio_up started.
aegnux_test_audio_up() {
    case "${AEGNUX_TEST_AUDIO:-auto}" in
        host) export AEGNUX_SOUND_KEEPALIVE=0; return 0 ;;
        none) export PULSE_SERVER=tcp:127.0.0.1:9; return 0 ;;
        null) export AEGNUX_NULL_AUDIO=1 ;;
    esac
    aegnux_audio_up
}
aegnux_test_audio_down() {
    aegnux_audio_down
}

# Package manager family of this distribution: apt, dnf, pacman, zypper or other.
aegnux_family() {
    local family=""
    if [ -r /etc/os-release ]; then
        family=$(. /etc/os-release; echo " ${ID:-} ${ID_LIKE:-} ")
    fi
    case "$family" in
        *" debian "*|*" ubuntu "*) echo apt ;;
        *" fedora "*|*" rhel "*|*" centos "*) echo dnf ;;
        *" arch "*) echo pacman ;;
        *" suse "*|*" opensuse "*) echo zypper ;;
        *) echo other ;;
    esac
}

# Shared libraries the Wine runner opens with dlopen at run time. Wine does not stop when one
# is missing, it switches the feature off. Without libXcomposite.so.1 it cannot show OpenGL
# child windows, so After Effects' Composition panel stays black although the frames render.
# (The names were read from the runner: strings on winex11.so and the other unix libraries.)
# libpulse.so.0 is linked by winepulse.so, the audio driver for PulseAudio and PipeWire; without it
# Wine has no audio driver and After Effects plays no sound.
AEGNUX_WINE_SONAMES="libX11.so.6 libXext.so.6 libXi.so.6 libXrandr.so.2 libXrender.so.1 libXfixes.so.3 libXcursor.so.1 libXcomposite.so.1 libXinerama.so.1 libXxf86vm.so.1 libxkbcommon.so.0 libxkbregistry.so.0 libfreetype.so.6 libfontconfig.so.1 libgnutls.so.30 libEGL.so.1 libGL.so.1 libpulse.so.0"

# Prints the sonames of AEGNUX_WINE_SONAMES that the dynamic linker does not know. ldconfig
# lives in /sbin on Debian, which is not in an ordinary user's PATH.
aegnux_wine_libs_missing() {
    local ld cache s
    ld=$(command -v ldconfig 2> /dev/null || echo /sbin/ldconfig)
    cache=$("$ld" -p 2> /dev/null) || return 0
    for s in $AEGNUX_WINE_SONAMES; do
        grep -q "^[[:space:]]*$s ([^)]*x86-64" <<< "$cache" || echo "$s"
    done
}

# True when the dynamic linker knows the 64-bit shared library $1 (soname).
aegnux_have_lib() {
    local ld
    ld=$(command -v ldconfig 2> /dev/null || echo /sbin/ldconfig)
    "$ld" -p 2> /dev/null | grep -q "^[[:space:]]*$1 ([^)]*x86-64"
}

# Shared libraries the prebuilt Mesa packages link (the NEEDED entries of libvulkan_dzn.so, libEGL.so.1 and
# libgallium: readelf -d). A build from source finds them through the development packages instead.
AEGNUX_MESA_SONAMES="libdrm.so.2 libexpat.so.1 libzstd.so.1 libz.so.1 libxcb.so.1 libX11-xcb.so.1 libxcb-dri3.so.0 libxcb-present.so.0 libxcb-xfixes.so.0 libxcb-sync.so.1 libxcb-randr.so.0 libxcb-shm.so.0 libxcb-keysyms.so.1 libxshmfence.so.1 libwayland-client.so.0"

# Prints the sonames of AEGNUX_MESA_SONAMES that the dynamic linker does not know.
aegnux_mesa_libs_missing() {
    local s
    for s in $AEGNUX_MESA_SONAMES; do aegnux_have_lib "$s" || echo "$s"; done
}

# True when the Vulkan headers are installed (the tests that build a native Vulkan program need them).
aegnux_have_vulkan_headers() {
    echo '#include <vulkan/vulkan.h>' | cc -E -x c - > /dev/null 2>&1
}

# Prints the package that provides shared library $1 on this distribution. dnf and zypper
# install a package by the library it provides, so only apt and pacman need a table.
aegnux_soname_pkg() {
    local s=$1
    case "$(aegnux_family):$s" in
        apt:libX11.so.6) echo libx11-6 ;;
        apt:libXext.so.6) echo libxext6 ;;
        apt:libXi.so.6) echo libxi6 ;;
        apt:libXrandr.so.2) echo libxrandr2 ;;
        apt:libXrender.so.1) echo libxrender1 ;;
        apt:libXfixes.so.3) echo libxfixes3 ;;
        apt:libXcursor.so.1) echo libxcursor1 ;;
        apt:libXcomposite.so.1) echo libxcomposite1 ;;
        apt:libXinerama.so.1) echo libxinerama1 ;;
        apt:libXxf86vm.so.1) echo libxxf86vm1 ;;
        apt:libxkbcommon.so.0) echo libxkbcommon0 ;;
        apt:libxkbregistry.so.0) echo libxkbregistry0 ;;
        apt:libfreetype.so.6) echo libfreetype6 ;;
        apt:libfontconfig.so.1) echo libfontconfig1 ;;
        apt:libgnutls.so.30) echo libgnutls30 ;;
        apt:libEGL.so.1) echo libegl1 ;;
        apt:libGL.so.1) echo libgl1 ;;
        apt:libpulse.so.0) echo libpulse0 ;;
        apt:libdrm.so.2) echo libdrm2 ;;
        apt:libexpat.so.1) echo libexpat1 ;;
        apt:libzstd.so.1) echo libzstd1 ;;
        apt:libz.so.1) echo zlib1g ;;
        apt:libxcb.so.1) echo libxcb1 ;;
        apt:libX11-xcb.so.1) echo libx11-xcb1 ;;
        apt:libxcb-dri3.so.0) echo libxcb-dri3-0 ;;
        apt:libxcb-present.so.0) echo libxcb-present0 ;;
        apt:libxcb-xfixes.so.0) echo libxcb-xfixes0 ;;
        apt:libxcb-sync.so.1) echo libxcb-sync1 ;;
        apt:libxcb-randr.so.0) echo libxcb-randr0 ;;
        apt:libxcb-shm.so.0) echo libxcb-shm0 ;;
        apt:libxcb-keysyms.so.1) echo libxcb-keysyms1 ;;
        apt:libxshmfence.so.1) echo libxshmfence1 ;;
        apt:libwayland-client.so.0) echo libwayland-client0 ;;
        pacman:libdrm.so.2) echo libdrm ;;
        pacman:libexpat.so.1) echo expat ;;
        pacman:libzstd.so.1) echo zstd ;;
        pacman:libz.so.1) echo zlib ;;
        pacman:libxcb.so.1|pacman:libxcb-dri3.so.0|pacman:libxcb-present.so.0|pacman:libxcb-xfixes.so.0|pacman:libxcb-sync.so.1|pacman:libxcb-randr.so.0|pacman:libxcb-shm.so.0) echo libxcb ;;
        pacman:libX11-xcb.so.1) echo libx11 ;;
        pacman:libxcb-keysyms.so.1) echo xcb-util-keysyms ;;
        pacman:libxshmfence.so.1) echo libxshmfence ;;
        pacman:libwayland-client.so.0) echo wayland ;;
        pacman:libX11.so.6) echo libx11 ;;
        pacman:libXext.so.6) echo libxext ;;
        pacman:libXi.so.6) echo libxi ;;
        pacman:libXrandr.so.2) echo libxrandr ;;
        pacman:libXrender.so.1) echo libxrender ;;
        pacman:libXfixes.so.3) echo libxfixes ;;
        pacman:libXcursor.so.1) echo libxcursor ;;
        pacman:libXcomposite.so.1) echo libxcomposite ;;
        pacman:libXinerama.so.1) echo libxinerama ;;
        pacman:libXxf86vm.so.1) echo libxxf86vm ;;
        pacman:libxkbcommon.so.0|pacman:libxkbregistry.so.0) echo libxkbcommon ;;
        pacman:libfreetype.so.6) echo freetype2 ;;
        pacman:libfontconfig.so.1) echo fontconfig ;;
        pacman:libgnutls.so.30) echo gnutls ;;
        pacman:libEGL.so.1|pacman:libGL.so.1) echo libglvnd ;;
        pacman:libpulse.so.0) echo libpulse ;;
        dnf:*|zypper:*) echo "'$s()(64bit)'" ;;
        *) echo "$s" ;;
    esac
}

# openSUSE ships several Python versions side by side, and a capability such as
# python3dist(packaging) can resolve to the module of another version than the python3 that
# runs the build. Prints the package prefix of the python3 in PATH (python313).
aegnux_suse_python() {
    python3 -c 'import sys; print("python%d%d" % sys.version_info[:2])' 2> /dev/null || echo python3
}

# Prints an install command for generic package names on this distribution. The
# names are hints; check them against your release. A name that looks like a shared
# library (libXcomposite.so.1) is turned into the package that provides it.
aegnux_pkg_hint() {
    local family out p
    family=$(aegnux_family)
    case "$family" in
        apt) out="sudo apt install" ;;
        dnf) out="sudo dnf install" ;;
        pacman) out="sudo pacman -S --needed" ;;
        zypper) out="sudo zypper install" ;;
        *) out="install (names may differ):" ;;
    esac
    for p in "$@"; do
        case "$p" in lib*.so.*) p=$(aegnux_soname_pkg "$p") ;; esac
        case "$family:$p" in
            apt:gcc|apt:gcc-c++) p=build-essential ;;
            pacman:gcc) p=base-devel ;;
            pacman:gcc-c++) p=gcc ;;
            apt:mesa-dri) p=libgl1-mesa-dri ;;
            dnf:mesa-dri) p=mesa-dri-drivers ;;
            pacman:mesa-dri) p=mesa ;;
            zypper:mesa-dri) p=Mesa-dri ;;
            apt:vulkan-loader|zypper:vulkan-loader) p=libvulkan1 ;;
            pacman:vulkan-loader) p=vulkan-icd-loader ;;
            apt:xz) p=xz-utils ;;
            apt:awk|dnf:awk|pacman:awk|zypper:awk) p=gawk ;;
            apt:which) p=debianutils ;;
            dnf:procps|pacman:procps) p=procps-ng ;;
            pacman:pipx) p=python-pipx ;;
            apt:ninja|dnf:ninja) p=ninja-build ;;
            pacman:python3-mako) p=python-mako ;;
            pacman:pulseaudio-utils) p=libpulse ;;
            pacman:python3) p=python ;;
            zypper:python3-mako) p="$(aegnux_suse_python)-Mako" ;;
            dnf:pkg-config|pacman:pkg-config|zypper:pkg-config) p=pkgconf ;;
            dnf:x11-utils) p=xwininfo ;;
            pacman:x11-utils) p=xorg-xwininfo ;;
            zypper:x11-utils) p=xwininfo ;;
            dnf:xvfb) p=xorg-x11-server-Xvfb ;;
            zypper:xvfb) p=xorg-x11-server-Xvfb ;;
            pacman:xvfb) p=xorg-server-xvfb ;;
            dnf:libx11-dev|zypper:libx11-dev) p=libX11-devel ;;
            pacman:libx11-dev) p=libx11 ;;
            apt:glslangValidator) p=glslang-tools ;;
            dnf:glslangValidator|pacman:glslangValidator) p=glslang ;;
            zypper:glslangValidator) p=glslang-devel ;;
            apt:libvulkan-dev) ;;
            dnf:libvulkan-dev) p=vulkan-loader-devel ;;
            pacman:libvulkan-dev) p="vulkan-headers vulkan-icd-loader" ;;
            zypper:libvulkan-dev) p=vulkan-devel ;;
            apt:mingw-gcc) p=gcc-mingw-w64-x86-64 ;;
            dnf:mingw-gcc) p=mingw64-gcc ;;
            pacman:mingw-gcc) p=mingw-w64-gcc ;;
            zypper:mingw-gcc) p=mingw64-cross-gcc ;;
            apt:xwayland) ;;
            dnf:xwayland) p=xorg-x11-server-Xwayland ;;
            pacman:xwayland) p=xorg-xwayland ;;
            zypper:xwayland) p=xwayland ;;
            apt:amd-opencl) p=rocm-opencl-runtime ;;
            dnf:amd-opencl) p=rocm-opencl ;;
            pacman:amd-opencl) p=rocm-opencl-runtime ;;
            zypper:amd-opencl) p=rocm-opencl-runtime ;;
            apt:vulkan-tools|dnf:vulkan-tools|pacman:vulkan-tools|zypper:vulkan-tools) p=vulkan-tools ;;
        esac
        case " $out " in *" $p "*) ;; *) out="$out $p" ;; esac
    done
    echo "$out"
}


# Development packages the dzn and OpenGL builds need besides the build tools (the pkg-config
# modules and programs Mesa 25.2.8 configures with). The names were checked by installing
# them on fresh Ubuntu 24.04, Debian 13, Fedora 44 and Arch Linux images; openSUSE gets
# capabilities (pkgconfig(...), file paths) instead of package names.
aegnux_mesa_dev_hint() {
    local family="" py
    if [ -r /etc/os-release ]; then
        family=$(. /etc/os-release; echo " ${ID:-} ${ID_LIKE:-} ")
    fi
    case "$family" in
        *" debian "*|*" ubuntu "*)
            echo "sudo apt install bison flex glslang-tools python3-yaml python3-packaging libdrm-dev libexpat1-dev zlib1g-dev libelf-dev libzstd-dev libwayland-dev wayland-protocols libx11-xcb-dev libxcb1-dev libxcb-dri3-dev libxcb-present-dev libxcb-randr0-dev libxcb-shm0-dev libxcb-sync-dev libxcb-xfixes0-dev libxcb-keysyms1-dev libxrandr-dev libxshmfence-dev spirv-tools" ;;
        *" fedora "*|*" rhel "*|*" centos "*)
            echo "sudo dnf install bison flex glslang python3-pyyaml python3-packaging libdrm-devel expat-devel zlib-devel libzstd-devel elfutils-libelf-devel wayland-devel wayland-protocols-devel libxcb-devel libX11-devel libXrandr-devel libxshmfence-devel xcb-util-keysyms-devel spirv-tools-devel" ;;
        *" arch "*)
            echo "sudo pacman -S --needed bison flex glslang python-yaml python-packaging libdrm expat zlib zstd libelf wayland wayland-protocols libx11 libxcb libxrandr libxshmfence xcb-util-keysyms spirv-tools" ;;
        *" suse "*|*" opensuse "*)
            # zypper installs by capability, which is more reliable than guessing package names;
            # the Python modules need the prefix of the python3 in use (see aegnux_suse_python)
            py=$(aegnux_suse_python)
            echo "sudo zypper install bison flex glslang-devel wayland-devel $py-PyYAML $py-packaging 'pkgconfig(libdrm)' 'pkgconfig(expat)' 'pkgconfig(zlib)' 'pkgconfig(libzstd)' 'pkgconfig(libelf)' 'pkgconfig(wayland-client)' 'pkgconfig(wayland-server)' 'pkgconfig(wayland-protocols)' 'pkgconfig(x11-xcb)' 'pkgconfig(xcb)' 'pkgconfig(xcb-dri3)' 'pkgconfig(xcb-present)' 'pkgconfig(xcb-randr)' 'pkgconfig(xcb-shm)' 'pkgconfig(xcb-sync)' 'pkgconfig(xcb-xfixes)' 'pkgconfig(xcb-keysyms)' 'pkgconfig(xrandr)' 'pkgconfig(xshmfence)' 'pkgconfig(SPIRV-Tools)'" ;;
        *) echo "install the development packages for: bison flex glslangValidator wayland-scanner libdrm expat zlib zstd libelf wayland x11-xcb xcb xcb-dri3 xcb-present xcb-randr xcb-shm xcb-sync xcb-xfixes xcb-keysyms xrandr xshmfence SPIRV-Tools" ;;
    esac
}

# Prints what the dzn build is missing, one item per line: programs, python modules, a
# meson that is too old (Mesa 25.2.8 needs 1.4 or newer) and pkg-config modules.
aegnux_build_missing() {
    local t m ver
    for t in meson ninja pkg-config git python3 bison flex glslangValidator wayland-scanner; do
        if ! command -v "$t" > /dev/null 2>&1; then if [ "$t" = meson ]; then echo "meson (1.4 or newer; install it with: pipx install meson)"; else echo "$t"; fi; fi
    done
    command -v cc > /dev/null 2>&1 || echo gcc
    command -v c++ > /dev/null 2>&1 || echo "g++ (the C++ compiler: gcc-c++ on Fedora and openSUSE)"
    for m in mako yaml packaging; do
        python3 -c "import $m" 2> /dev/null || echo "python3 module $m"
    done
    if command -v meson > /dev/null 2>&1; then
        ver=$(meson --version 2> /dev/null)
        case "$ver" in
            0.*|1.[0-3]|1.[0-3].*) echo "meson $ver is too old (1.4 or newer; install it with: pipx install meson)" ;;
        esac
    fi
    if command -v pkg-config > /dev/null 2>&1; then
        for m in libdrm expat zlib libzstd libelf wayland-client wayland-server wayland-protocols x11-xcb xcb xcb-dri3 xcb-present xcb-randr xcb-shm xcb-sync xcb-xfixes xcb-keysyms xrandr xshmfence SPIRV-Tools; do
            pkg-config --exists "$m" 2> /dev/null || echo "pkg-config module $m"
        done
    fi
}
