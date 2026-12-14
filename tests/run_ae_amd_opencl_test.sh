#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# AMD route check (RX 6700 XT, Mesa RADV + ROCm OpenCL, measured): on an AMD GPU with the
# ROCm OpenCL ICD and the OpenCL shim built (scripts/build_opencl_shim.sh),
#   1. GPUSniffer must accept the ROCm OpenCL device,
#   2. the Advanced 3D (Calder) renderer must stay selected and extrude text (the text
#      scene of tests/run_ae_advanced3d_scene_test.sh, parsed for its "feature text OK"
#      line - that test's own verdict expects CUDA and is not used directly),
#   3. effects must render in the DirectX GPU mode (first five of
#      tests/run_ae_effects_test.sh; at least the first three must report DIRECTX ok).
# Deliberately not required: effects rendering in the OpenCL mode itself. After Effects'
# OpenCL kernels ship as precompiled binaries for the Windows AMD driver (.clz containers
# in PTX/CL) which ROCm rejects, so OPENCL passes produce no frames on Linux (measured);
# project mode OPENCL is still what the Calder gate needs, and the same effects render in
# DIRECTX mode through vkd3d-proton. Skips (exit 0) on a non-AMD host.
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
S="$HERE/../scripts"
. "$S/common.sh"

if [ "$(aegnux_host_gpu_vendor)" != AMD ]; then
    echo "SKIP: host GPU is not AMD ($(aegnux_host_gpu_vendor || echo unknown)); this test is the AMD route"
    exit 0
fi
if [ "${AEGNUX_OPENCL:-1}" = 0 ]; then
    echo "FAIL: AEGNUX_OPENCL=0 disables the route this test checks (unset it, or drop --no-opencl from the install)"
    exit 1
fi
if ! ROCM_ICD=$(aegnux_rocm_opencl_icd); then
    if aegnux_amd_opencl; then
        echo "FAIL: only Mesa's Rusticl OpenCL ICD is installed; After Effects rejects its platform vendor. Install the ROCm ICD: $(aegnux_pkg_hint amd-opencl)"
    else
        echo "FAIL: no AMD OpenCL ICD installed. Install it with: $(aegnux_pkg_hint amd-opencl)"
    fi
    exit 1
fi
echo "ROCm OpenCL ICD: $ROCM_ICD"
aegnux_opencl_device_name | while IFS= read -r d; do echo "OpenCL device: $d"; done
if [ ! -f "$AE_DIR/opencl.dll" ]; then
    echo "FAIL: OpenCL shim missing ($AE_DIR/opencl.dll). Build it with scripts/build_opencl_shim.sh (needs x86_64-w64-mingw32-gcc: $(aegnux_pkg_hint mingw-gcc)) or re-run ./install.sh"
    exit 1
fi
echo "OpenCL shim: $AE_DIR/opencl.dll"

echo "== GPUSniffer"
"$S/gpu_sniffer_test.sh" || true
if grep -aq "OpenCL system device count: 0" "$AEGNUX_TEST_DIR/gpusniffer.txt" 2>/dev/null \
   || ! grep -aq "No capability restrictions detected - adding device to list" "$AEGNUX_TEST_DIR/gpusniffer.txt" 2>/dev/null; then
    echo "FAIL: GPUSniffer accepted no OpenCL device (see $AEGNUX_TEST_DIR/gpusniffer.txt)"
    exit 1
fi
echo "GPUSniffer accepted an OpenCL device"

# Warm-up: one short OPENCL session so the persisted project GPU type is OPENCL (the
# Calder gate reads the display device for the current renderer; a session left in
# DIRECTX or SOFTWARE mode makes the scene test start in that mode and fall back to
# Classic 3D). The frames are expected to fail (see the header); only the mode matters.
echo "== warm-up: leaving the persisted GPU mode at OPENCL"
AEGNUX_FX_GPU=OPENCL AEGNUX_FX_LIMIT=1 AEGNUX_TEST_WAIT=240 "$HERE/run_ae_effects_test.sh" > /dev/null 2>&1 || true

echo "== Advanced 3D text scene (Calder must stay selected and extrude)"
SCENE_OUT=$(mktemp)
AEGNUX_DISABLE_CUDA=0 AEGNUX_A3D_SCENES=text "$HERE/run_ae_advanced3d_scene_test.sh" > "$SCENE_OUT" 2>&1 || true
grep -E "^text|^feature" "$SCENE_OUT" || true
if ! grep -qE "^feature text[[:space:]]+OK" "$SCENE_OUT"; then
    echo "FAIL: the Advanced 3D text scene did not pass (full output: $SCENE_OUT; pictures in $AEGNUX_TEST_DIR/advanced3d_scene)"
    exit 1
fi
echo "Advanced 3D (Calder) works on this AMD GPU"

echo "== effects in DIRECTX mode (first five)"
FX_OUT=$(mktemp)
AEGNUX_FX_GPU=DIRECTX AEGNUX_FX_LIMIT=5 AEGNUX_TEST_WAIT=300 "$HERE/run_ae_effects_test.sh" > "$FX_OUT" 2>&1 || true
tail -n 10 "$FX_OUT"
NOK=$(grep -c "DIRECTX ok" "$FX_OUT" || true)
if [ "$NOK" -lt 3 ]; then
    echo "FAIL: only $NOK of the first five effects rendered in DIRECTX mode (expected at least 3; full output: $FX_OUT)"
    exit 1
fi
echo "PASS: AMD route works on this host (GPUSniffer OpenCL, Advanced 3D Calder, DIRECTX effects $NOK/5)"
