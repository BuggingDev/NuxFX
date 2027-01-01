#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Checks the host, the Wine prefix and the After Effects setup, and prints what is
# missing with an install hint for this distribution. Read-only: changes nothing.
#
#   doctor.sh           runtime checks
#   doctor.sh --build   also checks the tools that build_dzn.sh needs
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$HERE/common.sh"

FAILS=0
WARNS=0
ok()   { printf '  ok    %s\n' "$*"; }
warn() { printf '  WARN  %s\n' "$*"; WARNS=$((WARNS + 1)); }
fail() { printf '  FAIL  %s\n' "$*"; FAILS=$((FAILS + 1)); }
have() { command -v "$1" > /dev/null 2>&1; }

# sha256 of the DXVK 3.0.1 / vkd3d-proton 3.0.1 DLLs everything was tested with.
TESTED_DLLS="dxgi.dll 5270db8eca25a0bc85d5aad623feaae28fa2d655ae138a47fc10c72e4ef5d899
d3d11.dll 411e198cad14d1c726b6f395cf2b9a477b5df6b8b05de9b26a5ec1b615291be6
d3d12.dll aed51497c0efa76c9ffc30386ff0957197824cd4734ce64b4e962d3551fba43c
d3d12core.dll 68b8bc7b32f9b1b1b0526e9e2e769731dd8da9af0f2b40f76012385b9d5721df"

echo "Host"
if [ -r /etc/os-release ]; then ok "distribution: $(. /etc/os-release; echo "${PRETTY_NAME:-unknown}")"; fi
ok "kernel: $(uname -r)"
MODE=$(aegnux_vulkan_mode)
if is_d3d12_host; then
    ok "Direct3D 12 route (/dev/dxg present): Vulkan through dzn, OpenGL through Mesa's D3D12 driver"
else
    ok "host-driver route: the host's own Vulkan and OpenGL drivers are used; dzn is not needed"
fi
ok "Vulkan driver mode: $MODE"
# The Wine TkG runner synchronizes through NTsync when the kernel has /dev/ntsync, otherwise through the wineserver: it is
# built without esync and fsync, so WINEESYNC and WINEFSYNC change nothing.
if [ -e /dev/ntsync ]; then ok "/dev/ntsync present"; else warn "/dev/ntsync missing: Wine's NTsync is not used on this kernel (the runner then synchronizes through the wineserver; it has no esync or fsync)"; fi
ok "ptrace_scope: $(cat /proc/sys/kernel/yama/ptrace_scope 2> /dev/null || echo unknown) (1: a debugger can attach only to its own child processes)"
if [ -n "${DISPLAY:-}${WAYLAND_DISPLAY:-}" ]; then
    ok "display: ${DISPLAY:-} ${WAYLAND_DISPLAY:-}"
    # After Effects was verified with Wine's X11 driver; on a Wayland desktop that is XWayland.
    case "$(aegnux_wine_driver)" in
        x11)
            if [ -z "${DISPLAY:-}" ]; then
                fail "AEGNUX_WAYLAND=0 needs an X display and DISPLAY is not set (in a Wayland session start XWayland: $(aegnux_pkg_hint xwayland))"
            elif [ -n "${WAYLAND_DISPLAY:-}" ]; then
                ok "Wayland session: Wine uses X11 through XWayland (DISPLAY=${DISPLAY}); the Wayland socket is hidden from Wine"
            fi
            ;;
        wayland)
            MISSING=$(aegnux_wayland_missing_symbols)
            if [ -n "$MISSING" ]; then
                fail "Wine would use its Wayland driver, which cannot load here (libwayland-client lacks $MISSING): start from a session that has XWayland (DISPLAY set; $(aegnux_pkg_hint xwayland)) or an X11 session"
            elif [ -z "${DISPLAY:-}" ] && have Xwayland; then
                warn "Wine uses its Wayland driver because DISPLAY is not set (XWayland is installed but not running); After Effects was verified with X11 only"
            elif [ -z "${DISPLAY:-}" ]; then
                warn "Wine uses its Wayland driver: there is no X display and XWayland is missing ($(aegnux_pkg_hint xwayland)); After Effects was verified with X11 only"
            else
                warn "AEGNUX_WAYLAND=1: Wine uses its own Wayland driver; After Effects was verified with X11 only"
            fi
            ;;
    esac
else
    fail "neither DISPLAY nor WAYLAND_DISPLAY is set (start from a desktop session)"
fi
# Heavy memory use: a Wine program with a large working set needs many memory mappings, and
# some distributions still ship the kernel default of 65530 (others raised it to 1048576).
MAPS=$(cat /proc/sys/vm/max_map_count 2> /dev/null || echo 0)
if [ "$MAPS" -ge 1048576 ] 2> /dev/null; then
    ok "vm.max_map_count: $MAPS"
else
    warn "vm.max_map_count is $MAPS (1048576 is recommended; programs that use a lot of memory can crash when it is too low): echo 'vm.max_map_count=1048576' | sudo tee /etc/sysctl.d/99-nuxfx.conf && sudo sysctl --system"
