#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# One-command installer: asks every question first (After Effects folder, plugin and
# extension folders, install folder), shows the plan, then installs without further input:
# system packages, Wine runner, dzn (Direct3D 12 route), Wine prefix, DXVK, vkd3d-proton, the CUDA
# bridge, After Effects and your plugins. Safe to run again: finished parts are skipped.
# The Wine runner is the newest Wine TkG staging build, looked up on GitHub every time, so running the installer
# again updates it. AEGNUX_WINE_VERSION=11.23 ./install.sh pins a version.
#
#   ./install.sh [options]
#     -y, --yes            take every default (needs an After Effects folder it can find,
#                          or --ae-dir)
#     --ae-dir DIR         After Effects "Support Files" folder (the one with AfterFX.exe)
#     --ae-zip FILE        extract Support Files from a local ZIP without launching Setup
#     --shared             reuse PremiereNux's installed Wine runner, prefix and MediaCore
#     --windows DIR        folder that holds "Program Files" of your Windows installation (After Effects 26 and
#                          newer also need its "Adobe Desktop Common" and the machine learning models of Roto Brush;
#                          found by themselves next to --ae-dir)
#     --plugins DIR        folder of .aex plugins to import (repeatable)
#     --extensions DIR     folder of CEP extensions to import (repeatable)
#     --home DIR           install folder (default ~/.local/share/aegnux)
#     --no-packages        do not install system packages
#     --no-cuda            do not install the CUDA bridge
#     --no-opencl          do not use the AMD ROCm OpenCL ICD (After Effects then renders in software)
#     --no-dzn             do not install dzn (default on native Linux)
#     --build-from-source  build dzn and Mesa's OpenGL driver here instead of downloading the prebuilt
#                          packages of this project (also: AEGNUX_PREBUILT=0)
#     --force              redo parts that look finished
#     --dry-run            show the plan and the commands, change nothing
#     -h, --help           this text
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)

YES=0; DRY=0; FORCE=0; PACKAGES=1; CUDA=1; OPENCL=1; DZN=auto; PREBUILT=1
OPT_ZIP=""; SHARED=0; OPT_HOME=""; OPT_AE=""; OPT_WIN=""; PLUGIN_DIRS=(); EXT_DIRS=()
while [ $# -gt 0 ]; do
    case "$1" in
        -y|--yes) YES=1 ;;
        --shared) SHARED=1 ;;
        --ae-zip) OPT_ZIP=${2:?--ae-zip requires a file}; shift ;;
        --ae-dir) OPT_AE=${2:-}; shift ;;
        --windows) OPT_WIN=${2:-}; shift ;;
        --plugins) PLUGIN_DIRS+=("${2:-}"); shift ;;
        --extensions) EXT_DIRS+=("${2:-}"); shift ;;
        --home) OPT_HOME=${2:-}; shift ;;
        --no-packages) PACKAGES=0 ;;
        --no-cuda) CUDA=0 ;;
        --no-opencl) OPENCL=0 ;;
        --no-dzn) DZN=0 ;;
        --build-from-source) PREBUILT=0 ;;
        --force) FORCE=1 ;;
        --dry-run) DRY=1 ;;
        -h|--help) sed -n '5,31p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "unknown option: $1 (see --help)" >&2; exit 2 ;;
    esac
    shift
done
[ "${AEGNUX_PREBUILT:-1}" = 0 ] && PREBUILT=0
[ -n "$OPT_HOME" ] && export AEGNUX_HOME="$OPT_HOME"

. "$HERE/scripts/common.sh"

# Pinned downloads. The hashes are those of the releases everything was tested with. The Wine runner is not pinned: it
# is the newest Wine TkG staging build (see "Wine runner version" below, and AEGNUX_WINE_TESTED in scripts/common.sh).
# Microsoft's Visual C++ 14.44 redistributable (the address holds the file's SHA-256): After Effects 26 and newer get the
# vcruntime140_1.dll of it (AEGNUX_VCRUNTIME140_1_SHA in scripts/common.sh), see the step "C++ exception handling".
VCR_URL="https://download.visualstudio.microsoft.com/download/pr/990c720a-46ce-4dc7-87b9-c2eb615d34b9/CC0FF0EB1DC3F5188AE6300FAEF32BF5BEEBA4BDD6E8E445A9184072096B713B/VC_redist.x64.exe"
VCR_SHA=cc0ff0eb1dc3f5188ae6300faef32bf5beeba4bdd6e8e445a9184072096b713b
DXVK_URL="https://github.com/doitsujin/dxvk/releases/download/v3.0.1/dxvk-3.0.1.tar.gz"
DXVK_SHA=bebb6284db590535b7b005c102ebf6850c98842cff0fded9aacb74babae14c49
VKD3D_URL="https://github.com/HansKristian-Work/vkd3d-proton/releases/download/v3.0.1/vkd3d-proton-3.0.1.tar.zst"
VKD3D_SHA=3cf2315522af5e43605ef6d3c41dad91387040bf97199934f3f7ab76caaa2f0c
NVLIBS_URL="https://github.com/SveSop/nvidia-libs/releases/download/v1.0.2/nvidia-libs-v1.0.2.tar.xz"
NVLIBS_SHA=01e8bb6368d088e22d8e8f1d02497214e8db436476021725ef0c0707b7cb1738
# winetricks is a single shell script. The distributions' packages differ (Debian keeps it in
# contrib, which is not enabled by default), so the pinned upstream script is used.
WT_URL="https://raw.githubusercontent.com/Winetricks/winetricks/20250102/src/winetricks"
WT_SHA=53194dead910f8a5eb1deacaa4773d4e48f5873633d18ab1ecd6fdb0cb92243b
MESA_URL="https://archive.mesa3d.org/mesa-25.2.8.tar.xz"
MESA_SHA=097842f3e49d996868b38688db87b006f7d4541e93ce86d2f341d8b3e7be7c93

if [ -t 1 ]; then B=$'\033[1m'; G=$'\033[32m'; Y=$'\033[33m'; R=$'\033[31m'; N=$'\033[0m'; else B=""; G=""; Y=""; R=""; N=""; fi
say()  { printf '%s\n' "$*"; }
head1(){ printf '\n%s== %s ==%s\n' "$B" "$*" "$N"; }
good() { printf '  %sok%s    %s\n' "$G" "$N" "$*"; }
note() { printf '  %s!%s     %s\n' "$Y" "$N" "$*"; }
die()  { printf '%serror:%s %s\n' "$R" "$N" "$*" >&2; exit 1; }
have() { command -v "$1" > /dev/null 2>&1; }

# ask_yn "question" default(y|n)
ask_yn() {
    local a
    if [ "$YES" = 1 ]; then [ "$2" = y ]; return; fi
    read -r -p "$1 [$( [ "$2" = y ] && echo Y/n || echo y/N )] " a || die "no terminal for questions (use --yes)"
    case "${a:-$2}" in [yYeE]*) return 0 ;; *) return 1 ;; esac
}

# browse DEFAULT: folder dialog when zenity can show one, else nothing
browse() {
    if have zenity && [ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
        zenity --file-selection --directory --title="NuxFX: choose a folder" --filename="${1:-$HOME}/" 2> /dev/null
    fi
}

# ask_dir "question" default: prints the chosen folder (empty = none). "b" opens a dialog.
ask_dir() {
    local a
    if [ "$YES" = 1 ]; then printf '%s\n' "$2"; return; fi
    read -r -p "$1 [${2:-none}] (b = browse) " a < /dev/tty || die "no terminal for questions (use --yes)"
    case "$a" in
        "") printf '%s\n' "$2" ;;
        b|B) browse "$2" ;;
        *) printf '%s\n' "${a/#\~/$HOME}" ;;
    esac
}

