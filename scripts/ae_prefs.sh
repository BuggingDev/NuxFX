#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Applies the After Effects preferences this setup needs, in every AE preferences
# folder of the prefix and in the folder of the installed version (so the first
# start is covered too). Idempotent; launch_ae.sh runs it before each start.
#
# DS.DisableDirectXDisplay = true (Debug Database.txt)
#   When CUDA is available, AE shows frames in the Composition panel through its
#   DirectX display, which passes images between CUDA and Direct3D 12. Wine's CUDA
#   bridge cannot share resources with vkd3d-proton, so that display never presents
#   and the panel stays empty. With this setting AE uses its non-DirectX display.
#   AEGNUX_DIRECTX_DISPLAY=1 does not set it, and sets it back to false where an earlier start wrote it
#   (the panel is then empty while CUDA is in use).
# GF.ForceDirectXCompute = 1 (Debug Database.txt), only on the AMD OpenCL route
#   (aegnux_amd_opencl_enabled in common.sh): After Effects 2024 offers its DirectX GPU mode
#   on an AMD host only with this flag. AEGNUX_FORCE_DIRECTX_COMPUTE=0 leaves it at the -1
#   default. See the lines that set it, below.
# DSEnableOpenGL = false (Debug Database.txt) and show_issues_at_startup = false (SCRPriorState.json), After Effects 26
#   and newer only: the reasons are at the lines that set them, below. After Effects 27 keeps DSEnableOpenGL = true and
#   gets AEDisplay.ForceCompleteHardwareBlitPipeFailure = true instead.
# "Pref_SCRIPTING_FILE_NETWORK_SECURITY" = "1" (Prefs.txt, "Main Pref Section v2"), only with AEGNUX_SCRIPT_FILE_ACCESS=1
#   "Allow Scripts to Write Files and Access Network". The tests that read their result back from a
#   startup script (text, effects) need it; it is off by default, as in After Effects.
# "Show Welcome Screen" = 00 (Adobe After Effects <version> Prefs.txt)
#   The HTML Home screen renders as an empty panel that covers the workspace.
#   AEGNUX_HIDE_HOME_SCREEN=0 leaves the setting alone.
# MyriadPro-Regular.otf in the prefix's Fonts folder, from After Effects' own pdfl/Fonts
#   (below): the default font of new text layers. AEGNUX_DEFAULT_FONT=0 leaves the prefix alone.
# dvaaudiodevice.ForceNoDevices = true (Debug Database.txt), only when the audio plan is "nodevice" (an RDP
#   sink (the sound server of the Direct3D 12 route) and no pacat to play the silent stream, or AEGNUX_AUDIO_DEVICES=0; see
#   aegnux_audio_plan in common.sh): After Effects is told there is no audio device, so it opens no stream
#   that could hang, and plays no sound. Set back to false whenever the plan is another one.
# "Audio Hardware IO Settings" (Prefs-indep-general.txt), only when the audio plan is "host": 60 ms of latency in
#   place of After Effects' default of 200 ms (scripts/ae_audio.py). A preview that is stopped went on sounding for
#   240 ms, now 90 ms. 60 ms played 80 s without a break with the processor busy; 30 ms (65 ms) broke up now and then.
#   AEGNUX_AUDIO_LATENCY=MS sets another latency, 0 leaves the setting alone.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$HERE/common.sh"

TAB=$(printf '\t')

# HKCU\Software\Wine\Drivers Graphics = x11 | wayland
#   On a Wayland desktop WAYLAND_DISPLAY is set, and this Wine build then picks its Wayland
#   driver on its own. Everything here was verified with the X11 driver (XWayland on a
#   Wayland desktop), so the prefix is told to use it whenever an X display exists. Wine's own
#   Wayland driver is used when there is no X display, or with AEGNUX_WAYLAND=1
#   (aegnux_wine_driver in common.sh).
DRIVER=$(aegnux_wine_driver)
if ! aegnux_shared && [ -f "$WINEPREFIX/user.reg" ] && ! grep -aq "^\"Graphics\"=\"$DRIVER\"" "$WINEPREFIX/user.reg" \
   && [ -x "$WINE_BIN_DIR/wine" ]; then
    (
        aegnux_env
        wine reg add 'HKCU\Software\Wine\Drivers' /v Graphics /d "$DRIVER" /f > /dev/null 2>&1
        timeout 30 "$WINE_BIN_DIR/wineserver" -w > /dev/null 2>&1
    )
    echo "Wine graphics driver set to $DRIVER"