fi

echo "Wine and After Effects"
if [ -f "$AEGNUX_CONFIG" ]; then
    UNKNOWN=$(sed -n 's/^\([A-Za-z_][A-Za-z0-9_]*\)=.*/\1/p' "$AEGNUX_CONFIG" | while IFS= read -r k; do
        case " $AEGNUX_CONFIG_KEYS " in *" $k "*) ;; *) echo "$k" ;; esac
    done | tr '\n' ' ')
    if [ -n "$UNKNOWN" ]; then warn "aegnux.conf keys that are ignored: $UNKNOWN"; else ok "aegnux.conf: all keys are used"; fi
fi
if [ -x "$WINE_BIN_DIR/wine" ]; then
    # install.sh installs the newest Wine TkG staging build (or the one AEGNUX_WINE_VERSION pins) and updates the runner
    # when it runs again; GitHub is asked here for the newest one.
    RUNNER_V=$("$WINE_BIN_DIR/wine" --version 2> /dev/null)
    if aegnux_shared; then
        WANT=""
        ok "Wine prefix and runner managed by PremiereNux"
    elif [ -n "${AEGNUX_WINE_VERSION:-}" ]; then
        WANT=$AEGNUX_WINE_VERSION; WHY="pinned by AEGNUX_WINE_VERSION"
    else
        WANT=$(aegnux_wine_release | cut -d' ' -f1); WHY="the newest Wine TkG staging build"
    fi
    case "$RUNNER_V" in
        # "wine --version" writes a release candidate without the hyphen (wine-12.0rc2 for the release 12.0-rc2)
        "wine-$WANT."*|"wine-$WANT "*|"wine-${WANT/-rc/rc}."*|"wine-${WANT/-rc/rc} "*) ok "Wine runner: $RUNNER_V ($WHY)" ;;
        *) if aegnux_shared; then
               ok "Wine runner: $RUNNER_V (PremiereNux)"
           elif [ -z "$WANT" ]; then
               ok "Wine runner: $RUNNER_V (GitHub could not be asked for the newest build; tested: $AEGNUX_WINE_TESTED)"
           else
               warn "Wine runner: $RUNNER_V, but $WHY is $WANT: ./install.sh updates the runner"
           fi ;;
    esac
else
    fail "no Wine runner at $WINE_BIN_DIR (set WINE_BIN_DIR)"
fi
if [ -x "$WINE_BIN_DIR/wine" ]; then
    D2D_ARGS=()
    if [ -f "$AE_DIR/nuxfx_d2d1.dll" ]; then D2D_ARGS+=("$AE_DIR/nuxfx_d2d1.dll")
    elif aegnux_shared; then D2D_ARGS+=("$AE_DIR/d2d1.dll"); fi
    D2D_OUT=$("$AEGNUX_SCRIPTS_DIR/patch_wine_d2d1.sh" --check "${D2D_ARGS[@]}" 2>&1); D2D_RC=$?
    case "$D2D_RC" in
        1) fail "Direct2D: $D2D_OUT" ;;
        0) ok "Direct2D: both fixes are in Wine's d2d1.dll (EndDraw for command lists; streaming a path geometry whose Close() failed; patches-wine/)" ;;
        4) warn "Direct2D: a fix is missing from Wine's d2d1.dll (After Effects 26 and newer show 'Direct2D Drawbot error' boxes, 27 stops before its first window): ./install.sh applies them" ;;
        *) while IFS= read -r l; do
               case "$l" in *"not found"*) warn "Direct2D: ${l#d2d1.dll: }" ;; esac
           done <<< "$D2D_OUT" ;;
    esac
    if [ ! -f "$AE_DIR/AfterFX.exe" ]; then :
    elif [ -f "$AE_DIR/nuxfx_d2d1.dll" ] && grep -aqF "NuxFX Direct2D layers" "$AE_DIR/d2d1.dll" 2> /dev/null; then
        ok "Direct2D layers: installed"
    elif grep -aqF "NuxFX Direct2D layers" "$AE_DIR/d2d1.dll" 2> /dev/null; then
        fail "Direct2D layers: nuxfx_d2d1.dll is missing next to d2d1.dll, After Effects cannot draw; run scripts/build_d2d1.sh"
    else
        warn "Direct2D layers: not installed. Parts of panels disappear while After Effects redraws them, also during playback; run scripts/build_d2d1.sh (needs clang and lld, or MinGW-w64)"
    fi
fi
if [ -f "$AE_DIR/CEPHtmlEngine/d3dcompiler_47.dll" ]; then
    if [ "${AEGNUX_SHADER_CACHE:-1}" != 1 ]; then
        ok "interface shader cache: off (AEGNUX_SHADER_CACHE)"
    elif grep -aqF "NuxFX shader cache" "$AE_DIR/d3dcompiler_47.dll" 2> /dev/null; then
        ok "interface shader cache: installed"
    else
        warn "interface shader cache: not installed. After Effects compiles its interface shaders again at every start; run scripts/build_shader_cache.sh (needs clang and lld, or MinGW-w64)"
    fi
