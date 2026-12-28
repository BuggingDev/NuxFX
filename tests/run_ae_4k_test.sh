#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# 4K H.264 test in After Effects: imports a clip, builds a 3840x2160 20 fps comp, applies
# Sapphire S_Glow, Continuum BCC+Blur (BCC3Blur) and ADBE Gaussian Blur 2, renders six frames
# with saveFrameToPng and saves the project. Passes when After Effects stays up, imports the
# clip at 3840x2160, applies all three effects, renders six non-black PNGs (at least four with
# picture, since a clip can fade in from black) and no frame takes longer than the stall limit.
# The frames and the result text are kept in $AEGNUX_TEST_DIR/ae4k.
#
# Usage: tests/run_ae_4k_test.sh CLIP.mp4
# Env knobs: AEGNUX_TEST_WAIT (seconds, default 240), AEGNUX_XVFB (Xvfb binary when it is not
# in PATH), AEGNUX_TEST_XVFB (1 = private display, default), AEGNUX_TEST_DIR, AEGNUX_4K_MAX_MS
# (average frame limit, default 10000), AEGNUX_4K_STALL_MS (longest frame limit, default 30000).
# A Continuum update dialog, if it appears, is answered with "Don't Remind Me" through the
# X11 helper scripts/tools/xtool.c. Any running After Effects of this prefix is stopped.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
S="$HERE/../scripts"
. "$S/common.sh"
CLIP="${1:-}"
if [ -z "$CLIP" ] || [ ! -f "$CLIP" ]; then
    echo "usage: $0 CLIP.mp4"
    exit 2
fi
WAIT="${AEGNUX_TEST_WAIT:-240}"
MAX_MS="${AEGNUX_4K_MAX_MS:-10000}"
STALL_MS="${AEGNUX_4K_STALL_MS:-30000}"
XVBIN="${AEGNUX_XVFB:-$(command -v Xvfb || true)}"
for t in gcc; do
    if ! command -v "$t" > /dev/null; then
        echo "FAIL: $t not installed"
        exit 1
    fi
done
for h in X11/extensions/XTest.h; do
    if [ ! -f "/usr/include/$h" ]; then
        echo "FAIL: /usr/include/$h not installed (libxtst-dev)"
        exit 1
    fi
done
WORK=$(mktemp -d) || exit 1
if ! gcc -O1 -o "$WORK/xtool" "$S/tools/xtool.c" -lX11 -lXtst; then
    rm -rf "$WORK"
    exit 1
fi
XVFB_PID=""
if [ "${AEGNUX_TEST_XVFB:-1}" = 1 ]; then
    if [ -z "$XVBIN" ]; then
        echo "FAIL: Xvfb not found (set AEGNUX_XVFB)"
        rm -rf "$WORK"
        exit 1
    fi
    N=98
    while [ -e "/tmp/.X$N-lock" ] || grep -q "@/tmp/.X11-unix/X$N\$" /proc/net/unix 2> /dev/null; do N=$((N - 1)); done
    "$XVBIN" ":$N" -screen 0 1920x1080x24 -nolisten tcp > /dev/null 2>&1 &
    XVFB_PID=$!
    export DISPLAY=":$N"
    unset WAYLAND_DISPLAY
    for _ in $(seq 1 50); do "$WORK/xtool" list > /dev/null 2>&1 && break; sleep 0.2; done
    if ! "$WORK/xtool" list > /dev/null 2>&1; then
        echo "FAIL: Xvfb did not start on $DISPLAY"
        kill "$XVFB_PID" 2> /dev/null
        rm -rf "$WORK"
        exit 1
    fi
fi

U=$(aegnux_win_user)
USERDIR="$WINEPREFIX/drive_c/users/$U"
JSX="$USERDIR/aegnux_4k_test.jsx"
RESULT="$USERDIR/ae4k_result.txt"
OUT="$AEGNUX_TEST_DIR/ae4k"
cleanup() {
    rm -f "$JSX" "$RESULT" "$USERDIR/ae4k_result.aep" "$USERDIR/clip4k.mp4" "$USERDIR"/ae4k_f*.png
    "$S/stop_ae.sh" > /dev/null 2>&1
    if [ -n "$XVFB_PID" ]; then kill "$XVFB_PID" 2> /dev/null; fi
    rm -rf "$WORK"
}
trap cleanup EXIT
mkdir -p "$OUT"
"$S/stop_ae.sh" > /dev/null 2>&1
# Killed earlier sessions can leave Adobe helper processes that hold locks, and After Effects
# then starts with an empty-project dialog or waits on a critical section. Clear the server when
# no Premiere is running in the shared prefix.
if aegnux_shared && [ -z "$(aegnux_prefix_pids 'Adobe Premiere' | head -1)" ]; then
    "$WINE_BIN_DIR/wineserver" -k > /dev/null 2>&1 || true
    for _ in 1 2 3 4 5; do [ -z "$(aegnux_prefix_pids '[w]ineserver')" ] && break; sleep 1; done
