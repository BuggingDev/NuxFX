#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 NuxFX contributors
# Builds the OpenCL.dll proxy (scripts/opencl_shim/opencl_shim.c) with MinGW and installs
# it into $AE_DIR. The proxy forwards every OpenCL entry point to Wine's builtin
# opencl.dll and implements the D3D11 interop device queries
# (clGetDeviceIDsFromD3D11KHR in the calling convention GPUFoundation uses) plus the
# extension-string spoof the Calder hardware gate needs before it ever asks. Without the
# proxy an AMD host gets Classic 3D only; with it GPUSniffer and AfterFXLib both see a
# working OpenCL device with a D3D11 adapter, and Advanced 3D opens (measured on an
# RX 6700 XT; see docs/technical-note.md section 18).
set -u
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
. "$HERE/common.sh"

CC=${AEGNUX_SHIM_CC:-x86_64-w64-mingw32-gcc}
if ! command -v "$CC" > /dev/null 2>&1; then
    echo "FAIL: $CC not found ($(aegnux_pkg_hint mingw-gcc)); install it and re-run, or build the shim by hand:"
    echo "  $CC -O1 -shared -static-libgcc -I$HERE/opencl_shim -o $AE_DIR/opencl.dll $HERE/opencl_shim/opencl_shim.c"
    exit 1
fi
mkdir -p "$AE_DIR"
if "$CC" -O1 -shared -static-libgcc -I"$HERE/opencl_shim" -o "$AE_DIR/opencl.dll" "$HERE/opencl_shim/opencl_shim.c"; then
    echo "ok: OpenCL shim built: $AE_DIR/opencl.dll"
else
    echo "FAIL: building the OpenCL shim failed"
    exit 1
fi