fi
if [ "${AEGNUX_IMAGE_CACHE_MB:-6144}" = 0 ]; then
    ok "module cache: off (AEGNUX_IMAGE_CACHE_MB)"
elif [ -f "$AEGNUX_HOME/lib/nuxfx_images.so" ] && [ -x "$AEGNUX_HOME/lib/nuxfx-images" ]; then
    ok "module cache: installed, $("$AEGNUX_HOME/lib/nuxfx-images" --status "$AEGNUX_HOME/cache/images" 2>&1) (filled when After Effects closes)"
else
    warn "module cache: not installed. Wine reads all of Adobe's modules into memory at every start; run scripts/build_launch.sh"
fi
if [ "${AEGNUX_VK_STARTUP:-1}" != 1 ]; then
    ok "Vulkan layer for faster panels: off (AEGNUX_VK_STARTUP)"
elif [ ! -e /proc/driver/nvidia/version ]; then
    ok "Vulkan layer for faster panels: not used (NVIDIA only)"
elif [ -f "$AEGNUX_HOME/lib/vulkan/nuxfx_startup.json" ] && [ -f "$AEGNUX_HOME/lib/vulkan/nuxfx_startup.so" ]; then
    ok "Vulkan layer for faster panels: installed"
else
    warn "Vulkan layer for faster panels: not installed; run scripts/build_launch.sh"
fi
if [ "${AEGNUX_PRESENT_WAIT:-1}" != 1 ]; then
    ok "Vulkan layer for complete panels: off (AEGNUX_PRESENT_WAIT)"
elif [ -f "$AEGNUX_HOME/lib/vulkan/nuxfx_present.json" ] && [ -f "$AEGNUX_HOME/lib/vulkan/nuxfx_present.so" ]; then
    ok "Vulkan layer for complete panels: installed"
else
    warn "Vulkan layer for complete panels: not installed. A dialog can stay black until it is redrawn; run scripts/build_launch.sh"
fi
if [ "${AEGNUX_MENU_TEXT:-1}" != 1 ]; then
    ok "clear disabled menu entries: off (AEGNUX_MENU_TEXT)"
elif [ -f "$AEGNUX_HOME/lib/nuxfx_menu.so" ]; then
    ok "clear disabled menu entries: installed"
else
    warn "clear disabled menu entries: not installed. They look doubled; run scripts/build_launch.sh"
fi
if [ -s "$AEGNUX_HOME/cache/startup.pages" ]; then
    ok "read-ahead for the first start after a boot: ready"
else
    ok "read-ahead for the first start after a boot: the list is made half a minute after the next such start"
fi
if [ -f "$WINEPREFIX/system.reg" ]; then ok "prefix: $WINEPREFIX"; else fail "no Wine prefix at $WINEPREFIX (set WINEPREFIX)"; fi
if grep -aq '^"RelayExclude"' "$WINEPREFIX/user.reg" 2> /dev/null; then warn "the prefix has a RelayExclude list (wine.inf): relay traces hide the critical-section calls; remove it from HKCU\Software\Wine\Debug to see them"; fi
if [ -f "$AE_DIR/AfterFX.exe" ]; then
    ok "After Effects: $AE_DIR (version ${AE_VERSION:-$(aegnux_ae_version)}; tested: 24.6, 26.5, 27.0)"
    # After Effects 26 and newer start some programs and a browser (CEF) from Adobe Desktop Common
    case "$(aegnux_ae_version | cut -d. -f1)" in
        2[6-9]|[3-9][0-9])
            if [ -d "$WINEPREFIX/drive_c/Program Files/Common Files/Adobe/Adobe Desktop Common/NGL" ]; then
                ok "Adobe Desktop Common is in the prefix"
            else
                warn "Adobe Desktop Common is not in the prefix (After Effects 26 and newer need it; ./install.sh --windows DIR copies it)"
            fi
            if compgen -G "$WINEPREFIX/drive_c/Program Files/Common Files/Adobe/After Effects/$(aegnux_ae_version | cut -d. -f1,2)/*/*/module" > /dev/null; then
                ok "machine learning models of Roto Brush are in the prefix"
            else
                warn "the machine learning models of After Effects (Program Files/Common Files/Adobe/After Effects/<version>) are not in the prefix: Roto Brush waits for ever; ./install.sh --windows DIR copies them"
            fi
            if [ "$(sha256sum "$AE_DIR/vcruntime140_1.dll" 2> /dev/null | cut -c1-64)" = "$AEGNUX_VCRUNTIME140_1_SHA" ]; then
                ok "C++ exception handling: Microsoft's vcruntime140_1.dll is next to AfterFX.exe"
            else
                warn "vcruntime140_1.dll of the Visual C++ 14.44 runtime is not next to AfterFX.exe: TIFF and Photoshop output, Vibrance and Brightness & Contrast (software mode) fail without it; run ./install.sh to add it"
            fi ;;
    esac
    # After Effects 27 needs Microsoft's ucrtbase.dll in the prefix's system32 (the API sets it imports the C runtime
    # through are loaded from there only) and an override for AfterFX.exe: with Wine's builtin copy it dies ten seconds
    # after the start.
    case "$(aegnux_ae_version | cut -d. -f1)" in
        2[7-9]|[3-9][0-9])
            UCRT="$WINEPREFIX/drive_c/windows/system32/ucrtbase.dll"
            if [ -f "$UCRT" ] && ! grep -aq "Wine builtin DLL" "$UCRT" && ! aegnux_pe64_ok "$UCRT"; then
                fail "C runtime: the ucrtbase.dll in the prefix (system32) is not a complete x86-64 DLL (a damaged copy from the Windows partition): every Wine program stops with \"error c000012f\"; run ./install.sh --windows DIR, which replaces or removes it"
            elif [ -f "$UCRT" ] && ! grep -aq "Wine builtin DLL" "$UCRT" \
               && { aegnux_shared || grep -q '"ucrtbase"="native' "$WINEPREFIX/user.reg" 2> /dev/null; }; then
                ok "C runtime: Microsoft's ucrtbase.dll is in the prefix and loaded for AfterFX.exe"
            else
                if aegnux_shared; then
                    fail "Microsoft UCRT is missing. Close both editors, run scripts/shared_ucrt.sh --download or use --windows DIR."
                else
                    fail "After Effects 27 needs Microsoft's ucrtbase.dll in the prefix (system32) and an override for AfterFX.exe, otherwise it shows \"Crash in progress\" about ten seconds after the start; run ./install.sh again with internet access, or with --windows DIR"
                fi
            fi ;;
    esac