# Drives of a Windows installation that are mounted here (a dual-boot disk, a shared drive):
# /mnt/<x>, /media/<user>/<label> and /run/media/<user>/<label> that have a "Program Files" folder.
windows_drives() {
    local d
    for d in /mnt/* /media/*/* /run/media/*/*; do
        if [ -d "$d/Program Files" ]; then printf '%s\n' "$d"; fi
    done
}

# Normalises a path the user typed: accepts the "Support Files" folder or its parent.
fix_ae_path() {
    local p=$1
    if [ ! -f "$p/AfterFX.exe" ] && [ -f "$p/Support Files/AfterFX.exe" ]; then p="$p/Support Files"; fi
    printf '%s\n' "$p"
}

head1 "NuxFX installer"
[ -z "$OPT_ZIP" ] || [ -z "$OPT_AE" ] || die "choose either --ae-dir or --ae-zip"
if [ "$SHARED" = 1 ] || [ "${AEGNUX_SHARED:-0}" = 1 ]; then
    export AEGNUX_SHARED=1
    SHARED=1
    pr_config=${PRNUX_CONFIG:-${XDG_CONFIG_HOME:-$HOME/.config}/premierenux/premierenux.conf}
    pr_value() { sed -n "s/^$1=//p" "$pr_config" 2>/dev/null | head -1; }
    PR_ROOT=$(pr_value PRNUX_HOME)
    PR_ROOT=${PR_ROOT:-$HOME/.local/share/premierenux}
    WINEPREFIX=$(pr_value WINEPREFIX)
    WINEPREFIX=${WINEPREFIX:-$PR_ROOT/wineprefix}
    WINE_BIN_DIR=$(pr_value WINE_BIN_DIR)
    WINE_BIN_DIR=${WINE_BIN_DIR:-$PR_ROOT/runner/bin}
    PP=$(pr_value PP_DIR)
    [ -f "$PP/Adobe Premiere Pro.exe" ] && [ -f "$WINEPREFIX/system.reg" ] &&
        [ -x "$WINE_BIN_DIR/wine" ] && [ -d "$WINEPREFIX/drive_c" ] ||
        die "Install PremiereNux first (checked $pr_config)"
    WINEPREFIX=$(realpath -e -- "$WINEPREFIX") || die "invalid Premiere prefix"
    [ "$AEGNUX_HOME" != "$PR_ROOT" ] || die "Use a separate settings folder for NuxFX"
    export WINEPREFIX WINE_BIN_DIR
    PACKAGES=0
    DZN=0
    say "  Shared PremiereNux prefix: $WINEPREFIX"
elif [ -e "$WINEPREFIX/.nuxfx-shared" ] || compgen -G "$WINEPREFIX/drive_c/Program Files/Adobe/Adobe Premiere Pro */Adobe Premiere Pro.exe" >/dev/null; then
    die "PremiereNux detected in this prefix. Use --shared to keep its runner and runtime."
fi
if is_d3d12_host; then
    ENVNAME="Direct3D 12 route"
    [ "$DZN" = auto ] && DZN=1
else
    ENVNAME="host-driver route"
    [ "$DZN" = auto ] && DZN=0
fi
say "  Host:    $( . /etc/os-release 2>/dev/null; echo "${PRETTY_NAME:-Linux}" ) ($ENVNAME)"
say "  Install: $AEGNUX_HOME"
[ "$ENVNAME" = "host-driver route" ] && note "the host-driver route has not been run on bare hardware yet; the host's Vulkan driver is used and dzn is skipped"
if [ "$(id -u)" = 0 ]; then
    note "running as root: Wine would create a root-owned prefix; run this as a normal user"
    case " $(. /etc/os-release 2> /dev/null; echo "${ID:-} ${ID_LIKE:-}") " in
        *" debian "*|*" ubuntu "*) say "  create one with:  adduser nux && usermod -aG sudo nux   (needs the sudo package)" ;;
        *) say "  create one with:  useradd -m -G wheel nux && passwd nux   (needs the sudo package and a wheel rule in sudoers)" ;;
    esac
    say "  then start a shell as that user (su - nux) and run the installer again."
    die "do not run the installer as root"
fi

# ---------- questions ----------

head1 "1. After Effects"
AE_SRC=""
if [ -n "$OPT_ZIP" ] && [ ! -f "$AE_DIR/AfterFX.exe" ]; then
    [ ! -e "$AE_DIR" ] && [ ! -L "$AE_DIR" ] || die "choose a new AE_DIR for ZIP extraction"
    AE_V=$(python3 -IB "$HERE/scripts/ae_payload.py" "$OPT_ZIP" --version) || die "invalid AE ZIP"
    AE_SRC=$OPT_ZIP
elif [ -n "$OPT_ZIP" ] && [ "$FORCE" = 1 ]; then
    die "ZIP extraction never overwrites an existing AE_DIR"
elif [ -n "$OPT_AE" ]; then
    AE_SRC=$(fix_ae_path "$OPT_AE")
elif [ -f "$AE_DIR/AfterFX.exe" ] && [ "$FORCE" = 0 ]; then
    AE_SRC=$AE_DIR
    good "already installed in $AE_DIR (kept; use --force to copy again)"
else
    CANDS=()
    mapfile -t DRIVES < <(windows_drives)
    for drive in "${DRIVES[@]}"; do
        for d in "$drive/Program Files/Adobe"/Adobe\ After\ Effects*/Support\ Files; do
            [ -f "$d/AfterFX.exe" ] && CANDS+=("$d")
        done
    done
    if [ ${#CANDS[@]} -gt 0 ]; then
        say "  Found on this PC:"
        i=1
        for d in "${CANDS[@]}"; do
            v=$(aegnux_product_version "$d")
            say "    $i) $d  (version ${v:-unknown})"
            i=$((i + 1))
        done
        say "    p) type or browse for another folder"
        if [ "$YES" = 1 ]; then sel=1; else read -r -p "  Choose [1] " sel < /dev/tty || die "no terminal (use --yes or --ae-dir)"; fi
        sel=${sel:-1}
        case "$sel" in
            [0-9]*) AE_SRC=${CANDS[$((sel - 1))]:-} ;;
        esac
    fi
    while [ -z "$AE_SRC" ] || [ ! -f "$AE_SRC/AfterFX.exe" ]; do
        [ "$YES" = 1 ] && die "no After Effects found; pass --ae-dir DIR"
        say "  Choose the After Effects \"Support Files\" folder (it contains AfterFX.exe)."
        say "  On Windows: C:\\Program Files\\Adobe\\Adobe After Effects 2027\\Support Files"
        AE_SRC=$(fix_ae_path "$(ask_dir "  Folder" "")")
    done
fi
if [ -z "$OPT_ZIP" ] || [ "$AE_SRC" != "$OPT_ZIP" ]; then
    [ -f "$AE_SRC/AfterFX.exe" ] || die "AfterFX.exe not found in: $AE_SRC"
    AE_V=$(aegnux_product_version "$AE_SRC")
fi
good "After Effects folder: $AE_SRC (version ${AE_V:-unknown})"
case "$AE_V" in 24.6*|26.5*|27.0*) ;; *) note "only 24.6.x, 26.5.x and 27.0.x were tested; other versions may not start" ;; esac