fi

# Myriad Pro in the prefix's Fonts folder
#   After Effects gives a new text layer the default font MyriadPro-Regular. When Wine does not have
#   it, After Effects takes a font from its list by rules of its own, and with many fonts installed
#   (the Noto families that most desktops have) that was NotoSansSignWriting, which has no Latin
#   letters: every new text layer, 2D or 3D, looked empty. After Effects ships Myriad Pro in
#   pdfl/Fonts; copying that file into the prefix makes it the default again. It is Adobe's own file
#   from your installation, copied inside your own prefix. AEGNUX_DEFAULT_FONT=0 leaves the prefix alone.
FONT_SRC="$AE_DIR/pdfl/Fonts/MyriadPro-Regular.otf"
FONT_DST="$WINEPREFIX/drive_c/windows/Fonts"
if [ "${AEGNUX_DEFAULT_FONT:-1}" != 0 ] && [ -f "$FONT_SRC" ] && [ -d "$WINEPREFIX/drive_c/windows" ] \
   && [ ! -f "$FONT_DST/MyriadPro-Regular.otf" ]; then
    mkdir -p "$FONT_DST" && cp "$FONT_SRC" "$FONT_DST/MyriadPro-Regular.otf" \
        && echo "Myriad Pro copied into the Wine fonts folder (After Effects' default text font)"
fi