else
    fail "AfterFX.exe not found in $AE_DIR (set AE_DIR)"
fi
# After Effects' default text font is Myriad Pro. Without it in the prefix, After Effects takes a font
# of its own choice, which can be one without Latin letters when many fonts (Noto) are installed.
if [ -f "$AE_DIR/pdfl/Fonts/MyriadPro-Regular.otf" ]; then
    if [ -f "$WINEPREFIX/drive_c/windows/Fonts/MyriadPro-Regular.otf" ]; then
        ok "Myriad Pro (After Effects' default text font) is in the prefix"
    elif [ "${AEGNUX_DEFAULT_FONT:-1}" = 0 ]; then
        warn "AEGNUX_DEFAULT_FONT=0: new text layers may start with a font that has no Latin letters (invisible text)"
    else
        warn "Myriad Pro is not in the prefix yet: scripts/launch_ae.sh (ae_prefs.sh) copies it from $AE_DIR/pdfl/Fonts before the next start"
    fi
fi

if [ -x "$AEGNUX_HOME/lib/nuxfx-launch" ] && [ "${AEGNUX_NATIVE_LAUNCH:-1}" = 1 ]; then
    ok "Native launcher: timer slack ${AEGNUX_TIMER_SLACK_NS:-1} ns, read-ahead ${AEGNUX_PREFETCH_MB:-64} MiB"
fi
echo "Vulkan"
if [ "$MODE" = dzn ]; then
    ICD=$(aegnux_dzn_icd)
    if [ -f "$ICD" ]; then
        LIB=$(sed -n 's/.*"library_path": *"\([^"]*\)".*/\1/p' "$ICD")
        if [ -f "$LIB" ]; then
            REC="$DZN_PREFIX/.nuxfx-prebuilt"
            if [ -f "$REC" ] && [ "$(sed -n 's/^series=//p' "$REC")" = "$(aegnux_series_hash)" ]; then
                ok "dzn: $LIB (prebuilt package of this project, patch series $(sed -n 's/^series=//p' "$REC" | cut -c1-12))"
            elif [ -f "$REC" ]; then
                warn "dzn: $LIB is a prebuilt package of another patch series than this checkout's; run ./install.sh to replace it"
            else
                ok "dzn: $LIB (built from source)"
                # a tree that was patched by build_dzn.sh lists its patches
                if [ -s "$MESA_SRC/.aegnux-patches-applied" ] && ! grep -q '0027-dzn-give-every-push-constant' "$MESA_SRC/.aegnux-patches-applied"; then
                    warn "dzn was built without patch 27 (the push constants of all dispatches of a command list share one slot): Roto Brush propagation and Content-Aware Fill hang the GPU; run ./install.sh to update it (or rebuild with scripts/build_dzn.sh in a fresh Mesa tree)"
                fi
                if [ -s "$MESA_SRC/.aegnux-patches-applied" ] && ! grep -q '0028-dzn-' "$MESA_SRC/.aegnux-patches-applied"; then
                    warn "dzn was built without patch 28 (workgroup barriers make every group shared access an atomic): After Effects 26 closes when Roto Brush starts on an NVIDIA GPU; run ./install.sh to update it (or rebuild with scripts/build_dzn.sh in a fresh Mesa tree)"
                fi
            fi
            # Patch 21 names its memfd "dzn-timeline-semaphore"; the string is in the library.
            if grep -aq 'dzn-timeline-semaphore' "$LIB"; then
                ok "dzn has patch 21 (shared timeline semaphores)"
            else
                warn "dzn lacks patch 21 (shared timeline semaphores): After Effects crashes when the viewer shows an Advanced 3D comp; run ./install.sh to update it (or rebuild with scripts/build_dzn.sh)"
            fi
            MESA_LIBS=$(aegnux_mesa_libs_missing | tr '\n' ' ')
            if [ -n "$MESA_LIBS" ]; then
                fail "libraries of dzn are missing: $MESA_LIBS"
                echo "          $(aegnux_pkg_hint $MESA_LIBS)"
            fi
        else
            fail "$ICD points to a missing library: $LIB"
        fi
        API=$(sed -n 's/.*"api_version": *"\([^"]*\)".*/\1/p' "$ICD")
        case "$API" in
            1.3.*|1.4.*|1.[5-9].*) ok "dzn ICD api_version: $API" ;;
            "") warn "dzn ICD has no api_version (run ./install.sh, or rebuild with scripts/build_dzn.sh)" ;;
            *) warn "dzn ICD api_version is $API, but dzn reports 1.3 (patch 04); run ./install.sh, or rebuild with scripts/build_dzn.sh" ;;
        esac
    else
        fail "dzn ICD missing: $ICD (run ./install.sh, or scripts/build_dzn.sh; or set DZN_PREFIX)"
    fi
    for l in "$AEGNUX_D3D12_LIBDIR/libd3d12.so" "$AEGNUX_D3D12_LIBDIR/libdxcore.so"; do
        if [ -e "$l" ]; then ok "$l"; else fail "$l missing (Direct3D 12 runtime of the GPU driver)"; fi
    done