# After Effects 26 and newer start some programs and a browser (CEF) from "Adobe Desktop Common" (a folder of the Windows
# installation, not of After Effects). It sits under the Windows root of the After Effects folder.
AE_MAJOR=${AE_V%%.*}
case "$AE_MAJOR" in ''|*[!0-9]*) AE_MAJOR=0 ;; esac
ADC_REL="Program Files/Common Files/Adobe/Adobe Desktop Common"
ADC_DST="$WINEPREFIX/drive_c/$ADC_REL"
ADC_SRC=""
# The machine learning models of After Effects 26 (Roto Brush: Object Matte) are in a folder of the same installation,
# "Common Files/Adobe/After Effects/<major.minor>/<module id>/<module>" (the Object Mask module, 680 MB).
ML_REL="Program Files/Common Files/Adobe/After Effects"
ML_VER=$(printf '%s' "$AE_V" | cut -d. -f1,2)
ML_DST="$WINEPREFIX/drive_c/$ML_REL/$ML_VER"
ML_SRC=""
if [ "$AE_MAJOR" -ge 26 ]; then
    WIN_ROOT=$OPT_WIN
    case "$AE_SRC" in */"Program Files/Adobe/"*) [ -n "$WIN_ROOT" ] || WIN_ROOT=${AE_SRC%/Program Files/Adobe/*} ;; esac
    if [ -n "$WIN_ROOT" ] && [ -d "$WIN_ROOT/$ADC_REL/NGL" ]; then ADC_SRC="$WIN_ROOT/$ADC_REL"; fi
    if [ -n "$WIN_ROOT" ] && compgen -G "$WIN_ROOT/$ML_REL/$ML_VER/*/*/module" > /dev/null; then ML_SRC="$WIN_ROOT/$ML_REL/$ML_VER"; fi
fi

head1 "2. Plugins and extensions (optional)"
say "  Where they go inside the Wine prefix:"
PLUG_DEST="$WINEPREFIX/drive_c/Program Files/Adobe/Common/Plug-ins/7.0/MediaCore"
CEP_DEST="$WINEPREFIX/drive_c/Program Files (x86)/Common Files/Adobe/CEP/extensions"
CEP_USER_DEST=$(dirname "$(aegnux_ae_roaming)")/CEP/extensions
say "    plugins (.aex)   $PLUG_DEST"
say "    extensions (CEP) $CEP_DEST"
say "    your extensions  $CEP_USER_DEST"
mapfile -t DRIVES < <(windows_drives)
if [ ${#PLUGIN_DIRS[@]} -eq 0 ]; then
    for drive in "${DRIVES[@]}"; do
        d="$drive/Program Files/Adobe/Common/Plug-ins/7.0/MediaCore"
        if [ -d "$d" ] && ask_yn "  Import the third-party plugins of your Windows install ($d)? Some need Windows libraries that are not copied" n; then PLUGIN_DIRS+=("$d"); fi
    done
fi
if [ ${#EXT_DIRS[@]} -eq 0 ]; then
    for drive in "${DRIVES[@]}"; do
        d="$drive/Program Files (x86)/Common Files/Adobe/CEP/extensions"
        if [ -d "$d" ] && ask_yn "  Import the CEP extensions of your Windows install ($d)?" n; then EXT_DIRS+=("$d"); fi
    done
fi
if [ "$YES" = 0 ]; then
    while :; do
        d=$(ask_dir "  Another plugin folder (.aex), empty to continue" "")
        [ -n "$d" ] || break
        if [ -d "$d" ]; then PLUGIN_DIRS+=("$d"); else note "not a folder: $d"; fi
    done
    while :; do
        d=$(ask_dir "  Another extension folder (CEP), empty to continue" "")
        [ -n "$d" ] || break
        if [ -d "$d" ]; then EXT_DIRS+=("$d"); else note "not a folder: $d"; fi
    done
fi
for d in "${PLUGIN_DIRS[@]}"; do [ -d "$d" ] || die "plugin folder not found: $d"; done
for d in "${EXT_DIRS[@]}"; do [ -d "$d" ] || die "extension folder not found: $d"; done

# ---------- GPU facts ----------

HAVE_CUDA=0
for l in "$AEGNUX_D3D12_LIBDIR/libcuda.so.1" $(ldconfig -p 2> /dev/null | sed -n 's/.*libcuda\.so\.1 .*=> //p'); do
    [ -e "$l" ] && HAVE_CUDA=1 && break
done
[ "$CUDA" = 1 ] && [ "$HAVE_CUDA" = 0 ] && CUDA=0
# An AMD GPU has no CUDA, but After Effects 2024's GPUFoundation has an OpenCL backend next to CUDA
# and DirectX: with the ROCm OpenCL ICD installed Wine's opencl.dll thunk shows AE the AMD device
# and GPUSniffer accepts it (RX 6700 XT measured; Mesa's Rusticl device is rejected by AE's vendor
# check). The Advanced 3D gate needs an interop-capable CUDA or OpenCL device, not CUDA itself; the
# OpenCL shim built below supplies the missing D3D11 interop queries (section 18). An Intel GPU has
# neither route and renders in software.
HOST_GPU=$(aegnux_host_gpu_vendor)
AMD_OPENCL=0
[ "$HOST_GPU" = AMD ] && [ "$OPENCL" = 1 ] && [ "${AEGNUX_OPENCL:-1}" != 0 ] && AMD_OPENCL=1
HAVE_ROCM_OPENCL=0
aegnux_rocm_opencl_icd > /dev/null 2>&1 && HAVE_ROCM_OPENCL=1
if [ "$HAVE_CUDA" = 0 ]; then
    if [ "$AMD_OPENCL" = 1 ] && [ "$HAVE_ROCM_OPENCL" = 1 ]; then
        note "no libcuda found (CUDA needs an NVIDIA GPU): the CUDA bridge is skipped; this AMD GPU's ROCm OpenCL ICD is present, so After Effects can use Mercury GPU Acceleration (OpenCL). Advanced 3D opens through the OpenCL shim built below"
    elif [ "$AMD_OPENCL" = 1 ]; then
        note "no libcuda found (CUDA needs an NVIDIA GPU): the CUDA bridge is skipped. This is an AMD GPU: the ROCm OpenCL ICD will be installed (see the plan), which lets After Effects use Mercury GPU Acceleration (OpenCL) instead of rendering in software. Advanced 3D opens through the OpenCL shim built below"
    else
        note "no libcuda found (CUDA needs an NVIDIA GPU and its driver; AMD and Intel GPUs have none): the CUDA bridge is skipped, After Effects renders in software and Advanced 3D is unavailable"
    fi
fi

# A Wine program with a large working set needs many memory mappings, and some distributions
# still ship the kernel default of 65530 (a likely cause of crashes when memory use is high).
MAPS=$(cat /proc/sys/vm/max_map_count 2> /dev/null || echo 0)
RAISE_MAPS=0
if [ "$PACKAGES" = 1 ] && [ "$MAPS" -lt 1048576 ] 2> /dev/null; then RAISE_MAPS=1; fi

# ---------- Wine runner version ----------

# resolve_wine: sets WINE_VER, WINE_SHA (the SHA-256 GitHub publishes for the package), WINE_URL and WINE_HOW. The newest
# Wine TkG staging build of Kron4ek/Wine-Builds, or the version AEGNUX_WINE_VERSION pins; the tested version
# (AEGNUX_WINE_TESTED) when GitHub cannot be asked. WINE_LOOKED_UP=0 then, and the runner step asks again (curl and
# python3 may only be there after the system packages).
resolve_wine() {
    if [ "$SHARED" = 1 ]; then
        WINE_VER=$("$WINE_BIN_DIR/wine" --version)
        WINE_HOW="managed by PremiereNux"
        return
    fi
    local rel=""
    if [ -n "${AEGNUX_WINE_VERSION:-}" ]; then
        rel=$(aegnux_wine_release "$AEGNUX_WINE_VERSION") && WINE_HOW="pinned by AEGNUX_WINE_VERSION"
    else
        rel=$(aegnux_wine_release) && WINE_HOW="the newest Wine TkG staging build"
    fi
    if [ -n "$rel" ]; then
        read -r WINE_VER WINE_SHA WINE_URL <<< "$rel"
        WINE_LOOKED_UP=1
    elif [ -n "${AEGNUX_WINE_VERSION:-}" ] && [ "$AEGNUX_WINE_VERSION" != "$AEGNUX_WINE_TESTED" ]; then
        die "Wine $AEGNUX_WINE_VERSION (AEGNUX_WINE_VERSION): GitHub could not be asked, or github.com/Kron4ek/Wine-Builds has no wine-$AEGNUX_WINE_VERSION-staging-tkg-amd64-wow64.tar.xz with a published SHA-256"
    else
        WINE_VER=$AEGNUX_WINE_TESTED
        WINE_SHA=$AEGNUX_WINE_TESTED_SHA
        WINE_URL="https://github.com/Kron4ek/Wine-Builds/releases/download/$WINE_VER/wine-$WINE_VER-staging-tkg-amd64-wow64.tar.xz"
        WINE_HOW="the tested version: GitHub could not be asked for the newest build"
        WINE_LOOKED_UP=0
    fi
}
resolve_wine

# ---------- plan ----------

head1 "Plan"
say "  Install folder    $AEGNUX_HOME"
say "  After Effects     $AE_SRC"
if [ "$AE_MAJOR" -ge 26 ]; then
    if [ -d "$ADC_DST/NGL" ]; then say "  Desktop Common    installed"; else say "  Desktop Common    ${ADC_SRC:-not found (pass --windows DIR)}"; fi
    if [ -n "$OPT_ZIP" ]; then say "  Roto Brush models check ZIP if missing"; else say "  Roto Brush models ${ML_SRC:-check prefix}"; fi
fi
say "  System packages   $([ "$PACKAGES" = 1 ] && echo yes || echo skipped)"
say "  Memory mappings   $([ "$RAISE_MAPS" = 1 ] && echo "vm.max_map_count $MAPS, raised to 1048576 (sudo, /etc/sysctl.d/99-nuxfx.conf)" || echo "vm.max_map_count $MAPS, left alone")"
if [ "$SHARED" = 1 ]; then
    say "  Wine runner       $WINE_VER ($WINE_HOW)"
    say "  MediaCore         $PLUG_DEST (shared)"
    if [ "$AE_MAJOR" = 27 ] && [ -n "$OPT_ZIP" ] && [ "${AEGNUX_FETCH_UCRT:-1}" = 1 ]; then
        say "  Microsoft UCRT    download and verify on first launch if missing"
    fi
else
    say "  Wine runner       $WINE_VER ($WINE_HOW, checked by SHA-256)"
    if [ "$AE_MAJOR" -ge 27 ] && [ "${AEGNUX_FETCH_UCRT:-1}" != 0 ]; then
        say "  Microsoft UCRT    from the Windows installation, or downloaded and verified"
    fi
fi
if [ "$DZN" = 1 ] && [ "$PREBUILT" = 1 ]; then
    MESA_PLAN="prebuilt package of this project (SHA-256 checked); built from source when none fits"
elif [ "$DZN" = 1 ]; then
    MESA_PLAN="build from source, takes a while"
else
    MESA_PLAN=skipped
fi
say "  dzn (Mesa)        $MESA_PLAN"
say "  OpenGL (Mesa)     $([ "$DZN" = 1 ] && echo "$MESA_PLAN (EGL and the d3d12 driver, Mesa 25.2.8)" || echo skipped)"
say "  DXVK / vkd3d      3.0.1 / 3.0.1"
if [ "$CUDA" = 1 ]; then CUDA_PLAN="nvidia-libs 1.0.2"
elif [ "$HAVE_CUDA" = 0 ] && [ "$AMD_OPENCL" = 1 ]; then CUDA_PLAN="skipped: no NVIDIA driver (the AMD ROCm OpenCL ICD is used instead)"
elif [ "$HAVE_CUDA" = 0 ]; then CUDA_PLAN="skipped: no NVIDIA driver (After Effects renders in software)"
else CUDA_PLAN="skipped (--no-cuda)"; fi
say "  CUDA bridge       $CUDA_PLAN"
if [ "$AMD_OPENCL" = 1 ]; then
    if [ "$HAVE_ROCM_OPENCL" = 1 ]; then OPENCL_PLAN="ROCm OpenCL ICD present ($(aegnux_rocm_opencl_icd))"
    else OPENCL_PLAN="ROCm OpenCL ICD installed as a system package ($(aegnux_pkg_hint amd-opencl | sed 's/^sudo //'))"; fi
    say "  OpenCL (AMD)      $OPENCL_PLAN"
elif [ "$HOST_GPU" = AMD ]; then
    say "  OpenCL (AMD)      skipped (--no-opencl or AEGNUX_OPENCL=0; After Effects renders in software)"
fi
say "  Plugins           ${#PLUGIN_DIRS[@]} folder(s)"
say "  Extensions        ${#EXT_DIRS[@]} folder(s)"
[ "$DRY" = 1 ] && { say; say "dry run: nothing changed"; exit 0; }
ask_yn "Start the installation?" y || { say "cancelled"; exit 1; }

# ---------- install ----------

mkdir -p "$AEGNUX_HOME/downloads" "$AEGNUX_LOG_DIR"
LOG="$AEGNUX_LOG_DIR/install_$(date +%Y%m%d_%H%M%S).log"
say "  log: $LOG"
STEP=0; TOTAL=16
[ "$SHARED" = 0 ] || TOTAL=10
step() { STEP=$((STEP + 1)); head1 "[$STEP/$TOTAL] $*"; }
# run DESCRIPTION CMD...: output goes to the log; on failure the tail is shown
run() {
    local desc=$1; shift
    printf '  %s ... ' "$desc"
    echo "### $desc: $*" >> "$LOG"
    # stdin is closed so that no tool can wait for an answer, and the log is capped (a tool
    # that loops on a prompt once wrote gigabytes); a capped tool dies of SIGPIPE.
    "$@" < /dev/null 2>&1 | head -c 200000000 >> "$LOG"
    if [ "${PIPESTATUS[0]}" = 0 ]; then printf '%sdone%s\n' "$G" "$N"; else
        printf '%sFAILED%s\n' "$R" "$N"; tail -n 25 "$LOG" >&2
        die "step failed: $desc (full log: $LOG)"
    fi
}

# soft DESCRIPTION CMD...: like run, but a failure only prints a note
soft() {
    local desc=$1; shift
    printf '  %s ... ' "$desc"
    echo "### $desc: $*" >> "$LOG"
    if "$@" < /dev/null >> "$LOG" 2>&1; then printf '%sdone%s\n' "$G" "$N"; else printf '%sfailed%s (the installation goes on)\n' "$Y" "$N"; fi
}

# fetch URL FILE SHA256: resumes, verifies
fetch() {
    local url=$1 file=$2 sha=$3
    if [ -f "$file" ] && [ "$(sha256sum "$file" | cut -c1-64)" = "$sha" ]; then good "$(basename "$file") already downloaded"; return 0; fi
    printf '  downloading %s\n' "$(basename "$file")"
    curl -fL --retry 3 -C - -# -o "$file" "$url" || true
    [ -f "$file" ] || die "download failed: $url"
    [ "$(sha256sum "$file" | cut -c1-64)" = "$sha" ] || { rm -f "$file"; die "SHA-256 mismatch for $(basename "$file"); removed it"; }
    good "$(basename "$file") verified"
}

DL="$AEGNUX_HOME/downloads"
# The wineserver writes the registry files when it exits (a few seconds after its last
# client). The vkd3d-proton installer looks for system.reg, so wait for that.
settle() { run "waiting for the wineserver" "$WINE_BIN_DIR/wineserver" -w; }

# The package managers ask "Proceed?" and the installer closes stdin, so the commands get
# their non-interactive flags here (the question was asked above).
noninteractive() {
    sed -e 's/^sudo apt install/sudo env DEBIAN_FRONTEND=noninteractive apt-get install -y/' \
        -e 's/^sudo dnf install/sudo dnf install -y/' \
        -e 's/^sudo pacman -S --needed/sudo pacman -S --needed --noconfirm/' \
        -e 's/^sudo zypper install/sudo zypper --non-interactive install/'
}

# Meson: the distributions' meson can be too old (Ubuntu 24.04 and Debian ship one below 1.4, and Mesa 25.2.8 needs 1.4).
# pipx first; some distributions ship a pipx with a missing dependency, so a private virtual environment is the fallback.
ensure_meson() {
    [ -n "$(aegnux_build_missing | grep '^meson')" ] || return 0
    export PATH="$HOME/.local/bin:$PATH"
    if have pipx && pipx install meson < /dev/null >> "$LOG" 2>&1; then
        good "meson $(meson --version) installed with pipx"
    else
        MV="$AEGNUX_HOME/meson-venv"
        run "installing meson in $MV" bash -c "python3 -m venv '$MV' && '$MV/bin/pip' install meson"
        export PATH="$MV/bin:$PATH"
    fi
    case "$(meson --version 2> /dev/null)" in
        "") die "meson could not be installed; install meson 1.4 or newer and run again" ;;
    esac
}

# The build tools of a source build of Mesa are installed with the system packages when a source build was asked for.
# When a prebuilt package cannot be used, this installs them just before the build.
NEED_BUILD=0
[ "$DZN" = 1 ] && [ "$PREBUILT" = 0 ] && NEED_BUILD=1
BUILD_TOOLS_READY=$NEED_BUILD
install_build_tools() {
    [ "$BUILD_TOOLS_READY" = 1 ] && return 0
    BUILD_TOOLS_READY=1
    [ -n "$(aegnux_build_missing)" ] || return 0
    local pk=(gcc gcc-c++ ninja python3-mako)
    if have apt-get; then pk+=(pipx python3-venv); else pk+=(meson); fi
    say "  the build from source needs: $(aegnux_pkg_hint "${pk[@]}")"
    say "                               $(aegnux_mesa_dev_hint)"
    if [ "$PACKAGES" = 1 ] && ask_yn "  Run these with sudo?" y; then
        have apt-get && soft "updating the package lists" sudo apt-get update
        run "installing build packages" env DEBIAN_FRONTEND=noninteractive bash -c "$(aegnux_pkg_hint "${pk[@]}" | noninteractive)"
        run "installing Mesa build libraries" env DEBIAN_FRONTEND=noninteractive bash -c "$(aegnux_mesa_dev_hint | noninteractive)"
    else
        note "skipped; the build may fail"
    fi
    ensure_meson
}

# try_prebuilt dzn|gl: installs the prebuilt Mesa package of this project (scripts/fetch_prebuilt.sh). A package that
# does not exist, cannot be downloaded or does not load on this system is only a note; the caller builds from source then.
try_prebuilt() {
    printf '  prebuilt %s package ... ' "$1"
    echo "### prebuilt $1: scripts/fetch_prebuilt.sh $1" >> "$LOG"
    if "$HERE/scripts/fetch_prebuilt.sh" "$1" < /dev/null >> "$LOG" 2>&1; then
        printf '%sdone%s\n' "$G" "$N"
    else
        printf '%snot used%s (%s)\n' "$Y" "$N" "$(tail -n 1 "$LOG" | cut -c1-160)"
        return 1
    fi
}

step "System packages"
if [ "$PACKAGES" = 1 ]; then
    # which: vkd3d-proton's setup script finds Wine with it (openSUSE's image has none)
    BASE=(git curl tar xz zstd cabextract pkg-config awk procps which)
    if [ "$NEED_BUILD" = 1 ]; then
        BASE+=(gcc gcc-c++ ninja python3-mako)
        # Debian and Ubuntu releases ship a meson that can be too old (24.04: 1.3); the other
        # distributions' meson is current. The old case is handled after the packages.
        if have apt-get; then BASE+=(pipx python3-venv); else BASE+=(meson); fi
    fi
    # The Vulkan loader is needed by Wine on every host; on the Direct3D 12 route the OpenGL
    # driver (Mesa's d3d12 Gallium driver) comes from the distribution's Mesa package.
    BASE+=(vulkan-loader)
    # AMD GPU: the ROCm OpenCL ICD is what lets After Effects accelerate effects on an AMD card
    # (Wine's opencl.dll thunks to it); clinfo is how doctor.sh and the user check the device.
    if [ "$AMD_OPENCL" = 1 ]; then
        BASE+=(clinfo mingw-gcc)
        [ "$HAVE_ROCM_OPENCL" = 0 ] && BASE+=(amd-opencl)
    fi
    is_d3d12_host && [ "$DZN" != 1 ] && BASE+=(mesa-dri)
    # python3 plays the silent stream that keeps the sound server of the Direct3D 12 route awake while
    # After Effects runs (scripts/sound_keepalive.sh; pacat does it as well), otherwise RAM preview breaks.
    BASE+=(python3)
    # Libraries the Wine runner opens at run time. It does not complain when one is missing:
    # without libXcomposite After Effects' Composition panel stays black.
    WINE_LIBS=$(aegnux_wine_libs_missing | tr '\n' ' ')
    # shellcheck disable=SC2206
    BASE+=($WINE_LIBS)
    # The prebuilt Mesa packages link some X11, Wayland and compression libraries (a source build gets them with
    # the development packages).
    MESA_LIBS=""
    if [ "$DZN" = 1 ] && [ "$PREBUILT" = 1 ]; then MESA_LIBS=$(aegnux_mesa_libs_missing | tr '\n' ' '); fi
    # shellcheck disable=SC2206
    BASE+=($MESA_LIBS)
    CMD=$(aegnux_pkg_hint "${BASE[@]}")
    MISSING_ANY=0
    for t in git curl tar xz zstd cabextract awk pgrep which; do have "$t" || MISSING_ANY=1; done
    [ -n "$WINE_LIBS" ] && MISSING_ANY=1
    [ -n "$MESA_LIBS" ] && MISSING_ANY=1
    ldconfig -p 2> /dev/null | grep -q 'libvulkan\.so\.1' || MISSING_ANY=1
    if [ "$AMD_OPENCL" = 1 ] && [ "$HAVE_ROCM_OPENCL" = 0 ]; then MISSING_ANY=1; fi
    if [ "$AMD_OPENCL" = 1 ] && ! have x86_64-w64-mingw32-gcc; then MISSING_ANY=1; fi
    # The distribution's Mesa d3d12 driver is only used without the private OpenGL stack of this installer (--no-dzn).
    # (ls with three paths fails when any one of them is missing, so each path is tested on its own.)
    if is_d3d12_host && [ "$DZN" != 1 ]; then
        HAVE_DRI=0
        for f in /usr/lib/x86_64-linux-gnu/dri/d3d12_dri.so /usr/lib64/dri/d3d12_dri.so /usr/lib/dri/d3d12_dri.so; do
            [ -e "$f" ] && HAVE_DRI=1
        done
        [ "$HAVE_DRI" = 1 ] || MISSING_ANY=1
    fi
    have python3 || MISSING_ANY=1
    if [ "$NEED_BUILD" = 1 ] && [ -n "$(aegnux_build_missing)" ]; then MISSING_ANY=1; fi
    if [ "$MISSING_ANY" = 1 ]; then
        say "  needs: $CMD"
        [ "$NEED_BUILD" = 1 ] && say "         $(aegnux_mesa_dev_hint)"
        if ask_yn "  Run these with sudo?" y; then
            # A fresh system has no package lists, or lists that are incomplete (a fresh Ubuntu image found no
            # candidate for cabextract, ninja-build and pipx), so apt refreshes them first.
            have apt-get && soft "updating the package lists" sudo apt-get update
            run "installing base packages" env DEBIAN_FRONTEND=noninteractive bash -c "$(printf '%s\n' "$CMD" | noninteractive)"
            [ "$NEED_BUILD" = 1 ] && run "installing Mesa build libraries" env DEBIAN_FRONTEND=noninteractive bash -c "$(aegnux_mesa_dev_hint | noninteractive)"
        else
            note "skipped; the steps below may fail"
        fi
    else
        good "everything needed is installed"
    fi
    STILL=$(aegnux_wine_libs_missing | tr '\n' ' ')
    [ -z "$STILL" ] || note "still missing: $STILL (scripts/doctor.sh explains what each one does)"
else
    note "skipped (--no-packages)"
fi
if [ "$RAISE_MAPS" = 1 ]; then
    if sudo sh -c "mkdir -p /etc/sysctl.d && echo 'vm.max_map_count=1048576' > /etc/sysctl.d/99-nuxfx.conf && sysctl -w vm.max_map_count=1048576" >> "$LOG" 2>&1; then
        good "vm.max_map_count raised from $MAPS to 1048576 (/etc/sysctl.d/99-nuxfx.conf)"
    else
        note "could not raise vm.max_map_count (now $MAPS); later: echo 'vm.max_map_count=1048576' | sudo tee /etc/sysctl.d/99-nuxfx.conf && sudo sysctl --system"
    fi
fi
if [ "$NEED_BUILD" = 1 ]; then ensure_meson; fi

if [ "$SHARED" = 1 ]; then
    exec {plugin_lock}>>"$WINEPREFIX.plugins.lock" && flock -xn "$plugin_lock" ||
        die "Close both editors and plug-in installers first"
    [ -z "$(aegnux_prefix_pids 'Adobe Premiere Pro[.]exe|AfterFX[.]exe')" ] || die "Close both editors first"
    step "Shared Wine runtime (PremiereNux)"
    good "Reusing $WINE_BIN_DIR and $WINEPREFIX"
else
step "Wine runner"
[ "$WINE_LOOKED_UP" = 1 ] || resolve_wine
RUNNER_V=""
RUNNER_UPDATED=0
[ -x "$WINE_BIN_DIR/wine" ] && RUNNER_V=$("$WINE_BIN_DIR/wine" --version 2> /dev/null)
# "wine --version" writes a release candidate without the hyphen (wine-12.0rc2 for the release 12.0-rc2)
case "$RUNNER_V" in "wine-$WINE_VER."*|"wine-$WINE_VER "*|"wine-${WINE_VER/-rc/rc}."*|"wine-${WINE_VER/-rc/rc} "*) RUNNER_OK=1 ;; *) RUNNER_OK=0 ;; esac
if [ -n "$RUNNER_V" ] && [ "$RUNNER_OK" = 0 ] && [ "$WINE_BIN_DIR" != "$AEGNUX_HOME/runner/bin" ]; then
    note "the runner in $WINE_BIN_DIR (WINE_BIN_DIR) is $RUNNER_V and is kept; $WINE_HOW is $WINE_VER"
elif [ "$RUNNER_OK" = 1 ] && [ "$FORCE" = 0 ]; then
    good "found: $RUNNER_V ($WINE_HOW)"
else
    # the new package is downloaded before the old runner goes, so a failed download leaves a working runner
    fetch "$WINE_URL" "$DL/wine-$WINE_VER.tar.xz" "$WINE_SHA"
    if [ -n "$RUNNER_V" ]; then
        note "replacing the runner ($RUNNER_V) by $WINE_VER"
        rm -rf "$AEGNUX_HOME/runner"
        RUNNER_UPDATED=1
    fi
    mkdir -p "$AEGNUX_HOME/runner"
    run "unpacking the runner" tar -xJf "$DL/wine-$WINE_VER.tar.xz" -C "$AEGNUX_HOME/runner" --strip-components=1
    [ -x "$WINE_BIN_DIR/wine" ] || die "the runner has no bin/wine in $WINE_BIN_DIR"
    # the packages of earlier runners are not used again
    for f in "$DL"/wine-*.tar.xz; do [ "$f" = "$DL/wine-$WINE_VER.tar.xz" ] || rm -f "$f"; done
fi
# Two fixes in Wine's Direct2D (scripts/patch_wine_d2d1.sh, patches-wine/): EndDraw() on a command list target, which
# After Effects 26 and newer show as "Direct2D Drawbot error" boxes, and a null read when a path geometry whose Close()
# failed is streamed, which stops After Effects 27 before its first window. They are found by the code they change, so
# they also go into newer runner builds; a line says so when one is not found.
D2D_OUT=$("$HERE/scripts/patch_wine_d2d1.sh" 2>&1)
while IFS= read -r l; do
    case "$l" in *"not found"*|*"not fixed"*|"") note "$l" ;; *) good "$l" ;; esac
