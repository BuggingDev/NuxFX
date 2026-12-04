#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Third-party plugin check: proves that After Effects loads .aex plugins and that their effects can
# be applied and rendered. Starting After Effects with a temporary startup script that reads
# app.effects, keeps every effect whose match name is not Adobe's ("ADBE ..."), applies it to an
# adjustment layer over a small test pattern and renders frame 0 of its comp. The script reports in
# the names of the comps of a project it saves (scripts may not write files):
#   PLCOUNT_<n>                 number of third-party effects After Effects listed
#   PL<nn>_app<0|1>_<status>_<match name>_<display name>
#                               one comp per tried effect; status is ok, nof (no frame), err<msg>,
#                               nofx (addProperty failed) or skip
#   PLGROUPS_<name>_<count>_... effects per first word of the match name (the plugin family)
#   PLDONE                      the script reached its end
# The shell also watches the windows: After Effects' box "The following plugins have failed to
# load" fails the test even when the rest works, because that is the compatibility signal.
#
# Plugins are taken from AEGNUX_TEST_PLUGIN_DIR (colon-separated folders of .aex files, or folders
# that contain them). With AEGNUX_TEST_PLUGIN_INSTALL=1 the folders are copied into the prefix's
# MediaCore folder first. Without it they must already be there. When AEGNUX_TEST_PLUGIN_DIR is not
# set, the prefix's MediaCore folder is used.
#
# Passes when After Effects stayed up to the end, at least one third-party effect was applied and
# rendered a frame, and no plugin-failure box appeared. Skips (exit 0) when there is no .aex file to
# test. Other knobs: AEGNUX_TEST_PLUGIN_FILTER (case-insensitive regex on match/display name or
# category), AEGNUX_TEST_PLUGIN_LIMIT (effects to render, default 20), AEGNUX_TEST_WAIT (seconds,
# default 420), AEGNUX_TEST_DELAY (seconds before the script runs, default 30), AEGNUX_TEST_XVFB
# (1 = private display, default), AEGNUX_TEST_DIR (frames and screenshots), AEGNUX_TEST_LOGDIR
# (keeps the Wine output). Same prerequisites and Xvfb handling as tests/run_ae_viewer_test.sh. The
# startup script is placed in "$AE_DIR/Scripts/Startup" and removed afterwards. Any running After
# Effects of this prefix is stopped.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
S="$HERE/../scripts"
. "$S/common.sh"
WAIT="${AEGNUX_TEST_WAIT:-420}"
LIMIT="${AEGNUX_TEST_PLUGIN_LIMIT:-20}"
FILTER="${AEGNUX_TEST_PLUGIN_FILTER:-}"
PLUG_DEST="$WINEPREFIX/drive_c/Program Files/Adobe/Common/Plug-ins/7.0/MediaCore"

for t in xdotool xwininfo python3 gcc; do
    if ! command -v "$t" > /dev/null; then
        echo "FAIL: $t not installed ($(aegnux_pkg_hint xdotool x11-utils python3 gcc libx11-dev))"
        exit 1
    fi
done

# Plugin sources: the environment, or the prefix's own MediaCore folder.
PLUG_SRC=()
if [ -n "${AEGNUX_TEST_PLUGIN_DIR:-}" ]; then
    IFS=: read -r -a PLUG_SRC <<< "$AEGNUX_TEST_PLUGIN_DIR"
else
    PLUG_SRC=("$PLUG_DEST")
fi
HAVE_AEX=0
for d in "${PLUG_SRC[@]}"; do
    [ -d "$d" ] || continue
    if [ -n "$(find "$d" -maxdepth 3 -iname '*.aex' -print -quit 2> /dev/null)" ]; then HAVE_AEX=1; fi
done
if [ "$HAVE_AEX" = 0 ]; then
    echo "SKIP: no .aex plugin found in ${PLUG_SRC[*]} (set AEGNUX_TEST_PLUGIN_DIR)"
    exit 0
fi

WORK=$(mktemp -d) || exit 1
gcc -O1 -o "$WORK/xcap" "$S/tools/xcap.c" -lX11 || exit 1