elif have vulkaninfo; then
    DEVS=$(timeout -k 1 5 vulkaninfo --summary 2>/dev/null | sed -n 's/^[[:space:]]*deviceName[[:space:]]*=[[:space:]]*//p')
    if [ -z "$DEVS" ]; then
        if [ ! -d /dev/dri ] && [ ! -e /dev/nvidiactl ] && ! is_d3d12_host; then
            fail "No GPU device nodes are visible to this session. Vulkan cannot access the GPU."
        else
            fail "No Vulkan device found. Check GPU permissions and the Vulkan driver."
        fi
    else
        printf '%s\n' "$DEVS" | while IFS= read -r d; do ok "Vulkan device: $d"; done
        if ! printf '%s\n' "$DEVS" | grep -qiv 'llvmpipe\|lavapipe\|swiftshader'; then
            warn "only software Vulkan devices; install the Vulkan driver for your GPU"
        fi
    fi
else
    warn "vulkaninfo not installed, Vulkan devices not listed ($(aegnux_pkg_hint vulkan-tools))"
fi

if ! is_d3d12_host; then
    echo "OpenGL (host driver)"
    if have glxinfo; then
        GLR=$(timeout -k 1 5 glxinfo 2>/dev/null | sed -n 's/^OpenGL renderer string: //p' | head -n 1)
        case "$GLR" in
            *llvmpipe*|*softpipe*) warn "OpenGL renderer is software ($GLR): Wine's panel drawing falls back to the CPU; install the Mesa DRI driver for your GPU" ;;
            "") warn "no OpenGL renderer reported by glxinfo" ;;
            *) ok "OpenGL renderer: $GLR" ;;
        esac
    else
        warn "glxinfo not installed, the OpenGL renderer is not listed ($(aegnux_pkg_hint mesa-utils))"
    fi
fi

echo "OpenCL (AMD)"
if [ "$(aegnux_host_gpu_vendor)" != AMD ]; then
    ok "host GPU is not AMD: the OpenCL route does not apply"
elif [ "${AEGNUX_OPENCL:-1}" = 0 ]; then
    warn "AEGNUX_OPENCL=0 (or --no-opencl was given): After Effects renders in software on this AMD GPU; remove it from $AEGNUX_CONFIG to use OpenCL"
elif ROCM_ICD=$(aegnux_rocm_opencl_icd); then
    ok "ROCm OpenCL ICD: $ROCM_ICD (Wine's opencl.dll thunks to it; aegnux_env pins it with OCL_ICD_VENDORS)"
    if [ -f "$AE_DIR/opencl.dll" ]; then
        ok "OpenCL shim: $AE_DIR/opencl.dll (the D3D11 interop queries GPUFoundation needs for Advanced 3D)"
    else
        warn "OpenCL shim missing ($AE_DIR/opencl.dll): build it with scripts/build_opencl_shim.sh or re-run ./install.sh; without it Advanced 3D stays Classic 3D"
    fi
    DEVS=$(aegnux_opencl_device_name)
    if [ -n "$DEVS" ]; then
        printf '%s\n' "$DEVS" | while IFS= read -r d; do ok "OpenCL device: $d"; done
    else
        warn "clinfo reports no OpenCL device (is the ICD readable, and is a user in the render/video group?)"
    fi
    if [ "${AEGNUX_OPENCL:-0}" != 1 ]; then
        warn "AEGNUX_OPENCL is not written to $AEGNUX_CONFIG: run ./install.sh so scripts/launch_ae.sh pins the ICD for After Effects"
    fi