done <<< "$D2D_OUT"
# vkd3d-proton's installer and winetricks ask which Wine to use when "wine" and "wine64"
# resolve to different folders (a distribution's own wine64 is enough to trigger it).
[ -e "$WINE_BIN_DIR/wine64" ] || ln -s wine "$WINE_BIN_DIR/wine64"

# True when the installed Mesa component (dzn or gl) is of this checkout's patch series. A prebuilt package says
# so in its record; a build from source is judged by the patches its Mesa tree has (or counts as current when
# that cannot be told because the tree is elsewhere).
mesa_uptodate() { # dzn|gl
    local prefix rec applied p
    if [ "$1" = dzn ]; then prefix=$DZN_PREFIX; else prefix=$AEGNUX_GL_PREFIX; fi
    rec="$prefix/.nuxfx-prebuilt"
    if [ -f "$rec" ]; then [ "$(sed -n 's/^series=//p' "$rec")" = "$(aegnux_series_hash)" ]; return; fi
    [ "$1" = dzn ] || return 0
    applied="${MESA_SRC:-$AEGNUX_HOME/src/mesa-25.2.8}/.aegnux-patches-applied"
    [ -f "$applied" ] || return 0
    for p in "$HERE"/patches/*.patch; do grep -qF "$(basename "$p")" "$applied" || return 1; done
}

# Source builds use one Mesa tree under the install folder.
mesa_tree() {
    fetch "$MESA_URL" "$DL/mesa-25.2.8.tar.xz" "$MESA_SHA"
    export MESA_SRC="$AEGNUX_HOME/src/mesa-25.2.8" MESA_BUILD="$AEGNUX_HOME/src/mesa-25.2.8/build" MESA_TARBALL="$DL/mesa-25.2.8.tar.xz"
}

step "Vulkan driver (dzn)"
if [ "$DZN" = 1 ]; then
    if [ -f "$(aegnux_dzn_icd)" ] && [ "$FORCE" = 0 ] && mesa_uptodate dzn; then
        good "found: $(aegnux_dzn_icd)"
    else
        [ -f "$(aegnux_dzn_icd)" ] && note "the installed dzn is of another patch series; replacing it"
        if [ "$PREBUILT" = 1 ] && try_prebuilt dzn; then
            good "installed: $(aegnux_dzn_icd)"
        else
            install_build_tools
            mesa_tree
            say "  building Mesa (several minutes; progress is in the log)"
            run "building dzn" "$HERE/scripts/build_dzn.sh"
        fi
    fi
else
    good "not needed here"
fi

step "OpenGL driver (Mesa EGL and d3d12)"
if [ "$DZN" = 1 ]; then
    # Wine's OpenGL (After Effects' Composition panel) runs on Mesa 25.2.8 from its own prefix,
    # so it does not depend on the Mesa of the distribution (26.x left the panel empty).
    if [ -f "$AEGNUX_GL_PREFIX/lib/libEGL.so.1" ] && [ "$FORCE" = 0 ] && mesa_uptodate gl; then
        good "found: $AEGNUX_GL_PREFIX"
    else
        if [ "$PREBUILT" = 1 ] && try_prebuilt gl; then
            good "installed: $AEGNUX_GL_PREFIX"
        else
            install_build_tools
            mesa_tree
            # the OpenGL stack is built from the patched tree (one patch changes src/util), as build_dzn.sh leaves it
            AEGNUX_APPLY_PATCHES_ONLY=1 run "applying the patches to the Mesa tree" "$HERE/scripts/build_dzn.sh"
            say "  building Mesa's OpenGL driver (a few minutes; progress is in the log)"
            run "building the OpenGL driver" "$HERE/scripts/build_gl.sh"
        fi
    fi
else
    good "not needed here"
fi

fi

# keep the locations for the other scripts
mkdir -p "$(dirname "$AEGNUX_CONFIG")"
touch "$AEGNUX_CONFIG"
sed -i '/^AEGNUX_DISABLE_CUDA=/d' "$AEGNUX_CONFIG"
[ "$CUDA" = 1 ] || echo "AEGNUX_DISABLE_CUDA=1" >> "$AEGNUX_CONFIG"
# AMD + ROCm OpenCL, checked again here because the system packages step above may have
# installed the ICD just now. scripts/common.sh (aegnux_env) pins Wine's opencl.dll thunk
# and the ICD from this line; without it AE renders in software as before.
sed -i '/^AEGNUX_OPENCL=/d' "$AEGNUX_CONFIG"
if [ "$AMD_OPENCL" = 1 ] && aegnux_rocm_opencl_icd > /dev/null; then
    echo "AEGNUX_OPENCL=1" >> "$AEGNUX_CONFIG"
    export AEGNUX_OPENCL=1
fi
if [ "$AE_MAJOR" = 27 ] && [ -n "$OPT_ZIP" ] && ! grep -q '^AEGNUX_FORCE_ENGLISH=' "$AEGNUX_CONFIG"; then
    printf 'AEGNUX_FORCE_ENGLISH=%s\n' "${AEGNUX_FORCE_ENGLISH:-1}" >> "$AEGNUX_CONFIG"
    export AEGNUX_FORCE_ENGLISH="${AEGNUX_FORCE_ENGLISH:-1}"
fi
if [ "$AE_MAJOR" = 27 ] && { [ "$SHARED" = 0 ] || [ -n "$OPT_ZIP" ]; } && ! grep -q '^AEGNUX_FETCH_UCRT=' "$AEGNUX_CONFIG"; then
    printf 'AEGNUX_FETCH_UCRT=%s\n' "${AEGNUX_FETCH_UCRT:-1}" >> "$AEGNUX_CONFIG"
fi
for kv in "AEGNUX_PR_HOME=${PR_ROOT:-}" "AEGNUX_SHARED=$SHARED" "AEGNUX_HOME=$AEGNUX_HOME" "AE_DIR=$AE_DIR" "WINE_BIN_DIR=$WINE_BIN_DIR" "WINEPREFIX=$WINEPREFIX"; do
    sed -i "/^${kv%%=*}=/d" "$AEGNUX_CONFIG"
    printf '%s\n' "$kv" >> "$AEGNUX_CONFIG"
done

aegnux_env
SYS32="$WINEPREFIX/drive_c/windows/system32"
SYS64="$WINEPREFIX/drive_c/windows/syswow64"

# A prefix whose creation was interrupted (Ctrl+C) has its registry files but not all of its DLLs, and wineboot cannot repair
# that ("wine: could not load kernel32.dll"): such a prefix is moved aside and made again.
prefix_complete() {
    [ -f "$WINEPREFIX/system.reg" ] && [ -f "$WINEPREFIX/drive_c/windows/system32/kernel32.dll" ] \
        && [ -f "$WINEPREFIX/drive_c/windows/syswow64/kernel32.dll" ]
}

if [ "$SHARED" = 0 ]; then
step "Wine prefix"
# A ucrtbase.dll in system32 that is neither Wine's nor a complete DLL (an earlier version of this installer could leave
# one, see the step "C runtime of After Effects 2027") stops every Wine program, wineboot included, so it is replaced by
# Wine's own before anything here starts Wine.
UCRT_DST="$WINEPREFIX/drive_c/windows/system32/ucrtbase.dll"
ucrt_damaged() { [ -f "$UCRT_DST" ] && ! grep -aq "Wine builtin DLL" "$UCRT_DST" && ! aegnux_pe64_ok "$UCRT_DST"; }
if ucrt_damaged; then
    run "replacing the damaged ucrtbase.dll in the prefix by Wine's own" install -m 644 "$WINE_BIN_DIR/../lib/wine/x86_64-windows/ucrtbase.dll" "$UCRT_DST"
fi
if prefix_complete && [ "$FORCE" = 0 ]; then
    good "found: $WINEPREFIX"
    # A new runner updates the prefix at its first start anyway; done here, the first start of After Effects does not
    # wait for it. The update does not touch DLLs that are not Wine's (DXVK, vkd3d-proton, the CUDA bridge).
    if [ "$RUNNER_UPDATED" = 1 ]; then
        run "updating the prefix for Wine $WINE_VER" wineboot -u
        settle
    fi
else
    if [ -n "$(ls -A "$WINEPREFIX" 2> /dev/null)" ] && ! prefix_complete; then
        UNFINISHED="$WINEPREFIX.unfinished-$(date +%Y%m%d_%H%M%S)"
        mv "$WINEPREFIX" "$UNFINISHED" && note "the prefix was incomplete (an interrupted install?); it is kept as $UNFINISHED"
    fi
    mkdir -p "$WINEPREFIX"
    run "creating the prefix" wineboot -i
    run "setting Windows 10" wine reg add 'HKCU\Software\Wine' /v Version /d win10 /f
    settle
fi

step "Visual C++ runtime and d3dcompiler"
# Wine ships builtin copies of these DLLs, so the files prove nothing; winetricks keeps a log.
if grep -qx vcrun2022 "$WINEPREFIX/winetricks.log" 2> /dev/null \
   && grep -qx d3dcompiler_47 "$WINEPREFIX/winetricks.log" 2> /dev/null && [ "$FORCE" = 0 ]; then
    good "found"
else
    fetch "$WT_URL" "$DL/winetricks-20250102" "$WT_SHA"
    mkdir -p "$AEGNUX_HOME/bin"
    install -m 755 "$DL/winetricks-20250102" "$AEGNUX_HOME/bin/winetricks"
    run "winetricks vcrun2022 d3dcompiler_47 (slow)" "$AEGNUX_HOME/bin/winetricks" -q vcrun2022 d3dcompiler_47
    settle
fi

step "DXVK and vkd3d-proton"
if [ -f "$SYS32/dxgi.dll" ] && ! grep -aq "Wine builtin DLL" "$SYS32/dxgi.dll" \
   && [ -f "$SYS32/d3d12.dll" ] && ! grep -aq "Wine builtin DLL" "$SYS32/d3d12.dll" && [ "$FORCE" = 0 ]; then
    good "found"
else
    fetch "$DXVK_URL" "$DL/dxvk-3.0.1.tar.gz" "$DXVK_SHA"
    fetch "$VKD3D_URL" "$DL/vkd3d-proton-3.0.1.tar.zst" "$VKD3D_SHA"
    run "unpacking DXVK" tar -xzf "$DL/dxvk-3.0.1.tar.gz" -C "$DL"
    for dll in d3d9 d3d10core d3d11 dxgi; do
        cp "$DL/dxvk-3.0.1/x64/$dll.dll" "$SYS32/"
        cp "$DL/dxvk-3.0.1/x32/$dll.dll" "$SYS64/"
        run "override $dll" wine reg add 'HKCU\Software\Wine\DllOverrides' /v "$dll" /d "native,builtin" /f
    done
    rm -rf "$DL/vkd3d-proton-3.0.1"
    run "unpacking vkd3d-proton" tar --zstd -xf "$DL/vkd3d-proton-3.0.1.tar.zst" -C "$DL"
    settle
    run "installing vkd3d-proton" bash -c "cd '$DL/vkd3d-proton-3.0.1' && ./setup_vkd3d_proton.sh install"
    settle
fi

step "CUDA bridge"
if [ "$CUDA" = 1 ]; then
    if [ -f "$SYS32/nvcuda.dll" ] && [ "$FORCE" = 0 ]; then
        good "found"
    else
        fetch "$NVLIBS_URL" "$DL/nvidia-libs-v1.0.2.tar.xz" "$NVLIBS_SHA"
        mkdir -p "$WINEPREFIX/nvidia-libs"
        run "unpacking nvidia-libs" tar -xJf "$DL/nvidia-libs-v1.0.2.tar.xz" -C "$WINEPREFIX/nvidia-libs"
        run "installing nvidia-libs" "$WINEPREFIX/nvidia-libs/nvidia-libs-v1.0.2/setup_nvlibs.sh" install
        settle
    fi
else
    good "skipped"
fi

fi

step "After Effects files"
if [ -n "$OPT_ZIP" ] && [ "$AE_SRC" = "$OPT_ZIP" ]; then
    run "extracting Support Files" python3 -IB "$HERE/scripts/ae_payload.py" "$OPT_ZIP" "$AE_DIR"
    AE_SRC=$AE_DIR
fi
if [ "$AE_SRC" = "$AE_DIR" ] || { [ -f "$AE_DIR/AfterFX.exe" ] && [ "$FORCE" = 0 ]; }; then
    good "already in $AE_DIR"
else
    SZ=$(du -sh "$AE_SRC" 2> /dev/null | cut -f1)
    mkdir -p "$AE_DIR"
    # Modes are not copied: files from a Windows drive arrive read-only (r-xr-xr-x), and
    # After Effects writes into its own folders.
    if have rsync; then
        run "copying ${SZ:-?} to $AE_DIR" rsync -rlt "$AE_SRC/" "$AE_DIR/"
    else
        run "copying ${SZ:-?} to $AE_DIR" cp -r --no-preserve=mode,ownership "$AE_SRC/." "$AE_DIR/"
    fi
fi
# Also repairs an earlier copy whose files are read-only.
chmod -R u+rwX,go+rX "$AE_DIR" 2> /dev/null || true
if [ "$SHARED" = 1 ]; then
    # Keep both Direct2D fixes and Adobe's compiler local to After Effects.
    d2d="$AE_DIR/d2d1.dll"
    [ ! -e "$d2d" ] || grep -aqF -e "Wine builtin DLL" -e "NuxFX Direct2D layers" "$d2d" || die "refusing to replace $d2d"
    run "local Direct2D" install -m644 "$WINE_BIN_DIR/../lib/wine/x86_64-windows/d2d1.dll" "$d2d"
    run "After Effects Direct2D fixes" "$HERE/scripts/patch_wine_d2d1.sh" "$d2d"
    if [ -f "$AE_DIR/CEPHtmlEngine/d3dcompiler_47.dll" ] && [ ! -e "$AE_DIR/d3dcompiler_47.dll" ]; then
        run "local compiler" ln -s CEPHtmlEngine/d3dcompiler_47.dll "$AE_DIR/d3dcompiler_47.dll"
    fi
elif [ -f "$AE_DIR/CEPHtmlEngine/d3dcompiler_47.dll" ]; then
    run "Adobe's d3dcompiler_47 for Advanced 3D" cp "$AE_DIR/CEPHtmlEngine/d3dcompiler_47.dll" "$SYS32/d3dcompiler_47.dll"
else
    note "CEPHtmlEngine/d3dcompiler_47.dll not found: Advanced 3D needs it"
fi
# AMD + ROCm OpenCL: build the OpenCL.dll proxy into the AE folder. It forwards to Wine's
# builtin opencl.dll and implements the D3D11 interop queries GPUFoundation needs before
# BEE_IsCalderHardwareSupported can pass; without it Advanced 3D stays Classic 3D on AMD
# (docs/technical-note.md section 18). A failed build is not fatal: AE then renders in
# software/OpenCL as without the proxy, and scripts/doctor.sh says so.
if [ "$AMD_OPENCL" = 1 ] && aegnux_rocm_opencl_icd > /dev/null; then
    soft "building the OpenCL shim (Advanced 3D on AMD)" "$HERE/scripts/build_opencl_shim.sh"
fi

step "Adobe Desktop Common"
if [ "$AE_MAJOR" -lt 26 ]; then
    good "not needed for this After Effects version"
elif [ -d "$ADC_DST/NGL" ] && [ "$FORCE" = 0 ]; then
    good "found: $ADC_DST"
elif [ -n "$ADC_SRC" ]; then
    mkdir -p "$ADC_DST"
    if have rsync; then
        run "copying $(du -sh "$ADC_SRC" 2> /dev/null | cut -f1) to the prefix" rsync -rlt "$ADC_SRC/" "$ADC_DST/"
    else
        run "copying $(du -sh "$ADC_SRC" 2> /dev/null | cut -f1) to the prefix" cp -r --no-preserve=mode,ownership "$ADC_SRC/." "$ADC_DST/"
    fi
    chmod -R u+rwX,go+rX "$ADC_DST" 2> /dev/null || true
else
    note "After Effects $AE_V needs the folder \"$ADC_REL\" of your Windows installation and it was not found next to the After Effects folder"
    say "         run again with --windows DIR (DIR holds \"Program Files\"), or copy that folder to $ADC_DST"
fi

step "Machine learning models"
# Object Matte (Roto Brush) of After Effects 26 loads its models from this folder; without it the propagation of a stroke to
# the other frames waits for ever ("initializing Adobe Sensei propagation module").
if [ "$AE_MAJOR" -lt 26 ]; then
    good "not needed for this After Effects version"
elif compgen -G "$ML_DST/*/*/module" > /dev/null && [ "$FORCE" = 0 ]; then
    good "found: $ML_DST"
elif [ -n "$OPT_ZIP" ] && [ -f "$OPT_ZIP" ] && [ "$ML_VER" = 27.0 ] && [ -z "$ML_SRC" ]; then
    run "Object Mask models from ZIP" python3 -IB "$HERE/scripts/ae_payload.py" "$OPT_ZIP" --models "$WINEPREFIX/drive_c/$ML_REL"
elif [ -n "$ML_SRC" ]; then
    mkdir -p "$ML_DST"
    if have rsync; then
        run "copying $(du -sh "$ML_SRC" 2> /dev/null | cut -f1) to the prefix" rsync -rlt "$ML_SRC/" "$ML_DST/"
    else
        run "copying $(du -sh "$ML_SRC" 2> /dev/null | cut -f1) to the prefix" cp -r --no-preserve=mode,ownership "$ML_SRC/." "$ML_DST/"
    fi
    chmod -R u+rwX,go+rX "$ML_DST" 2> /dev/null || true
else
    note "Roto Brush (Object Matte) needs the folder \"$ML_REL/$ML_VER\" of your Windows installation and it was not found next to the After Effects folder"
    say "         run again with --windows DIR (DIR holds \"Program Files\"), or copy that folder to $ML_DST"
fi

step "C++ exception handling"
# Wine's builtin vcruntime140_1.dll mishandles the C++ exceptions of After Effects 26's Photoshop engine: the Render Queue
# could not write TIFF and Photoshop files, and Vibrance and Brightness & Contrast (software mode) returned empty frames.
# winetricks' vcrun2022 does not help, its setup leaves Wine's builtin file in place. Microsoft's file next to AfterFX.exe
# is loaded instead (only After Effects 26 and newer; After Effects 24 is left as it was tested).
extract_vcruntime140_1() { # VC_redist.x64.exe -> $AE_DIR/vcruntime140_1.dll
    local t
    t=$(mktemp -d) || return 1
    # cabextract warns about extra bytes at the end of the cabinet; the hash of the file decides
    cabextract -q -d "$t" -F a12 "$1" || true
    cabextract -q -d "$t" -F vcruntime140_1.dll_amd64 "$t/a12" || true
    if [ "$(sha256sum "$t/vcruntime140_1.dll_amd64" 2> /dev/null | cut -c1-64)" != "$AEGNUX_VCRUNTIME140_1_SHA" ]; then
        rm -rf "$t"
        echo "vcruntime140_1.dll of the expected build was not found in the download"
        return 1
    fi
    install -m 755 "$t/vcruntime140_1.dll_amd64" "$AE_DIR/vcruntime140_1.dll"
    rm -rf "$t"
}
if [ "$AE_MAJOR" -lt 26 ]; then
    good "not needed for this After Effects version"
elif [ "$(sha256sum "$AE_DIR/vcruntime140_1.dll" 2> /dev/null | cut -c1-64)" = "$AEGNUX_VCRUNTIME140_1_SHA" ] && [ "$FORCE" = 0 ]; then
    good "found: $AE_DIR/vcruntime140_1.dll"
else
    cache="${XDG_CACHE_HOME:-$HOME/.cache}/winetricks/vcrun2022/vc_redist.x64.exe"
    if [ "$(sha256sum "$cache" 2>/dev/null | cut -c1-64)" = "$VCR_SHA" ]; then
        vcr_file=$cache
    else
        vcr_file="$DL/vc_redist.x64.exe"
        fetch "$VCR_URL" "$vcr_file" "$VCR_SHA"
    fi
    run "unpacking vcruntime140_1.dll" extract_vcruntime140_1 "$vcr_file"
fi

step "C runtime of After Effects 2027"
# About ten seconds after the start (right after the plugins are loaded; the last line of its log is "<OCIOWrapper> ...
# OpenColorIO Library VersionHex") After Effects 27 dies with an access violation in Wine's builtin ucrtbase.dll, on a
# thread pool thread. With Microsoft's ucrtbase.dll of the Windows installation it runs. The file goes to the prefix's
# system32: After Effects imports the C runtime through the api-ms-win-crt-* API sets, and Wine's loader takes the target
# of an API set from system32 only (find_apiset_dll() in ntdll), so a copy next to AfterFX.exe is never loaded. The
# override is set for AfterFX.exe only, so Wine's own programs keep Wine's ucrtbase.dll; wineboot -u (after a runner
# update) does not replace a file that is not one of Wine's.
# The file is checked before and after the copy (aegnux_pe64_ok): a damaged copy in system32 stops every Wine program
# with "error c000012f", Wine's own included, whatever the override says. When the file in Windows/System32 cannot be
# read whole, other copies on the same Windows installation are tried (the component store, programs that ship one).
ucrt_sources() { # WINDOWS_ROOT: copies of ucrtbase.dll, the one of System32 first
    [ -n "$1" ] || return 0
    printf '%s\n' "$1/Windows/System32/ucrtbase.dll"
    ls -d "$1"/Windows/WinSxS/amd64_microsoft-windows-ucrt_*/ucrtbase.dll 2> /dev/null | sort -rV
    find "$1/Program Files" "$1/Program Files (x86)" -maxdepth 3 -iname ucrtbase.dll 2> /dev/null | sort
}
# dd and not cp or install: those two ask the file system where the file has data (SEEK_DATA), and the kernel's ntfs3
# driver (Linux 7.0 and newer, until the fix "fs/ntfs3: fix SEEK_DATA/SEEK_HOLE for WOF compressed and dedup files")
# answers "nowhere" for a file that Windows stores with its system compression (CompactOS). The copy is then a file of
# the right size full of zeros, although reading the file gives the right bytes (sha256sum matches). dd only reads.
copy_ucrtbase() { # SRC: copy by reading, check the copy, then put it in place
    rm -f "$UCRT_DST.new"
    dd if="$1" of="$UCRT_DST.new" bs=1M status=none && aegnux_pe64_ok "$UCRT_DST.new" && chmod 644 "$UCRT_DST.new" \
        && mv -f "$UCRT_DST.new" "$UCRT_DST" && return 0
    rm -f "$UCRT_DST.new"
    return 1
}
if [ "$SHARED" = 1 ] && [ "$AE_MAJOR" -ge 27 ]; then
    if [ -n "${WIN_ROOT:-}" ] && [ -f "$WIN_ROOT/Windows/System32/ucrtbase.dll" ] &&
            ! [ "$WIN_ROOT/Windows/System32/ucrtbase.dll" -ef "$SYS32/ucrtbase.dll" ]; then
        run "Microsoft C runtime" env AEGNUX_UCRT_LOCK_FD="$plugin_lock" "$HERE/scripts/shared_ucrt.sh" "$WIN_ROOT/Windows/System32/ucrtbase.dll"
    elif grep -aq "Wine builtin DLL" "$SYS32/ucrtbase.dll"; then
        note "Microsoft UCRT required. Use --windows DIR or scripts/shared_ucrt.sh --download."
    fi
elif [ "$AE_MAJOR" -lt 27 ]; then
    good "not needed for this After Effects version"
else
    if [ -z "${WIN_ROOT:-}" ]; then
        mapfile -t _DRIVES < <(windows_drives)
        for d in "${_DRIVES[@]}"; do
            if [ -f "$d/Windows/System32/ucrtbase.dll" ]; then WIN_ROOT=$d; break; fi
        done
    fi
    UCRT_SRC=""
    # The override comes first, and the file only when no Wine program runs any more: after a prefix update
    # (wineboot -u) the next start of Wine writes Wine's own ucrtbase.dll once more (the file was in use during the
    # update, so its replacement waits for that start), which would undo a copy made before it.
    run "loading ucrtbase.dll of system32 for AfterFX.exe" wine reg add 'HKCU\Software\Wine\AppDefaults\AfterFX.exe\DllOverrides' /v ucrtbase /d "native,builtin" /f
    settle
    if [ -f "$UCRT_DST" ] && ! grep -aq "Wine builtin DLL" "$UCRT_DST" && aegnux_pe64_ok "$UCRT_DST" && [ "$FORCE" = 0 ]; then
        good "found: $UCRT_DST"
    else
        while IFS= read -r f; do
            [ -e "$f" ] || continue
            if aegnux_pe64_ok "$f" && copy_ucrtbase "$f"; then UCRT_SRC=$f; break; fi
            note "no complete x86-64 DLL could be read from the Windows partition, skipped: $f"
        done < <(ucrt_sources "${WIN_ROOT:-}")
        if [ -n "$UCRT_SRC" ]; then
            good "copied to the prefix: $UCRT_SRC"
        else
            # A ZIP brings no Windows files: take Microsoft's redistributable, as a shared prefix does at its first start.
            [ "${AEGNUX_FETCH_UCRT:-1}" = 0 ] || soft "downloading Microsoft's C runtime" "$HERE/scripts/shared_ucrt.sh" --download
            if grep -aq "Wine builtin DLL" "$UCRT_DST" || ! aegnux_pe64_ok "$UCRT_DST"; then
                note "After Effects 2027 closes with \"Crash in progress\" without Microsoft's ucrtbase.dll; run again with internet access, or with --windows DIR"
            fi
        fi
    fi
fi

if [ "$SHARED" = 1 ]; then
    touch "$WINEPREFIX/.nuxfx-shared" || die "cannot mark shared prefix"
fi
soft "building native launcher" "$HERE/scripts/build_launch.sh"
if [ -f "$AE_DIR/CEPHtmlEngine/d3dcompiler_47.dll" ]; then
    soft "building the interface shader cache" "$HERE/scripts/build_shader_cache.sh"
fi
soft "building the Direct2D layers" "$HERE/scripts/build_d2d1.sh"
step "Plugins and extensions"
copy_in() { # SRC DEST
    mkdir -p "$2"
    cp -rn "$1/." "$2/"
}
if [ ${#PLUGIN_DIRS[@]} -eq 0 ] && [ ${#EXT_DIRS[@]} -eq 0 ]; then
    good "none chosen (put .aex files in: $PLUG_DEST)"
    mkdir -p "$PLUG_DEST" "$CEP_DEST" "$CEP_USER_DEST"
fi
for d in "${PLUGIN_DIRS[@]}"; do run "plugins from $d" copy_in "$d" "$PLUG_DEST"; done
for d in "${EXT_DIRS[@]}"; do run "extensions from $d" copy_in "$d" "$CEP_DEST"; done
[ "$SHARED" = 1 ] || chmod -R u+rwX,go+rX "$PLUG_DEST" "$CEP_DEST" "$CEP_USER_DEST" 2> /dev/null || true

step "Settings and menu entry"
run "AE preferences" "$HERE/scripts/ae_prefs.sh"
APPS="${XDG_DATA_HOME:-$HOME/.local/share}/applications"
mkdir -p "$APPS"
cat > "$APPS/nuxfx-after-effects.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=After Effects (NuxFX)
Comment=Adobe After Effects under Wine
Exec="$HERE/scripts/launch_ae.sh"
Terminal=false
Icon=$HERE/assets/readme/icon.svg
Categories=AudioVideo;Video;AudioVideoEditing;
EOF
good "menu entry: $APPS/nuxfx-after-effects.desktop"

step "Check"
"$HERE/scripts/doctor.sh" || note "doctor.sh reported failures; read them above"

head1 "Done"
say "  Start:  $HERE/scripts/launch_ae.sh   (or the \"After Effects (NuxFX)\" menu entry)"
say "  Stop:   $HERE/scripts/stop_ae.sh"
say "  Plugins and extensions can be added later to:"
say "    $PLUG_DEST"
say "    $CEP_DEST"
say "  Log: $LOG"