# set_db_pref FILE KEY VALUE DEFAULT: sets the value column and keeps the line ending.
write_db_pref() {
    local file=$1 key=$2 value=$3 default=$4 pat
    pat=${key//./\\.}
    if [ -f "$file" ] && grep -q "^$pat$TAB" "$file"; then
        sed -i "s/^\($pat$TAB\)[^$TAB]*/\1$value/" "$file"
    else
        # AE replaces a Debug Database that has no AEDebugDatabaseVersion line with its own
        # defaults when it starts, so a first start would lose the flag. With the version line
        # AE keeps the file.
        if [ ! -f "$file" ]; then printf 'AEDebugDatabaseVersion\t2\t\r\r\n' > "$file"; fi
        printf '%s\t%s\t%s\r\r\n' "$key" "$value" "$default" >> "$file"
    fi
}

# Collect the desired values once. A native match skips the entire group
# without modifying the timestamps of Adobe's preference files.
native="$AEGNUX_HOME/lib/nuxfx-launch"
current() {
    [ "${AEGNUX_NATIVE_LAUNCH:-1}" = 1 ] && [ -x "$native" ] &&
        "$native" --prefs-current "$@" 2>/dev/null
}
set_db_pref() {
    db_rules+=("${5:-db}" "$2" "$3")
    defaults+=("$4")
}
apply_db() {
    local file=$1 i pat
    current "$file" "${db_rules[@]}" && return
    for ((i=0; i<${#db_rules[@]}; i+=3)); do
        pat=${db_rules[i+1]//./\\.}
        if [ "${db_rules[i]}" = optional ] &&
           ! grep -q "^$pat$TAB" "$file" 2>/dev/null; then continue; fi
        write_db_pref "$file" "${db_rules[i+1]}" "${db_rules[i+2]}" "${defaults[i/3]}"
    done
}

# set_pref FILE SECTION KEY VALUE: sets KEY = VALUE inside ["SECTION"] of an AE preferences file
# (aegnux_set_pref in common.sh).
set_pref() { pref_rules+=("[\"$2\"]" "$3" "$4"); }
apply_prefs() {
    local file=$1 i section
    [ "${#pref_rules[@]}" = 0 ] && return
    current "$file" "${pref_rules[@]}" && return
    for ((i=0; i<${#pref_rules[@]}; i+=3)); do
        section=${pref_rules[i]}
        aegnux_set_pref "$file" "${section:2:-2}" "${pref_rules[i+1]}" "${pref_rules[i+2]}"
    done
}

if [ "${AEGNUX_FORCE_ENGLISH:-0}" = 1 ]; then
    marker=$(aegnux_english_marker)
    if [ -d "${marker%/*}" ] && [ ! -e "$marker" ] && [ ! -L "$marker" ]; then
        (umask 077; set -C; : > "$marker") || echo "Cannot create $marker" >&2
    fi
fi
ROAMING=$(aegnux_ae_roaming)
VERSION=$(aegnux_ae_version)
AE_MAJOR=${VERSION%%.*}
case "$AE_MAJOR" in ''|*[!0-9]*) AE_MAJOR=0 ;; esac
DIRS=$(aegnux_ae_pref_dirs)
if [ -n "$VERSION" ] && ! printf '%s\n' "$DIRS" | grep -qxF "$ROAMING/$VERSION"; then
    mkdir -p "$ROAMING/$VERSION"
    DIRS=$(printf '%s\n%s\n' "$DIRS" "$ROAMING/$VERSION")
fi

if [ "${AEGNUX_LAUNCH_AUDIO:-$(aegnux_audio_plan)}" = nodevice ]; then NO_DEVICES=true; else NO_DEVICES=false; fi

printf '%s\n' "$DIRS" | while IFS= read -r dir; do
    [ -n "$dir" ] || continue
    db_rules=()
    defaults=()
    # A prefix keeps the preferences folder of every version that ran in it (26.5, 27.0, ...); each gets the settings of
    # its own version, which is the folder's name.
    DIR_MAJOR=${dir##*/}
    DIR_MAJOR=${DIR_MAJOR%%.*}
    case "$DIR_MAJOR" in ''|*[!0-9]*) DIR_MAJOR=$AE_MAJOR ;; esac
    if [ "${AEGNUX_FORCE_ENGLISH:-0}" = 1 ] && [ "${dir##*/}" = "$VERSION" ]; then
        set_db_pref "$dir/Debug Database.txt" ApplicationLanguage en_US en_US
    fi
    if [ "${AEGNUX_DIRECTX_DISPLAY:-0}" != 1 ]; then
        set_db_pref "$dir/Debug Database.txt" DS.DisableDirectXDisplay true false
    else
        # an earlier start wrote the flag: switch it off again, otherwise the DirectX display stays disabled
        set_db_pref "$dir/Debug Database.txt" DS.DisableDirectXDisplay false false optional
    fi
    # GF.ForceDirectXCompute (AMD route only; AEGNUX_FORCE_DIRECTX_COMPUTE=0 opts out)
    #   On an AMD host After Effects 2024 offers its DirectX (D3D12 compute) GPU mode only
    #   with this flag: GPUSniffer finds the DirectX adapter either way, but
    #   availableGPUAccelTypes gains DIRECTX only with it (measured on an RX 6700 XT), and
    #   with it the GPU-accelerated effects render through vkd3d-proton. After Effects 26
    #   and 27 ignore the flag (their GPUSniffer prints Try DirectX: 0 regardless, see
    #   docs/technical-note.md section 17). Set back to the -1 default when the AMD OpenCL
    #   route is off.
    if aegnux_amd_opencl_enabled && [ "${AEGNUX_FORCE_DIRECTX_COMPUTE:-1}" != 0 ]; then
        set_db_pref "$dir/Debug Database.txt" GF.ForceDirectXCompute 1 -1
    else
        set_db_pref "$dir/Debug Database.txt" GF.ForceDirectXCompute -1 -1 optional
    fi
    if [ "$DIR_MAJOR" -ge 26 ]; then
        # DSEnableOpenGL = false (After Effects 26)
        #   With the DirectX display off, After Effects 26 draws the Composition, Layer and Footage panels through its
        #   OpenGL display surface, and under Wine that surface stays black. Without it the software display is used
        #   (the viewer says "Display Acceleration Disabled"; rendering with CUDA is not affected).
        #   AEGNUX_GL_DISPLAY=1 leaves the OpenGL display on.
        # After Effects 27 has no software display surface: with both display surfaces off it fails with "No valid
        #   Surface implementation found. DXEnabled:0, glEnabled:0" and shows "Crash in progress" on a black window.
        #   Its OpenGL surface draws the interface under Wine, and only the frames of the viewer panels stay black,
        #   so for 27 the surface stays on and AEDisplay.ForceCompleteHardwareBlitPipeFailure = true sends those
        #   frames through the software path (the viewer says "Display Acceleration Disabled", as in 26).
        #   AEGNUX_GL_DISPLAY=1 leaves the hardware path on.
        if [ "$DIR_MAJOR" -ge 27 ]; then
            set_db_pref "$dir/Debug Database.txt" DSEnableOpenGL true true
            if [ "${AEGNUX_GL_DISPLAY:-0}" != 1 ]; then
                set_db_pref "$dir/Debug Database.txt" AEDisplay.ForceCompleteHardwareBlitPipeFailure true false
            else
                set_db_pref "$dir/Debug Database.txt" AEDisplay.ForceCompleteHardwareBlitPipeFailure false false optional
            fi
        elif [ "${AEGNUX_GL_DISPLAY:-0}" != 1 ]; then
            set_db_pref "$dir/Debug Database.txt" DSEnableOpenGL false true
        else
            set_db_pref "$dir/Debug Database.txt" DSEnableOpenGL true true optional
        fi
        # show_issues_at_startup = false (SCRPriorState.json, After Effects 26)
        #   The "System Compatibility Report" opens at every start and waits for a click (it names the Windows version,
        #   which Wine reports as Windows 10). The state file of the report is what the box "Show System Compatibility
        #   Issues" of the Startup & Repair preferences writes. AEGNUX_SCR_AT_STARTUP=1 leaves it alone.
        if [ "${AEGNUX_SCR_AT_STARTUP:-0}" != 1 ]; then
            scr="$dir/SCRPriorState.json"
            if [ -f "$scr" ]; then
                if grep -q '"show_issues_at_startup"[[:space:]]*:[[:space:]]*false' "$scr"; then
                    :
                elif grep -q '"show_issues_at_startup"' "$scr"; then
                    sed -i 's/"show_issues_at_startup": *true/"show_issues_at_startup":false/' "$scr"
                else
                    sed -i 's/^{/{"show_issues_at_startup":false,/' "$scr"
                fi
            elif [ "${dir##*/}" = "$VERSION" ]; then
                printf '{"show_issues_at_startup":false}' > "$scr"
            fi
        fi
    fi
    audio_rule=optional
    if [ "$NO_DEVICES" = true ]; then audio_rule=db; fi
    set_db_pref "$dir/Debug Database.txt" dvaaudiodevice.ForceNoDevices "$NO_DEVICES" false "$audio_rule"
    apply_db "$dir/Debug Database.txt"
    # AE writes its preferences file when it quits normally. On a first start there is none,
    # the Home screen opens as an empty panel over the whole workspace, and AE looks hung.
    # A minimal file with the setting is read like any other.
    if [ -n "$VERSION" ] && [ "${dir##*/}" = "$VERSION" ] \
       && [ ! -f "$dir/Adobe After Effects $VERSION Prefs.txt" ]; then
        printf '# Text File Version 1.1\r\n# After Effects Preferences\r\n' > "$dir/Adobe After Effects $VERSION Prefs.txt"
    fi
    for prefs in "$dir"/Adobe\ After\ Effects\ *\ Prefs.txt; do
        [ -f "$prefs" ] || continue
        pref_rules=()
        if [ "${AEGNUX_HIDE_HOME_SCREEN:-1}" = 1 ]; then
            set_pref "$prefs" "General Section" "Show Welcome Screen" 00
        fi
        if [ "${AEGNUX_SCRIPT_FILE_ACCESS:-0}" = 1 ]; then
            set_pref "$prefs" "Main Pref Section v2" "Pref_SCRIPTING_FILE_NETWORK_SECURITY" '"1"'
        fi
        # The first-start tips pop up over the workspace; the tests switch them off.
        if [ "${AEGNUX_COACHMARKS:-1}" = 0 ]; then
            set_pref "$prefs" "Coachmarks Settings" "Enabled" 00
            set_pref "$prefs" "Coachmarks Seen By User" "Simple.Coachmarks.Enabled" 00
        fi
        case "${AEGNUX_CACHE_BEFORE_PLAYBACK:-}" in
            0|1) set_pref "$prefs" "Unified Preview Options Spacebar" "Cache Before Playback" "\"$AEGNUX_CACHE_BEFORE_PLAYBACK\"" ;;
        esac
        apply_prefs "$prefs"
    done
    if [ "${AEGNUX_LAUNCH_AUDIO:-$(aegnux_audio_plan)}" = host ] && command -v python3 > /dev/null 2>&1; then
        for prefs in "$dir"/Adobe\ After\ Effects\ *\ Prefs-indep-general.txt; do
            [ -f "$prefs" ] || continue
            case "${AEGNUX_AUDIO_LATENCY:-}" in
                0) ;;
                '' | *[!0-9]*) python3 -I "$HERE/ae_audio.py" "$prefs" 60 ;;
                *) python3 -I "$HERE/ae_audio.py" "$prefs" "$AEGNUX_AUDIO_LATENCY" force ;;
            esac
        done
    fi
    echo "AE preferences applied for ${dir##*/}"
done