elif aegnux_amd_opencl; then
    warn "only Mesa's Rusticl OpenCL ICD is installed: After Effects rejects its platform vendor (Mesa/X.org) in GPUSniffer, so AE renders in software. Install the ROCm ICD instead: $(aegnux_pkg_hint amd-opencl)"
else
    warn "no AMD OpenCL ICD installed: After Effects renders in software on this AMD GPU. Install it with: $(aegnux_pkg_hint amd-opencl)"
fi

echo "Wine runtime libraries"
MISSING_LIBS=$(aegnux_wine_libs_missing | tr '\n' ' ')
if [ -z "$MISSING_LIBS" ]; then
    ok "every library the Wine runner loads at run time is installed"
else
    for s in $MISSING_LIBS; do
        case "$s" in
            libXcomposite.so.1) fail "$s missing: OpenGL child windows stay black, so After Effects' Composition panel shows nothing" ;;
            libX11.so.6|libXext.so.6|libXrender.so.1|libXi.so.6|libXrandr.so.2|libXfixes.so.3) fail "$s missing: Wine's X11 driver loses input, drawing or display handling" ;;
            libxkbcommon.so.0|libxkbregistry.so.0) fail "$s missing: Wine's X11 driver cannot read the keyboard layout" ;;
            libfreetype.so.6) fail "$s missing: Wine cannot draw text" ;;
            libEGL.so.1|libGL.so.1) fail "$s missing: Wine has no OpenGL (the Composition panel and Advanced 3D need it)" ;;
            libpulse.so.0) warn "$s missing: Wine's PulseAudio/PipeWire driver cannot load, so After Effects plays no sound" ;;
            *) warn "$s missing: a smaller Wine feature is off (cursors, multi-monitor, font lookup, TLS or gamma)" ;;
        esac
    done
    echo "          $(aegnux_pkg_hint $MISSING_LIBS)"
fi

echo "Audio"
# Wine's audio drivers: winepulse.so (libpulse.so.0, talks to PulseAudio or PipeWire) and winealsa.so
# (libasound.so.2). RAM preview works without any audio device, and with a sound server that works. The RDP
# sink of the Direct3D 12 route's sound server (/mnt/wslg/PulseServer) suspends after 5 idle seconds and does not resume a
# stream that was created corked, which is After Effects' audio stream: its audio thread hangs, a stopped
# preview takes a second longer, and the next preview does not start (docs/troubleshooting.md). A silent stream
# played by scripts/sound_keepalive.sh keeps that sink awake; launch_ae.sh starts it.
PLAN=$(aegnux_audio_plan)
case "$PLAN" in
    keepalive)
        ok "audio: the sound output is an RDP sink (the Direct3D 12 route's sound server); launch_ae.sh plays a silent stream (scripts/sound_keepalive.sh) so it stays awake, and RAM preview and sound work"
        ;;
    nodevice)
        if [ "${AEGNUX_AUDIO_DEVICES:-1}" = 0 ]; then
            ok "audio: AEGNUX_AUDIO_DEVICES=0, After Effects is told there is no audio device (no sound; RAM preview works)"
        else
            warn "audio: the sound output is an RDP sink (the Direct3D 12 route's sound server) and neither pacat nor python3 is installed to play the silent stream that keeps it awake: After Effects is told there is no audio device (no sound; RAM preview works). $(aegnux_pkg_hint python3 pulseaudio-utils) gives it sound"
        fi
        ;;
    null)
        if "$HERE/null_audio.sh" --check > /dev/null 2>&1; then
            ok "audio: the silent output of scripts/null_audio.sh (a PulseAudio server of its own)"
        else
            warn "AEGNUX_NULL_AUDIO=1 but the silent output is not running: launch_ae.sh starts it, or run scripts/null_audio.sh ($(aegnux_pkg_hint pulseaudio pulseaudio-utils))"
        fi
        ;;
    *)
        if SND=$(aegnux_sound_found); then
            ok "audio: $SND"
        else
            ok "audio: no sound server and no ALSA card; After Effects plays no sound, RAM preview works without it"
        fi
        if [ "${AEGNUX_SOUND_KEEPALIVE:-auto}" = 0 ] && [ "${PULSE_SERVER:-}" = "unix:/mnt/wslg/PulseServer" ] && [ -S /mnt/wslg/PulseServer ]; then
            warn "AEGNUX_SOUND_KEEPALIVE=0 with the sound server of the Direct3D 12 route: RAM preview breaks after the first stop (docs/troubleshooting.md)"
        fi
        ;;
esac