fi
"$S/clear_crash_state.sh" > /dev/null 2>&1
cp "$CLIP" "$USERDIR/clip4k.mp4" || exit 1
rm -f "$RESULT" "$USERDIR/ae4k_result.aep" "$USERDIR"/ae4k_f*.png

cat > "$JSX" <<'JSX'
var U = "__WINUSER__";
var outDir = "C:/users/" + U + "/";
var logFile = new File(outDir + "ae4k_result.txt");
var lines = [];
function log(s) { lines.push(s); }
function flush() {
    try { logFile.open("w"); logFile.write(lines.join("\n") + "\n"); logFile.close(); } catch (e) { }
}
function pad(n) { return (n < 10 ? "0" : "") + n; }
try {
    log("start " + (new Date()).toString());
    flush();
    var proj = app.project;
    var clip = new File(outDir + "clip4k.mp4");
    var footage = proj.importFile(new ImportOptions(clip));
    log("imported=" + footage.width + "x" + footage.height + " dur=" + footage.duration + " fps=" + footage.frameRate);
    flush();
    var modeName = "unknown";
    try {
        var gkeys = ["CUDA", "DIRECTX", "SOFTWARE", "METAL", "OPENCL", "VULKAN", "NONE"];
        modeName = String(proj.gpuAccelType);
        for (var gi = 0; gi < gkeys.length; gi++) {
            if (typeof GpuAccelType !== "undefined" && typeof GpuAccelType[gkeys[gi]] !== "undefined" && proj.gpuAccelType == GpuAccelType[gkeys[gi]]) modeName = gkeys[gi];
        }
    } catch (e) { modeName = "err:" + e; }
    log("gpu=" + modeName);
    flush();
    var comp = proj.items.addComp("AE4K_Test", 3840, 2160, 1.0, 20, 20);
    var layer = comp.layers.add(footage);
    var parade = layer.property("ADBE Effect Parade");
    parade.addProperty("S_Glow");
    log("fx1=S_Glow");
    flush();
    parade.addProperty("BCC3Blur");
    log("fx2=BCC3Blur");
    flush();
    parade.addProperty("ADBE Gaussian Blur 2");
    log("fx3=ADBE Gaussian Blur 2");
    flush();
    try {
        var gauss = parade.property(3);
        gauss.property("Blurriness").setValue(25);
        log("set3=Blurriness=25");
    } catch (e) { log("set3_err=" + e); }
    flush();
    log("comp=" + comp.name + " layer=" + layer.name);
    flush();
    // saveFrameToPng takes SECONDS, not a frame index. 20 fps: frames 20..380 are 1..19 s.
    var fps = 20;
    var frames = [20, 60, 120, 200, 300, 380];
    var times = [];
    for (var k = 0; k < frames.length; k++) {
        var name = "ae4k_f" + pad(k) + ".png";
        var old = new File(outDir + name);
        if (old.exists) { old.remove(); }
        var f = new File(outDir + name);
        var sec = frames[k] / fps;
        var start = (new Date()).getTime();
        log("render_start frame=" + frames[k] + " t=" + sec);
        flush();
        var err = "";
        try { comp.saveFrameToPng(sec, f); } catch (e) { err = String(e); }
        var last = -1, stable = 0;
        while (stable < 5 && (new Date()).getTime() - start < 120000) {
            var check = new File(outDir + name);
            var len = check.exists ? check.length : -1;
            if (len > 0 && len === last) stable++; else stable = 0;
            last = len;
            $.sleep(100);
        }
        var ms = (new Date()).getTime() - start;
        times.push(ms);
        var fin = new File(outDir + name);
        log("frame=" + frames[k] + " ms=" + ms + " size=" + (fin.exists ? fin.length : 0) + (err ? " err=" + err : ""));
        flush();
    }
    log("times=" + times.join(","));
    var sum = 0, mx = 0;
    for (var t = 0; t < times.length; t++) { sum += times[t]; if (times[t] > mx) mx = times[t]; }
    log("avg_ms=" + Math.round(sum / times.length) + " max_ms=" + mx);
    try { proj.save(new File(outDir + "ae4k_result.aep")); log("saved=ae4k_result.aep"); } catch (e) { log("save_err=" + e); }
    flush();
    $.sleep(1000);
    try { app.quit(); } catch (e) { }
} catch (e) {
    log("JSERR_" + e.line + "_" + String(e));
    flush();
}
JSX
sed -i "s/__WINUSER__/$U/" "$JSX"