XVFB_PID=""
if [ "${AEGNUX_TEST_XVFB:-1}" = 1 ] && command -v Xvfb > /dev/null; then
    N=99
    while [ -e "/tmp/.X$N-lock" ] || grep -q "@/tmp/.X11-unix/X$N\$" /proc/net/unix 2> /dev/null; do N=$((N - 1)); done
    Xvfb ":$N" -screen 0 1920x1080x24 -nolisten tcp > /dev/null 2>&1 &
    XVFB_PID=$!
    export DISPLAY=":$N"
    for _ in $(seq 1 50); do xwininfo -root > /dev/null 2>&1 && break; sleep 0.2; done
    xwininfo -root > /dev/null 2>&1 || { echo "FAIL: Xvfb did not start on $DISPLAY"; kill "$XVFB_PID" 2> /dev/null; exit 1; }
else
    echo "note: using DISPLAY=${DISPLAY:-}; do not touch the After Effects window during the test"
fi
[ -n "$XVFB_PID" ] && unset WAYLAND_DISPLAY

U=$(aegnux_win_user)
USERDIR="$WINEPREFIX/drive_c/users/$U"
JSX="$USERDIR/aegnux_plugins_test.jsx"
PROJECT="$USERDIR/aegnux_pl_result.aep"
PROJECT1="$USERDIR/aegnux_pl_pass1.aep"
PLDIR="$AEGNUX_TEST_DIR/plugins"
STARTUP="$AE_DIR/Scripts/Startup/zz_aegnux_plugins_test.jsx"
FAILED_DIALOG=0
PLUGIN_ERROR=0
cleanup() {
    if [ -n "${AEGNUX_TEST_LOGDIR:-}" ]; then
        mkdir -p "$AEGNUX_TEST_LOGDIR"
        head -c 50000000 "$WORK/err.log" > "$AEGNUX_TEST_LOGDIR/plugins_err.log" 2> /dev/null
        cp "$WORK/out.log" "$AEGNUX_TEST_LOGDIR/" 2> /dev/null
    fi
    rm -f "$STARTUP" "$JSX" "$PROJECT" "$PROJECT1" "$USERDIR"/aegnux_pl_*.png
    "$S/stop_ae.sh" > /dev/null 2>&1
    if [ -n "$XVFB_PID" ]; then kill "$XVFB_PID" 2> /dev/null; fi
    rm -rf "$WORK"
}
trap cleanup EXIT
rm -f "$PROJECT" "$PROJECT1" "$USERDIR"/aegnux_pl_*.png
rm -rf "$PLDIR"

# The plugins the test should see: copy the chosen folders in, or check that the prefix has some.
mkdir -p "$PLUG_DEST"
if [ "${AEGNUX_TEST_PLUGIN_INSTALL:-0}" = 1 ]; then
    for d in "${PLUG_SRC[@]}"; do
        [ -d "$d" ] || continue
        echo "installing plugins from $d"
        cp -rn "$d/." "$PLUG_DEST/" 2> /dev/null || cp -r "$d/." "$PLUG_DEST/"
    done
fi
if [ -z "$(find "$PLUG_DEST" -maxdepth 3 -iname '*.aex' -print -quit 2> /dev/null)" ]; then
    echo "FAIL: no .aex plugin in $PLUG_DEST (run again with AEGNUX_TEST_PLUGIN_INSTALL=1)"
    exit 1
fi

cat > "$JSX" << EOF
var U = "$U";
var LIMIT = $LIMIT;
var FILTER = "$(printf '%s' "$FILTER" | sed 's/[\\"]/./g')";
EOF
cat >> "$JSX" << 'EOF'
var outDir = "C:/users/" + U + "/";
var project = new File(outDir + "aegnux_pl_result.aep");
var project1 = new File(outDir + "aegnux_pl_pass1.aep");
function alnum(s) { return String(s).replace(/[^A-Za-z0-9]/g, ""); }
function clip(s, n) { s = alnum(s); return s.length > n ? s.substring(0, n) : s; }
function pad2(i) { return (i < 10 ? "0" : "") + i; }
function save(file) { try { app.project.save(file); } catch (e) { } }
function purge() { try { app.purge(PurgeTarget.ALL_CACHES); } catch (e) { } }