if is_d3d12_host; then
    echo "OpenGL"
    if [ "${AEGNUX_SYSTEM_GL:-0}" = 1 ]; then
        ok "AEGNUX_SYSTEM_GL=1: the distribution's OpenGL is used"
    elif [ -f "$AEGNUX_GL_PREFIX/lib/libEGL.so.1" ]; then
        if [ -f "$AEGNUX_GL_PREFIX/.nuxfx-prebuilt" ]; then GLHOW="prebuilt package of this project"; else GLHOW="built from source"; fi
        ok "Mesa 25.2.8 EGL and d3d12 driver: $AEGNUX_GL_PREFIX ($GLHOW; first in LD_LIBRARY_PATH for Wine)"
    else
        # The distribution's Mesa version is in the file name of its libgallium.
        DMESA=$(for f in /usr/lib/x86_64-linux-gnu/libgallium-*.so /usr/lib64/libgallium-*.so /usr/lib/libgallium-*.so; do
                    [ -e "$f" ] && basename "$f" | sed -n 's/^libgallium-\([0-9][0-9]*\.[0-9][0-9]*\(\.[0-9][0-9]*\)\{0,1\}\).*\.so$/\1/p'
                done | head -n 1)
        case "${DMESA:-}" in
            25.*) ok "OpenGL: the distribution's Mesa $DMESA (the version tested is 25.2.8); scripts/build_gl.sh would give every distribution the same one" ;;
            "") warn "no private OpenGL stack at $AEGNUX_GL_PREFIX and the distribution's Mesa version is unknown; run scripts/build_gl.sh" ;;
            *) warn "OpenGL: the distribution's Mesa $DMESA is not the tested version (25.2.8): with Mesa 26 After Effects' Composition panel stayed empty. Run scripts/build_gl.sh" ;;
        esac
    fi
    GL=""
    for d in /usr/lib/x86_64-linux-gnu/dri /usr/lib64/dri /usr/lib/dri; do
        if [ -e "$d/d3d12_dri.so" ]; then GL="$d/d3d12_dri.so"; break; fi
    done
    if [ -n "$GL" ]; then ok "the distribution's Mesa D3D12 GL driver: $GL"; elif [ ! -f "$AEGNUX_GL_PREFIX/lib/libEGL.so.1" ]; then warn "Mesa's d3d12_dri.so not found: AE's OpenGL display will use llvmpipe (slow); install your distribution's Mesa DRI drivers or run scripts/build_gl.sh"; fi
    if [ "${AEGNUX_REP_MOVSB:-0}" = 1 ]; then
        warn "AEGNUX_REP_MOVSB=1: glibc's memcpy keeps using rep movsb, which copies at about 45 MB/s into the d3d12 upload buffers; RAM preview plays at about a fifth of real time"
    else
        ok "glibc's memcpy is kept off rep movsb for Wine (GLIBC_TUNABLES, set by aegnux_env in common.sh)"
    fi
fi

echo "Direct3D DLLs in the prefix"
SYS32="$WINEPREFIX/drive_c/windows/system32"
for dll in dxgi.dll d3d11.dll d3d12.dll d3d12core.dll; do
    f="$SYS32/$dll"
    if [ ! -f "$f" ]; then fail "$dll missing (install DXVK and vkd3d-proton into the prefix)"; continue; fi
    if grep -aq "Wine builtin DLL" "$f"; then warn "$dll is Wine's builtin; DXVK / vkd3d-proton expected"; continue; fi
    SUM=$(sha256sum "$f" | cut -c1-64)
    if printf '%s\n' "$TESTED_DLLS" | grep -qx "$dll $SUM"; then
        ok "$dll: tested build"
    else
        warn "$dll: untested build (sha256 ${SUM:0:16}...); tested with DXVK 3.0.1 and vkd3d-proton 3.0.1"
    fi
done

echo "GPU"
# The GPUs Wine shows to After Effects (it lists them in the prefix registry at its first start with a display).
GPUS=$(aegnux_wine_gpus)
if [ -z "$GPUS" ]; then
    ok "Wine has not listed a GPU yet (it does at its first start with a display)"
else
    while IFS=$'\t' read -r ven name; do
        case "$ven" in
            1414) warn "GPU: $name, a software adapter: the host gives this route no GPU (its GPU driver is missing or too old), so everything runs on the CPU" ;;
            *) ok "Wine registry GPU: $name ($(aegnux_gpu_vendor_name "$ven"))" ;;
        esac
    done <<< "$GPUS"
fi

echo "CUDA and the Composition panel"
CUDA_LIB=""
for l in "$AEGNUX_D3D12_LIBDIR/libcuda.so.1" $(ldconfig -p 2>/dev/null | sed -n 's/.*libcuda\.so\.1 .*=> //p'); do
    if [ -e "$l" ]; then CUDA_LIB=$l; break; fi