export AEGNUX_COACHMARKS=0 AEGNUX_SCRIPT_FILE_ACCESS=1
"$S/launch_ae.sh" "$WAIT" -r 'C:/users/'"$U"'/aegnux_4k_test.jsx' > "$WORK/launch.log" 2>&1 &
SECS=0
while [ "$SECS" -lt "$((WAIT + 15))" ]; do
    sleep 5
    SECS=$((SECS + 5))
    if grep -qE 'avg_ms=|JSERR_' "$RESULT" 2> /dev/null; then break; fi
    if ! aegnux_prefix_pids 'AfterFX[.]exe' | grep -q . && [ "$SECS" -gt 10 ]; then
        echo "note: After Effects exited at ${SECS}s"
        break
    fi
    # Continuum's update dialog: "Don't Remind Me" sits at +332,+173 in its 401x196 window.
    "$WORK/xtool" list 2> /dev/null | grep -q 'Boris FX Version Update' && {
        geom=$("$WORK/xtool" list 2> /dev/null | grep 'Boris FX Version Update' | head -1 | awk '{print $2}')
        x=$(printf '%s' "$geom" | sed -E 's/.*\+([0-9]+)\+([0-9]+)$/\1/')
        y=$(printf '%s' "$geom" | sed -E 's/.*\+([0-9]+)\+([0-9]+)$/\2/')
        "$WORK/xtool" click "$((x + 332))" "$((y + 173))" > /dev/null 2>&1 || true
    }
done
sleep 2
echo "=== After Effects 4K test, $(date +%T)"
cat "$RESULT" 2> /dev/null
cp "$RESULT" "$OUT/result.txt" 2> /dev/null
cp "$USERDIR/ae4k_result.aep" "$OUT/" 2> /dev/null
cp "$USERDIR"/ae4k_f*.png "$OUT/" 2> /dev/null
"$S/stop_ae.sh" > /dev/null 2>&1
[ -s "$RESULT" ] || { echo "=== last error lines"; tail -20 "$AEGNUX_LOG_DIR/LATEST/err.log" 2> /dev/null | cut -c1-200; }

FAIL=0
bad() { echo "FAIL: $*"; FAIL=1; }
grep -q '^imported=3840x2160' "$RESULT" 2> /dev/null || bad "clip did not import as 3840x2160"
grep -q '^fx1=S_Glow' "$RESULT" 2> /dev/null || bad "S_Glow not applied"
grep -q '^fx2=BCC3Blur' "$RESULT" 2> /dev/null || bad "Continuum Blur not applied"
grep -q '^fx3=ADBE Gaussian Blur 2' "$RESULT" 2> /dev/null || bad "Gaussian Blur 2 not applied"
grep -q '^JSERR_' "$RESULT" 2> /dev/null && bad "script error: $(grep '^JSERR_' "$RESULT" | head -1)"
n=0
for f in "$OUT"/ae4k_f*.png; do
    [ -f "$f" ] || continue
    n=$((n + 1))
    [ "$(stat -c %s "$f")" -gt 10000 ] || bad "frame $f is empty or tiny"
done
[ "$n" = 6 ] || bad "expected 6 rendered frames, found $n"
avg=$(sed -n 's/^avg_ms=\([0-9]*\).*/\1/p' "$RESULT" 2> /dev/null | head -1)
max=$(sed -n 's/.* max_ms=\([0-9]*\).*/\1/p' "$RESULT" 2> /dev/null | head -1)
if [ -n "$avg" ] && [ "$avg" -gt "$MAX_MS" ]; then bad "average frame time ${avg} ms is over ${MAX_MS} ms"; fi
if [ -n "$max" ] && [ "$max" -gt "$STALL_MS" ]; then bad "longest frame ${max} ms is over ${STALL_MS} ms"; fi
if command -v ffmpeg > /dev/null; then
    shown=0
    for f in "$OUT"/ae4k_f*.png; do
        [ -f "$f" ] || continue
        y=$(ffmpeg -hide_banner -i "$f" -vf "scale=320:180,signalstats,metadata=mode=print:file=-" -frames:v 1 -f null - 2> /dev/null |
            sed -n 's/^lavfi.signalstats.YAVG=\([0-9.]*\).*/\1/p' | head -1)
        echo "frame $(basename "$f"): YAVG=${y:-?}"
        if [ -n "$y" ] && awk -v v="$y" 'BEGIN { exit !(v > 20) }'; then shown=$((shown + 1)); fi
    done
    [ "$shown" -ge 4 ] || bad "fewer than four frames show picture (all black?)"
fi
if [ "$FAIL" = 0 ]; then
    echo "PASS: 4K import, 3 effects and 6 frame renders in After Effects (avg ${avg:-?} ms, max ${max:-?} ms)"
else
    exit 1
fi