// Collect the effects that are not Adobe's. Adobe's match names start with "ADBE".
var effects = [], groups = {}, groupOrder = [];
var filter = null;
if (FILTER !== "") { try { filter = new RegExp(FILTER, "i"); } catch (e) { filter = null; } }
try {
    for (var ei = 0; ei < app.effects.length; ei++) {
        var mn = String(app.effects[ei].matchName);
        var dn = String(app.effects[ei].displayName);
        var cat = "";
        try { cat = String(app.effects[ei].category); } catch (e) { }
        if (/^ADBE\b/i.test(mn)) { continue; }
        if (filter !== null && !filter.test(mn + " " + dn + " " + cat)) { continue; }
        effects.push([mn, dn, cat]);
        var g = mn.split(/[ .]/)[0];
        if (g === "") { g = "other"; }
        if (groups[g] === undefined) { groups[g] = 0; groupOrder.push(g); }
        groups[g]++;
    }
} catch (e) { }
app.project.items.addComp("PLCOUNT_" + effects.length, 480, 270, 1.0, 1, 30);
var gs = "";
for (var gi = 0; gi < groupOrder.length; gi++) {
    var gname = groupOrder[gi];
    gs += "_" + clip(gname, 18) + "_" + groups[gname];
}
try { app.project.items.addComp("PLGROUPS" + clip(gs, 180), 32, 18, 1.0, 1, 30); } catch (e) { }

// The test pattern: a gradient and a red box; the effects go on an adjustment layer over it.
function buildPattern(comp) {
    var grad = comp.layers.addSolid([0.5, 0.5, 0.5], "pattern", 480, 270, 1.0);
    try { grad.property("ADBE Effect Parade").addProperty("ADBE Ramp"); } catch (e) { }
    var red = comp.layers.addSolid([1, 0, 0], "red box", 160, 90, 1.0);
    red.property("ADBE Transform Group").property("ADBE Position").setValue([150, 135]);
    var adj = comp.layers.addSolid([0.5, 0.5, 0.5], "effect layer", 480, 270, 1.0);
    adj.adjustmentLayer = true;
    return adj;
}
// One non-default value for the first slider, so effects that are neutral by default still render.
function nudge(fx) {
    try {
        for (var pi = 1; pi <= fx.numProperties; pi++) {
            var p = fx.property(pi);
            try {
                if (p.propertyValueType === PropertyValueType.OneD && p.maxValue > p.minValue) {
                    var lo = p.minValue, hi = p.maxValue, v = p.value;
                    p.setValue(v < (lo + hi) / 2 ? lo + 0.75 * (hi - lo) : lo + 0.25 * (hi - lo));
                    return;
                }
            } catch (e) { }
        }
    } catch (e) { }
}
function renderTo(comp, fileName) {
    var f = new File(outDir + fileName);
    purge();
    try { comp.saveFrameToPng(0, f); } catch (e) { return "err" + clip(e, 24); }
    for (var w = 0; w < 40 && !f.exists; w++) { $.sleep(250); }
    return f.exists ? "ok" : "nof";
}

var n = (LIMIT > 0 && LIMIT < effects.length) ? LIMIT : effects.length;
var comps = [];
for (var i = 0; i < n; i++) {
    var mn = effects[i][0], dn = effects[i][1];
    var status = "nofx";
    try {
        var comp = app.project.items.addComp("pl " + pad2(i), 480, 270, 1.0, 1, 30);
        var adj = buildPattern(comp);
        var fx = null;
        try { fx = adj.property("ADBE Effect Parade").addProperty(mn); } catch (e) { fx = null; }
        if (fx !== null && fx !== undefined) {
            nudge(fx);
            status = renderTo(comp, "aegnux_pl_" + pad2(i) + ".png");
        }
        comps[i] = comp;
    } catch (e) { status = "err" + clip(e, 24); }
    var nm = "PL" + pad2(i) + "_app" + (status === "nofx" ? "0" : "1") + "_" + status + "_" + clip(mn, 40) + "_" + clip(dn, 30);
    try { if (comps[i] !== undefined && comps[i] !== null) { comps[i].name = nm; } } catch (e) { }
    if (i % 5 === 4) { save(project1); }
}
save(project1);
save(project);
app.project.items.addComp("PLDONE", 480, 270, 1.0, 1, 30);
save(project);
EOF