done
# What After Effects renders with on a host without CUDA (AMD and Intel GPUs). On an AMD GPU
# with the ROCm OpenCL ICD, AE's OpenCL backend is the acceleration route (measured with
# GPUSniffer and tests/run_ae_effects_test.sh on an RX 6700 XT); Advanced 3D needs CUDA either way.
if aegnux_amd_opencl_enabled && aegnux_rocm_opencl_icd > /dev/null && [ -f "$AE_DIR/opencl.dll" ]; then
    NO_CUDA_RENDER="Advanced 3D and GPU effects work on this AMD GPU in OPENCL mode through the OpenCL shim; DIRECTX mode dies after the first few renders of a session and is not needed (technical-note 18)"
elif aegnux_amd_opencl_enabled && aegnux_rocm_opencl_icd > /dev/null; then
    NO_CUDA_RENDER="Advanced 3D stays Classic 3D without the OpenCL shim (scripts/build_opencl_shim.sh); AE renders in software"
else
    NO_CUDA_RENDER="AE renders in software (Mercury Software Only); Advanced 3D is unavailable"
fi
if [ -z "$CUDA_LIB" ]; then
    ok "no CUDA on this host (CUDA needs an NVIDIA GPU and its driver): $NO_CUDA_RENDER"
elif [ "${AEGNUX_DISABLE_CUDA:-0}" = 1 ]; then
    ok "CUDA hidden from AE: nvcuda and nvcuvid are disabled, and launch_ae.sh sets DZN_DEBUG=nocudauuid so dzn does not query CUDA. $NO_CUDA_RENDER"
elif [ -e "$SYS32/nvcuda.dll" ]; then
    probe="$AEGNUX_HOME/lib/nuxfx-launch"
    if [ -x "$probe" ]; then
        if gpu=$(timeout -k 1 4 "$probe" --gpu 2>&1); then
            ok "CUDA driver and Wine bridge detected ($CUDA_LIB). $gpu"
        else
            warn "CUDA bridge installed, but the driver probe failed (status $?). $gpu"
        fi
    else
        warn "CUDA libraries installed, device access unverified. Run scripts/build_launch.sh."
    fi
    if [ "${AEGNUX_DIRECTX_DISPLAY:-0}" = 1 ]; then
        warn "AEGNUX_DIRECTX_DISPLAY=1: the Composition panel stays empty while CUDA is in use"
    else
        APPLIED=0
        while IFS= read -r dir; do
            if grep -q "^DS\.DisableDirectXDisplay$(printf '\t')true" "$dir/Debug Database.txt" 2>/dev/null; then
                ok "DirectX display disabled for AE ${dir##*/} (needed for the Composition panel)"
                APPLIED=1
            fi
        done < <(aegnux_ae_pref_dirs)
        if [ "$APPLIED" = 0 ]; then warn "display settings not applied yet (launch_ae.sh or scripts/ae_prefs.sh applies them)"; fi
    fi
else
    warn "the host has CUDA ($CUDA_LIB) but the prefix has no CUDA bridge (nvcuda.dll): $NO_CUDA_RENDER. Run ./install.sh to add it"
fi

echo "Test tools (tests/)"
MISSING=""
have xdotool || MISSING="$MISSING xdotool"
have xwininfo || MISSING="$MISSING x11-utils"
have x86_64-w64-mingw32-gcc || MISSING="$MISSING mingw-gcc"
if [ -n "$MISSING" ]; then warn "missing:$MISSING ($(aegnux_pkg_hint $MISSING))"; else ok "xdotool, xwininfo, mingw-w64 gcc"; fi
if have Xvfb; then
    ok "Xvfb (tests run on a private display)"
else
    warn "Xvfb not installed: AE tests run on your desktop ($(aegnux_pkg_hint xvfb))"
fi
if aegnux_have_vulkan_headers && have glslangValidator; then
    ok "Vulkan headers and glslangValidator (the tests that build a Vulkan program)"
else
    warn "the Vulkan tests (push descriptors, descriptor features, robustness, transform feedback, semaphores, GPUSniffer) need the Vulkan headers and glslangValidator ($(aegnux_pkg_hint libvulkan-dev glslangValidator))"
fi

if [ "${1:-}" = --build ]; then
    echo "Build tools (build_dzn.sh)"
    MISSING=$(aegnux_build_missing)
    if [ -n "$MISSING" ]; then
        fail "the dzn build is missing:"
        printf '%s\n' "$MISSING" | sed 's/^/          /'
        echo "          $(aegnux_pkg_hint gcc gcc-c++ git pkg-config ninja python3-mako)"
        echo "          $(aegnux_mesa_dev_hint)"
    else
        ok "meson $(meson --version), ninja, cc, pkg-config, git, python3 and the Mesa libraries"
    fi
    if [ -f "$MESA_SRC/meson.build" ]; then ok "Mesa source: $MESA_SRC"; else warn "no Mesa source at $MESA_SRC: set MESA_TARBALL to mesa-25.2.8.tar.xz"; fi
    if ! is_d3d12_host; then warn "dzn needs Direct3D 12 (/dev/dxg); hosts with a native GPU driver do not need build_dzn.sh"; fi
fi

echo
echo "$FAILS failure(s), $WARNS warning(s)"
[ "$FAILS" -eq 0 ]