# An error in the test script (a syntax error stops all of it, and After Effects reports nothing on its own) becomes a
# comp "PLERR_<line>_<message>" of the saved project.
printf 'app.scheduleTask("try { $.evalFile(new File(\x27C:/users/%s/aegnux_plugins_test.jsx\x27)); } catch (e) { app.project.items.addComp(\x27PLERR_\x27 + e.line + \x27_\x27 + String(e).replace(/[^A-Za-z0-9]/g, \x27\x27).substring(0, 80), 32, 18, 1.0, 1, 30); app.project.save(new File(\x27C:/users/%s/aegnux_pl_result.aep\x27)); }", %s, false);\n' "$U" "$U" "$(( ${AEGNUX_TEST_DELAY:-30} * 1000 ))" > "$STARTUP"

cat > "$WORK/ppm2png.py" << 'PY'
import struct, sys, zlib
data = open(sys.argv[1], 'rb').read()
fields, pos = [], 0
while len(fields) < 4:
    while data[pos:pos + 1].isspace():
        pos += 1
    start = pos
    while not data[pos:pos + 1].isspace():
        pos += 1
    fields.append(data[start:pos])
pos += 1
w, h = int(fields[1]), int(fields[2])
stride = w * 3
pix = data[pos:pos + stride * h]
raw = b''.join(b'\x00' + pix[y * stride:(y + 1) * stride] for y in range(h))
def chunk(kind, body):
    return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body) & 0xffffffff)
png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b'')
open(sys.argv[2], 'wb').write(png)
PY

shot() {
    local TARGET
    TARGET=$(xwininfo -root | awk '/Window id:/{print $4}')
    if [ -n "$TARGET" ] && "$WORK/xcap" "$TARGET" "$WORK/screen.ppm" > /dev/null 2>&1; then
        python3 -I "$WORK/ppm2png.py" "$WORK/screen.ppm" "$1" 2> /dev/null
    fi
}

mkdir -p "$AEGNUX_TEST_DIR"
"$S/stop_ae.sh" > /dev/null 2>&1
"$S/clear_crash_state.sh" > /dev/null
AEGNUX_COACHMARKS=0 AEGNUX_SCRIPT_FILE_ACCESS=1 "$S/ae_prefs.sh" > /dev/null
aegnux_env
cd "$AE_DIR" || exit 1
timeout $((WAIT + 30)) wine AfterFX.exe > "$WORK/out.log" 2> "$WORK/err.log" < /dev/null &
disown $!

T=0
CRASHED=0
mkdir -p "$PLDIR"
: > "$AEGNUX_TEST_DIR/plugins_windows.log"
while [ "$T" -lt "$WAIT" ]; do
    sleep 5
    T=$((T + 5))
    if [ -s "$PROJECT" ] && grep -aqE 'PLDONE|PLERR_' "$PROJECT" 2> /dev/null; then break; fi
    if [ -z "$(aegnux_prefix_pids 'AfterFX.exe')" ]; then
        echo "After Effects is not running at ${T}s (crash or exit before the end)"
        CRASHED=1
        break
    fi
    for X in $(xdotool search --onlyvisible --class afterfx 2> /dev/null); do
        G=$(xwininfo -id "$X" 2> /dev/null | awk '/Width:/{w=$2} /Height:/{h=$2} END{print w "x" h}')
        NM=$(xdotool getwindowname "$X" 2> /dev/null)
        case "$NM" in
            *[Pp]lugin*[Ff]ailed*|*[Pp]lug-in*[Ff]ailed*|*failed*to*load*)
                FAILED_DIALOG=1
                echo "t=${T}s: plugin failure box [$NM]" >> "$AEGNUX_TEST_DIR/plugins_windows.log"
                shot "$AEGNUX_TEST_DIR/plugins_failed_t${T}.png"
                xdotool key --window "$X" Return 2> /dev/null ;;
            # A plugin's own message box (a licence reminder, a missing file): report it and let the
            # start continue. A box that keeps the whole start blocked would look like a crash.
            *[Pp]lug*[Ee]rror*|*[Ee]rror*[Pp]lug*)
                PLUGIN_ERROR=1
                echo "t=${T}s: plugin message box [$NM]" >> "$AEGNUX_TEST_DIR/plugins_windows.log"
                xdotool key --window "$X" Return 2> /dev/null ;;
            *[Ee]rror*)
                echo "t=${T}s: message box [$NM]" >> "$AEGNUX_TEST_DIR/plugins_windows.log"
                xdotool key --window "$X" Return 2> /dev/null ;;
        esac
        if [ $((T % 30)) -eq 0 ]; then echo "t=${T}s: window $X $G [$NM]" >> "$AEGNUX_TEST_DIR/plugins_windows.log"; fi
        case "$G" in
            # 430x211 and 440x230: "Advanced 3D is not supported" (After Effects 24 and 26/27, without CUDA)
            430x211|440x230|494x200|494x111|494x141)
                xdotool key --window "$X" Return 2> /dev/null ;;
        esac
    done
    for X in $(xdotool search --onlyvisible --name "System Compatibility Report" 2> /dev/null); do
        xdotool mousemove --window "$X" 437 481 click 1 2> /dev/null
    done
    if [ $((T % 60)) -eq 0 ]; then shot "$AEGNUX_TEST_DIR/plugins_screen_t${T}.png"; fi
done
sleep 3
shot "$AEGNUX_TEST_DIR/plugins_screen_final.png"

cp "$USERDIR"/aegnux_pl_*.png "$PLDIR/" 2> /dev/null
SRC="$PROJECT"
DONE=0
if [ -s "$PROJECT" ] && grep -aq 'PLDONE' "$PROJECT" 2> /dev/null; then
    DONE=1
elif ! { [ -s "$PROJECT" ] && grep -aq 'PLERR_' "$PROJECT" 2> /dev/null; }; then
    SRC="$PROJECT1"
fi
if [ ! -s "$SRC" ]; then
    echo "FAIL: no plugin results (After Effects did not save a project; screen: $AEGNUX_TEST_DIR/plugins_screen_final.png)"
    exit 1
fi
[ "$DONE" -eq 1 ] || echo "note: the run did not finish; the results are from the pass-1 project"

python3 -I - "$SRC" "$PLDIR" "$DONE" "$CRASHED" "$FAILED_DIALOG" "$PLUGIN_ERROR" "$AEGNUX_TEST_DIR/plugins_windows.log" << 'PY'
import os, re, sys

src, pldir, done, crashed, failed, plugerr, wlog = (sys.argv[1], sys.argv[2], sys.argv[3] == '1',
    sys.argv[4] == '1', sys.argv[5] == '1', sys.argv[6] == '1', sys.argv[7])
if plugerr:
    print('note: a plugin opened a message box during the start; see ' + wlog)
data = open(src, 'rb').read()
for e in sorted(set(re.findall(rb'PLERR_([A-Za-z0-9_]*)', data))):
    print('FAIL: the test script stopped with an error (line_message): ' + e.decode('ascii', 'replace'))
    sys.exit(1)
count = re.findall(rb'PLCOUNT_(\d+)', data)
count = int(count[-1]) if count else 0
groups = re.findall(rb'PLGROUPS_?([A-Za-z0-9_]*)', data)
rows = re.findall(rb'PL(\d\d)_app([01])_([A-Za-z0-9]+)_([A-Za-z0-9]*)_([A-Za-z0-9]*)', data)
rows = sorted(set(rows))
rendered = [r for r in rows if r[2] == b'ok']
applied = [r for r in rows if r[1] == b'1']
print('third-party effects listed by After Effects: %d' % count)
if groups:
    print('plugin families: ' + groups[-1].decode('ascii', 'replace').strip('_'))
if rows:
    print('%-4s %-6s %-8s %s' % ('#', 'apply', 'status', 'effect'))
    for r in rows:
        print('%-4s %-6s %-8s %s' % (r[0].decode(), 'yes' if r[1] == b'1' else 'no', r[2].decode(), r[3].decode() + ' / ' + r[4].decode()))
frames = len([f for f in os.listdir(pldir) if f.endswith('.png')]) if os.path.isdir(pldir) else 0
print('rendered frames kept in %s: %d' % (pldir, frames))

fail = []
if crashed:
    fail.append('After Effects crashed or exited before the end')
if not done:
    fail.append('the startup script did not finish')
if count == 0:
    fail.append('After Effects listed no third-party effect (a plugin did not load)')
if not rendered:
    fail.append('no third-party effect rendered a frame')
if failed:
    fail.append('After Effects showed its "plugins have failed to load" box')
if fail:
    print('FAIL: ' + '; '.join(fail))
    sys.exit(1)
print('PASS: %d of %d third-party effects applied, %d rendered frames' % (len(applied), len(rows), frames))
PY
