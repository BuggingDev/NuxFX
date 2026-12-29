# Technical note: After Effects 2024 under dzn (Dozen) on the Direct3D 12 route

Status date: 2026-10-18. Mesa 25.2.8 with the patches in `patches/`. Test host:
Ubuntu 24.04 on the Direct3D 12 route (`/dev/dxg`), NVIDIA GeForce RTX 4060 Ti 8 GB, Wine TkG 11.12
runner, After Effects 2024 (24.6.2.2), DXVK 3.0.1 as shipped with the aegnux prefix.

## 1. Symptom

AE starts, loads its plugins (Advanced3D.aex is loaded), runs the GPUSniffer
test and creates DXVK devices. Within 20 to 30 seconds of start, after a
D3D12 device is torn down, the next `vkCreateDevice` crashes:

```
0024:err:vulkan:vkCreateDevice Exception 0xc0000005 in Unix call.
malloc(): unsorted double linked list corrupted
```

The faulting instruction was in Mesa's `ralloc.c` (`unsafe_free`), inside
`libvulkan_dzn.so`: a child list pointed at freed memory.

## 2. How it was narrowed down

1. Heap validation (patch 01). `RALLOC_DEBUG_VALIDATE` quarantines freed blocks and
   records call stacks. The first report of a failing run was:

   ```
   RALLOC-VIOLATION: ralloc_free of a freed block (double free) ... size=72
     violation : dzn_meta_blits_finish <- dzn_device_destroy <- dzn_device_create
     allocated : _mesa_hash_table_create_u32_keys <- dzn_meta_init (dzn_meta_blits_init inlined)
     freed     : dzn_meta_blits_finish <- dzn_meta_init (error path)
   ```

   A failing run gave four such reports (two per failed device creation, for the
   hash tables `meta->fs` and `meta->contexts`).

2. Why meta init failed. `ID3D12Device1::CreateComputePipelineState` returned
   `0x887a0005` (`DXGI_ERROR_DEVICE_REMOVED`) for the first indirect draw meta
   shader. `ID3D12Device::GetDeviceRemovedReason` returned `0x887a0006`
   (`DXGI_ERROR_DEVICE_HUNG`) at the same time. The device had been lost, so the
   failure was a consequence of a GPU hang, not of the meta code itself.

3. What hung the GPU. Device-removed probes at each submission showed that the
   state changed between two submissions. The last command buffer submitted before
   the change contained one `vkCmdDrawIndexed` (6 indices, 1 instance). Its fragment
   shader (SPIR-V module f54a66e3, vertex shader 34ebe8dc) contains loops whose trip
   count is read from a uniform block (`cb0_buf`, set 2, binding 1, member 4).
   Before the fix, the same draw had no descriptor sets bound at all. Logs showed
   zero `vkCmdBindDescriptorSets` calls, and every set pointer at the draw was NULL.
   An unbound constant buffer gives an arbitrary loop count. This is inferred from
   the shader; the count itself was not read back. The GPU then timed out.

4. Why no descriptors were bound. Mesa's common runtime implements
   `vkCmdBindDescriptorSets` by calling the driver's `vkCmdBindDescriptorSets2KHR`
   (VK_KHR_maintenance6). dzn advertised maintenance6 but did not implement
   `vkCmdBindDescriptorSets2KHR` or `vkCmdPushConstants2KHR`. A missing entrypoint
   resolves to the runtime's no-op stub, so DXVK's v2 calls did nothing. Patch 06
   implements both as wrappers over the v1 functions. After the change, the same run
   logged 202 bind calls and no device loss.

5. Experiments that did not change the outcome or were rejected:
   - Disabling VK_KHR_push_descriptor did not avoid the hang (the push path is not the cause).
   - Disabling the maintenance6 advertisement stopped device creation altogether, so
     it is not a fix.
   - Skipping the one hanging command buffer (a development-only hook, not in the
     patches) avoided the hang and the crash. This confirmed that the hang leads
     to the crash, and that the crash path is the meta error path.
   - Other causes were ruled out before this analysis (a glsl refcount change alone,
     removing the zero-init pass, MALLOC_CHECK_, an LD_PRELOAD malloc guard, gdb
     breakpoints). They are not repeated here.

## 3. Fixes in the series

| Patch | Change | Why |
|---|---|---|
| 02 | Meta objects released exactly once | Double free on device creation failure |
| 03 | glsl singletons referenced for device lifetime | Meta blit NIR is compiled while recording commands |
| 06 | `vkCmdBindDescriptorSets2KHR`, `vkCmdPushConstants2KHR` | Silently dropped descriptor and push constant updates; the GPU hang |
| 16 | Workgroup memory zero-initialization | DXVK 3.x requires `shaderZeroInitializeWorkgroupMemory` |

Result with the full series and heap validation off, 150 s runs, `rc 124` (AE still
running at the timeout):

```
creating device: 4 or 5     (DXVK "Creating device" lines)
exception 0xc0000005: 0
malloc corruption: 0
device removed: 0
```

A device-creation failure test (a temporary hook forcing `dzn_meta_init` to fail,
removed afterwards) reported four double frees before patch 02 and none after it.

## 4. GPUSniffer checks

GPUSniffer.exe (AE Support Files) gates the Advanced 3D and GPU paths. Its DirectX
test failed on these items, now fixed by the series (result 529, pass):

- VK_EXT_transform_feedback missing (patch 09, stub only)
- VK_EXT_texel_buffer_alignment, single texel alignment (patch 10)
- VK_KHR_push_descriptor missing (patch 07)
- queue families with minImageTransferGranularity 0 are skipped by vkd3d-proton (patch 13)

DXVK 3.0.1 also refuses an adapter that lacks `inlineUniformBlock`, `nullDescriptor`
or `shaderZeroInitializeWorkgroupMemory` (log line "Device does not support required
feature"). Those bits are advertised (patches 15 and 16). `nullDescriptor` works;
`inlineUniformBlock` is advertised but not implemented (DXVK and vkd3d-proton never allocate one).

DXVK reads format features only through VkFormatProperties3 (core 1.3). Without
patch 14 every format reports zero features and render target creation fails.

## 5. Extensions and entrypoints added or completed

| Patch | Extensions / entrypoints | Implementation |
|---|---|---|
| 04 | apiVersion reported to the loader | Workaround, see the patch |
| 05 | VK_KHR_maintenance4, VK_KHR_maintenance5 | Real: memory requirements by create-info, subresource layouts, index buffer size |
| 06 | VK_KHR_maintenance6 | Real: v2 bind and push constant wrappers |
| 07 | VK_KHR_push_descriptor | Real: per-command-buffer descriptor pools |
| 08 | push constants up to 256 bytes | Real: root CBV upload |
| 09 | VK_EXT_transform_feedback | STUB: entrypoints exist and do nothing |
| 10 | VK_EXT_texel_buffer_alignment | Real (alignment reported) |
| 11 | VK_EXT_depth_clip_enable | Real for the pipeline state |
| 12 | VK_KHR_vulkan_memory_model | SPIR-V memory model accepted |
| 13 | minImageTransferGranularity | Reporting change |
| 14 | VkFormatProperties3 | Mirrors legacy masks |
| 15 | many feature bits | Mixed, see the patch (inline uniform blocks are not implemented) |
| 16 | shaderZeroInitializeWorkgroupMemory | Real: NIR pass |

## 6. Audit tool

`scripts/dzn_audit.c` checks every advertised device command with
`vkGetDeviceProcAddr`. It reports NULL entries and groups of non-alias commands that
share one pointer (how a stub group appears). It cannot identify a single
unimplemented command that resolves to the stub. Run `gpu_sniffer_test.sh` to
generate the list and run it. The list that `scripts/gen_cmds.py` makes puts
`vkCmdWriteBufferMarker2AMD` and `vkGetQueueCheckpointData2NV` under
`VK_KHR_synchronization2`; they come from AMD and NV extensions that dzn does not
advertise, so they show as NULL and are expected.

## 7. Advanced 3D

Correction: `Advanced3D.aex` (match name `ADBE Advanced 3d`) is the Classic 3D
renderer. The AE 24 Advanced 3D renderer is `Calder.aex` (`ADBE Calder`). The notes
that were here described Classic 3D. Current state: sections 11 and 12.

## 8. Debugging method used (not in the patches)

- Device removed probes at device creation and at each submission.
- Per-command logs: bind, draw, dispatch, copy, pipeline module hashes, plus
  per-process ids (several Wine processes write to one `err.log`).
- SPIR-V dumps of the hanging pipeline modules, disassembled with spirv-dis.
- A development-only command buffer skip hook used to confirm the cause.

All of this instrumentation was removed before the patch series was produced.

## 9. Operational notes

- A Wine server that is not stopped keeps rewriting `user.reg`. The stop script must
  set `WINEPREFIX` for `wineserver -k`, or the crash-state edits are undone.
- AE shows "Crash Repair Options" when the previous session stayed in AppState
  0x3e8 or when `AE.DebugShowPreviousCrashWarning` is true. `clear_crash_state.sh`
  handles both.
- `Creating device` lines come from DXVK, not from dzn.
## 10. Black D3D11 windows and the empty Composition panel

Two separate problems looked like one ("the panel does not draw"):

1. **dzn ignored the count-variant viewport/scissor dynamic states (patch 17).**
   DXVK's present blit uses VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT and
   vkCmdSetViewportWithCount. dzn treated such pipelines as static and never saw the
   runtime's dynamic viewport, so the blit drew nothing and every D3D11 swapchain
   window was black. Narrowed down with a Vulkan replica of DXVK's present: the
   replica stayed correct while matching shaders, specialization constants, push
   constants, descriptor heaps, update templates, blending, topology, image count and
   swapchain size one by one; switching to the WITH_COUNT dynamic states alone turned
   it black.
2. **AE's DirectX display needs CUDA and Direct3D 12 to share images.** After patch 17
   D3D11 windows were correct, but the Composition panel still stayed empty. AE created
   vkd3d-proton swapchains for its panels and never presented to them; the same
   happened on lavapipe, so it was not a driver bug. Hiding CUDA from AE, or keeping
   CUDA and setting `DS.DisableDirectXDisplay`, made the panel render. The CUDA bridge
   in the prefix cannot share resources with vkd3d-proton (`cuDeviceGetLuid` fails),
   so the DirectX display path never completes. `scripts/ae_prefs.sh` applies the
   setting before each start; `tests/run_ae_viewer_test.sh` checks the result.

Tools that made this tractable: tracing Wine's Vulkan thunks (+vulkan) to count
submits, acquires and presents per run; an A/B run on lavapipe; and running AE on a
private Xvfb display, because input on the desktop window and first-run tips changed
test results.

## 11. Advanced 3D (October 2026)

Method: a temporary startup script creates a comp with a red 3D solid rotated 40
degrees, sets the renderer and renders one frame through the render queue to a TIFF,
so the result does not depend on the Composition panel. Classic 3D gives the
expected rotated solid. Advanced 3D (`ADBE Calder`) gives a solid magenta frame.

1. Advanced 3D uses Direct3D 11 through DXVK, not Direct3D 12.
2. A D3D11 trace (apitrace's wrappers plus small forwarding DLLs for
   `D3D11CoreCreateDevice`, `D3D11On12CreateDevice` and
   `DXGIDeclareAdapterRemovalSupport`, which the wrappers do not export and DXVK's
   d3d10core needs) shows two D3D11 devices created at start and no D3D11 work after
   that.
3. AE's crash-reporter tags (written to the prefix's Temp folder) show how AE sees
   the GPUs: with the DirectX display off, "gpu-display OpenGL(AMD)" and
   "gpu-different-adapter true"; with the DirectX display on and DXGI reporting
   NVIDIA, "DirectX(NVIDIA)" and "false". Advanced 3D stayed magenta in both.
4. `cuDeviceGetLuid` failed because dzn's device UUID did not match the CUDA UUID;
   patch 18 fixes that. Forcing Direct3D 12 feature level 12_0, unhiding the NVIDIA
   vendor ID in DXGI, the display mode, the project GPU mode and lavapipe did not
   change the result.

## 12. Crash in the Advanced 3D viewer (October 2026)

Symptom: with a 1920x1080 Advanced 3D comp in the Composition panel, a click on the Draft 3D button
ended in "After Effects error: Crash in progress. Last logged message was: <828> <3D.Tiling> <5>
Tile size Y: 689" a few seconds later. The same comp rendered with `saveFrameToPng` never crashed.
The Wine log (`err+seh` on) had no exception line, the kernel log no OOM kill, and DXVK logged no
error. It reproduced on every click, with the stock driver and with the series up to patch 20.

1. The crash box is AE's own. Its crash reporter (Sentry breadcrumbs and event tags in
   `AppData/Local/Temp/Adobe/After Effects/24.0/SentryIO-db`) records the box on the display thread
   with a two-frame stack (`AfterFXLib.dll` and `kernelbase.dll`: the unhandled-exception filter).
   The event tags (`gpu-mem-overcommitted false`, `PanicSave true`) rule out a memory limit.
2. The process was still alive behind the box. `winedbg --command "info proc"` gave its pid;
   a script with `attach 0x<pid>`, `bt all` and `detach` printed the stack of every thread (the PE
   frames are unwound from the unwind tables, so no Adobe disassembly is involved). The thread that
   showed the box went: `ntdll` exception dispatch, `kernelbase` `RaiseException`, then four frames
   in `d3d11.dll`, then `videoframe.dll`, `AfterFXLib.dll`, `aedisplay.dll`. `d3d11.dll` is DXVK 3.0.1.
3. The frames of `d3d11.dll` were identified with `objdump -d -M intel` on the DLL (image base from
   `objdump -x`, return addresses from the stack, strings at rip-relative operands read from `.rdata`).
   The innermost frame loads `0x20474343` (the code of a MinGW C++ throw) and calls `RaiseException`,
   the next is `__cxa_throw`, the third allocates a 32-byte exception object, builds it from the string
   "Failed to import timeline semaphore" and throws it. Source of DXVK v3.0.1: that string is in
   `DxvkFence::DxvkFence` (`dxvk_fence.cpp`), reached from `D3D11Device::OpenSharedResource1`
   (`d3d11_device.cpp`), which creates the fence of a keyed mutex outside of its `try` block. AE's
   frames are MSVC code and do not catch a GCC exception, so the unhandled-exception filter ran.
4. Why the import fails. Wine's trace channels `+d3dkmt,+vulkan,+server` show, for the same call
   sequence in a 100-line D3D11 program (`tests/d3d11_shared_texture_test.c`), that Wine's `win32u`
   finds the shared object, gets a file descriptor for it (`get_handle_fd` succeeds) and then calls the
   host driver's `vkImportSemaphoreFdKHR`, which returns an error. A native Vulkan program
   (`tests/semaphore_share_test.c`) shows the same without Wine: export works, import returns
   `VK_ERROR_INVALID_EXTERNAL_HANDLE`, for a duplicate of the fd, for the fd itself and on the same
   device. A debug print in `dzn_sync_import_opaque_fd` showed `OpenSharedHandle` returning
   0x80070057 (E_INVALIDARG).
5. A raw Direct3D 12 program (the route's `libd3d12.so` and `libdxcore.so` through `dlopen`, DirectX-Headers)
   made the limit visible:

   | Object | CreateSharedHandle | OpenSharedHandle on another device |
   |---|---|---|
   | fence, `D3D12_FENCE_FLAG_SHARED` | ok | E_INVALIDARG (also on the same device, with a duplicate of the handle, with `SHARED_CROSS_ADAPTER`, as `ID3D12Fence1`) |
   | fence, `OpenSharedHandleByName` | ok | E_NOTIMPL |
   | committed texture, `D3D12_HEAP_FLAG_SHARED` | ok | ok |
   | heap, `D3D12_HEAP_FLAG_SHARED` | ok | ok |

   A native Vulkan program that exports the memory of an image on one device and imports it on another
   reads the pixels back correctly (also with `oldLayout` UNDEFINED), so dzn's memory sharing is fine.
6. What was rejected: dzn without `VK_KHR_external_semaphore_fd` and without `import_opaque_fd` and
   `export_opaque_fd` in its sync type: DXVK logs "Exporting semaphores of type 2 not supported by
   device" and then dies with "page fault on execute access to 0" in the keyed mutex path (a null
   function pointer). An import that succeeds without sharing would let the first `AcquireSync` wait
   forever, because it waits (without a timeout) for a fence value that the other device never
   signals. A DXVK 3.0.1 rebuilt with a `try`/`catch` around `createFence` returns E_FAIL from
   `OpenSharedResource1` and AE survives the click.
7. Fix (patch 21): the value of an exported or imported timeline semaphore lives in a memfd page, as
   described in the commit message of patch 21. DXVK only needs CPU signals and CPU waits for a keyed
   mutex. Patch 26 later made a CPU signal visible at once (a race in the export).

Result on the same machine and driver otherwise unchanged:

| Test | Without patch 21 | With patch 21 |
|---|---|---|
| `tests/run_semaphore_share_test.sh` | import returns -1000072003, FAIL | 17 checks pass |
| `tests/run_d3d11_shared_texture_test.sh`, plain | pass | pass |
| `tests/run_d3d11_shared_texture_test.sh`, keyed mutex | `terminate called after throwing an instance of 'dxvk::DxvkError'` | the second device reads (255, 128, 64, 255) |
| `tests/run_ae_advanced3d_viewer_test.sh` | error box after the first click | no box, the 3D text is on screen after both clicks |

Side findings of the same work:

- `CompItem.draft3d` and `app.executeCommand` do not take the path of the Draft 3D button (the
  menu command id is not found), so a script cannot reproduce the crash; the viewer test clicks.
- A first demo scene rendered as a dark gradient. The cause was the scene, not the renderer: a spot
  light aimed away from the text and `Casts Shadows` = 2 on the text. On the `Casts Shadows` menu of a
  layer, 2 is "Only": the layer is not drawn, only its shadow (1 and 3 draw it and cast). The shadow
  scene of `run_ae_advanced3d_scene_test.sh` used 2 and never drew its text; it uses 1 now.
- An earlier note said that shared D3D11 textures were not coherent between two devices. The test
  cleared the texture with `ClearRenderTargetView`, which DXVK keeps back until the image is used on
  the same device. With `UpdateSubresource`, a draw or a copy the second device reads the data.

## 13. Roto Brush propagation and Content-Aware Fill (October 2026)

Symptom: after a Roto Brush stroke the panel said "Roto Brush 3 initializing Adobe Sensei propagation
module" for ever. The Wine log had `vkd3d-proton: Device ... is lost (reason 0x887a0005,
"VK_ERROR_DEVICE_LOST")`, the host's Direct3D 12 runtime printed "D3D12: Removing Device.", and the
Windows event log held three `nvlddmkm` events (153) two seconds apart for every attempt: the GPU hung.
These features run ONNX Runtime's DirectML provider, the one workload of After Effects that uses
Direct3D 12 (through vkd3d-proton and dzn).

1. A run with only the stroke made no Direct3D 12 call at all; the work starts with the propagation or
   with Content-Aware Fill. DirectML records its operators in command lists of 80 dispatches and more.
2. A temporary trace in dzn (not in the series) gave a hash and a dump (SPIR-V, DXIL) of every compute
   pipeline, a line for every dispatch with its push constants, a marker that the GPU writes to system
   memory after every dispatch (`WriteBufferImmediate`, mode `MARKER_OUT`) and a thread that reports a
   queue whose fence has not moved for 1.2 s, with the last marker. It named dispatch 277: a ReduceMax over
   512 x 1024 half floats, the 39th dispatch of its command list. The same shader had run before, in
   another command list, with the same push constants except for one dword: the index of its descriptors.
3. A UAV barrier after every dispatch changed nothing and the descriptor entries of that index were
   valid when the list was submitted. dzn's push constants (patch 8) went into one upload slot per
   command buffer, and the root CBV that points at it is read when the command list executes, so every
   dispatch of a list ran with the push constants of the last one. The last dispatch of that list was
   an element-wise operator whose dword at the reduction's descriptor index is 0x50000000: the reduction
   indexed its descriptors 1.3 billion entries out of range and the GPU faulted.
4. Fix (patch 27): a new slot whenever `vkCmdPushConstants` changed the values.
   `tests/run_push_constants_test.sh` records 16 dispatches, each after its own push constants: 1 of 16
   wrote the right value before the patch, 16 of 16 after it.

Result: the propagation runs (15 frames in about a minute, 119 frames in about 7 minutes). The trace shows
no dispatch after DirectML's initialization (318 in all), so the propagation itself does not use the GPU.
Content-Aware Fill writes its 15 fill frames (a `Fills` folder next to the project) in
about a minute, and the composition shows the object removed. The Content-Aware Fill panel keeps the
text "Initializing FastMask2ImgEncoder" (the name of the first model it loads).

A trap for test scripts: the window keeps working after Freeze or Content-Aware Fill, but a script that
polls a file through `app.scheduleTask` stops getting answers (the modal progress of those commands ends the
task). A session that looks hung because of that answers a click on a menu; check the window, not the script.

## 14. After Effects 26: TIFF and Photoshop output, Vibrance, Brightness & Contrast (October 2026)

Symptom (26.5): the Render Queue stopped a TIFF or PSD sequence with "The Photoshop Library operation failed because of a
program error" (error code 14) and left a 0-byte file; Vibrance rendered a transparent frame (CUDA and software) and so did
Brightness & Contrast in software mode (CUDA mode was right). All of it is code of `AdobePIE.dll`, the Photoshop imaging
engine. The engine had made an image whose layer list was empty and then asked for layer 0. Nothing in the Wine log: no
`err` line, no missing function.

1. Not the cause (all tried on 26.5): Mercury Software Only, the DirectX and OpenGL display, a colour managed project,
   Windows 11 as the reported version.
2. The C++ runtime. `msvcp140.dll`, `vcruntime140.dll`, `vcruntime140_1.dll` and four more come with Wine as builtin
   copies. With Microsoft's copies of all eight next to `AfterFX.exe` (and `WINEDLLOVERRIDES=...=n,b`) a PSD sequence and
   a TIFF sequence were written (60 of 60 frames), Vibrance rendered and Brightness & Contrast in software mode gave the
   CUDA result (6, 163, 254 on the test gradient).
3. Narrowing down (PSD sequence, 60 frames): `msvcp140` alone gave 1 frame of 0 bytes, `vcruntime140` alone the same,
   `vcruntime140_1` alone 60 of 60 frames. `vcruntime140_1.dll` holds the 64-bit C++ exception handler of Visual C++ 14.3 and
   newer; the engine's code needs it to work as it does on Windows. No override is needed: a file with that name in the
   folder of `AfterFX.exe` is loaded before Wine's builtin.
4. winetricks' `vcrun2022` does not help: after it the prefix still has Wine's 99,805-byte `vcruntime140_1.dll` in `system32`.
5. Fix: `install.sh` (step "C++ exception handling") downloads Microsoft's Visual C++ 14.44 redistributable (the address and
   the SHA-256 are pinned), takes `vcruntime140_1.dll` out of its cabinet with `cabextract` (checks that file's SHA-256 too) and
   puts it next to `AfterFX.exe`. Only for After Effects 26 and newer; `scripts/doctor.sh` checks for it.
   Result: `tests/run_ae_features_test.sh` renders its TIFF sequence again (26 steps pass on 26.5).

## 15. After Effects 26: Roto Brush propagation and Content-Aware Fill (October 2026)

Symptom (26.5): after a Roto Brush stroke (Quick Selection tool, Object Matte effect) the matte of the stroke's frame was
right, but the panels did not follow the playhead, later frames did not render and the banner "Object Matte initializing
Adobe Sensei propagation module..." stayed. "Generate Fill Layer" of Content-Aware Fill seemed to start nothing.

1. Where the models are. A debugger break on `GetModelEvaluatorRef` of `dvamlprocessing.dll` showed what was asked for:
   "PPYOLO-20250505" at the stroke and "FastMask3ImgEncoder512-20241118" when a frame had to be propagated. A syscall
   trace showed After Effects looking for `C:\Program Files\Common Files\Adobe\After Effects\26.5\<module id>\ObjectMask\module\ONNX\v11`
   and `v17`, which were not in the prefix. The models of After Effects 26 (`fastmask3_*`, `domolite_ppyoloe`, `deeplasso`,
   `urm_ultimate`, `entity_seg`, 680 MB as `.mlem` files) are not in `Support Files\MLModels` but in that folder of the
   Windows installation. Without it the render thread waited for ever on a condition variable of `AeCompute.dll` (the
   futures of the model loader never resolved). `install.sh` copies the folder (step "Machine learning models").
2. A crash behind it. With the models in place After Effects closed half a minute after the start:
   `err:vulkan:vkCreateComputePipelines Exception 0xc0000005 in Unix call`. The fault is in `libnvwgf2umx.so`, the NVIDIA
   Direct3D 12 driver of the host, inside the pipeline creation that `dzn_compute_pipeline_create` asks for. A dump of the
   shaders vkd3d-proton compiles (`VKD3D_SHADER_DUMP_PATH`) held the last one: a DirectML kernel of 16 x 8 threads with 33
   `OpControlBarrier` of workgroup scope and memory semantics 24840 (AcquireRelease | WorkgroupMemory | MakeAvailable |
   MakeVisible: the Vulkan memory model). A small native program that creates a compute pipeline from that SPIR-V reproduced
   the crash (exit 139). Without the barriers, or with the semantics changed to 264 (no MakeAvailable, no MakeVisible),
   the pipeline is created.
3. What dzn made of it. `nir_lower_memory_model` makes every access around such a barrier coherent, and
   `dxil_nir_lower_coherent_loads_and_stores` turns the coherent group shared ones into atomics: 128 `deref_atomic` (exchange
   and add) in this kernel, for loads and stores that a group barrier already orders. Patch 28 clears MakeAvailable and
   MakeVisible on barriers of workgroup scope or narrower before that pass (DXIL's group barrier with its fences covers
   them); wider scopes keep theirs. `tests/run_workgroup_barrier_test.sh` runs a shader with such a barrier: 2 atomics
   before the patch, 0 after, the values right both times.
4. Result on 26.5 (the patch built into dzn, the models in the prefix): a stroke propagates (the centre of the matte of
   frames 0, 1, 2, 3, 4 and 5 of a clip whose disc moves to the right: x = 170, 173, 177, 187, 203, 220 px), and Content-Aware
   Fill writes its 15 fill frames (a `Fills` folder next to the project) and fills the hole of a Subtract mask with the band
   around it. The Progress panel shows two model initializations that never end (known-issues.md); neither feature waits for them.
5. A trap for test scripts: in the private test display only the first popup menu that was opened showed anything; after
   it the panels did not react to clicks either, so "Generate Fill Layer" looked dead for a long time. Opening the panel with
   `app.executeCommand(app.findMenuCommandId("Content-Aware Fill"))` instead of the Window menu made the click work.

## 16. After Effects 27: three stops at the start (December 2026)

After Effects 27.0 stopped at three places before it showed a usable window. In the order they appeared:

1. No display surface. With the DirectX display and the OpenGL display both off (the settings NuxFX uses for 24 and 26:
   `DS.DisableDirectXDisplay = true`, `DSEnableOpenGL = false`), After Effects 27 stopped at the start with "Crash in
   progress. Last logged message was: <36> <ae.blitpipe> <2> no compatible GPU device found, falling back to CPU"; its
   crash report says "No valid Surface implementation found. DXEnabled:0, glEnabled:0". Version 27 needs one of the two
   surfaces. With the OpenGL surface on, the interface draws, but the frames of the Composition, Layer and Footage panels
   stay black (the hardware blit path does not deliver under Wine). `AEDisplay.ForceCompleteHardwareBlitPipeFailure =
   true` in the Debug Database makes After Effects use its software path for those panels ("Display Acceleration
   Disabled"), as 26 does with its OpenGL surface off. `scripts/ae_prefs.sh` sets both for 27 and newer;
   `AEGNUX_GL_DISPLAY=1` keeps the hardware path.
2. Direct2D. Next came an access violation in `d2d1.dll` while After Effects 27 drew its first window, right after
   `err:d2d:d2d_cdt_insert_segment Triangle not found.` in the Wine log. When Wine cannot triangulate a path,
   `ID2D1GeometrySink::Close()` fails and `d2d_path_geometry_free_figures()` frees the figure array but keeps
   `figure_count`. `ID2D1PathGeometry::Stream()` refuses such a geometry, but geometry groups and transformed geometries
   stream their sources through `ops->stream`, which skips that test, and `d2d_path_geometry_stream()` reads
   `figure_count` figures from the null array. `patches-wine/0002-*` resets the count with the figures (the code is the
   same in Wine's master). The runner is a prebuilt binary, so `scripts/patch_wine_d2d1.sh` makes the equivalent change
   in its `d2d1.dll`: both loops of `d2d_path_geometry_stream()` test the figure array instead of the count before their
   first pass (`cmpq $0x0,0x138(%rcx)` becomes `cmpq $0x0,0x128(%rcx)`; a geometry has an array whenever it has figures).
   It finds the two places by their bytes, the same in the builds 11.12, 11.17 and 11.23, and leaves a build with other
   code alone.
3. The C runtime. About ten seconds after the start, right after the plugins are loaded (the last log line is
   `<OCIOWrapper> <5> OpenColorIO Library VersionHex`), After Effects 27 died with an access violation, a read of address
   0, in Wine's builtin `ucrtbase.dll` on a thread pool thread (the minidump in the Sentry database of the prefix,
   `AppData/Local/Temp/Adobe/After Effects/27.0/SentryIO-db`, has the exception and the module list). With Microsoft's
   `ucrtbase.dll` it runs. That file has to be in `system32`: `AfterFX.exe` imports the C runtime only through the
   `api-ms-win-crt-*` API sets, and Wine's loader builds the path of an API set's target from the system directory
   (`find_apiset_dll()` in `dlls/ntdll/loader.c`). With Microsoft's file next to `AfterFX.exe` and an override, the
   minidump of the crash still listed `C:\windows\system32\ucrtbase.dll`, Wine's own. `install.sh` (step "C runtime of
   After Effects 2027") copies the file of the Windows installation into the prefix's `system32` and sets
   `ucrtbase=native,builtin` for `AfterFX.exe` only, so Wine's own programs keep Wine's copy; `wineboot -u` leaves a DLL
   that is not Wine's in place (`create_fake_dll()` in `dlls/setupapi/fakedll.c`).

## 17. AMD and Intel GPUs (December 2026)

Without CUDA (an AMD or Intel GPU, or `AEGNUX_DISABLE_CUDA=1`) the setup differs in three places: `install.sh` skips the
CUDA bridge and writes `AEGNUX_DISABLE_CUDA=1`, `aegnux_env` disables `nvcuda` and `nvcuvid` and sets
`DZN_DEBUG=nocudauuid`, and After Effects renders with Mercury Software Only. The rest does not depend on the vendor:
DXVK, vkd3d-proton, and on the Direct3D 12 route dzn and Mesa's d3d12 OpenGL driver (on a native host the GPU's own
Vulkan and OpenGL drivers). The measurements below hid CUDA on the NVIDIA test machine; no AMD or Intel GPU was
available. `scripts/doctor.sh` names the GPU that Wine shows to After Effects (the PCI device Wine writes into the prefix
registry, `aegnux_wine_gpus` in `common.sh`).

1. With CUDA hidden, After Effects 26.5 and 27.0 offer only `GpuAccelType.SOFTWARE` (`app.availableGPUAccelTypes`).
   `tests/run_ae_effects_test.sh` renders all 40 effects; its GPU pass falls back to software, so both passes give the
   same frames.
2. New comps use the Advanced 3D renderer, and without CUDA After Effects 26 and 27 open "Advanced 3D is not supported by
   the current hardware" when the first comp of a session is made. The box (440x230 pixels; 430x211 in 24) waits for OK,
   and a startup script that made the comp waits with it. The tests dismiss both sizes.
3. DirectX compute. `GPUFoundation.dll` of 26 and 27 has a Direct3D 12 compute backend (`VDirectXDevice`;
   `AfterFXLib.dll` names the mode "Mercury GPU Acceleration (DirectX)", `GpuAccelType.DIRECTX`), which here would run on
   any GPU through vkd3d-proton. It is not tried: GPUSniffer
   prints `Try DirectX: 0` in its "Initializing GPU Tech" list, also with `-E 1` ("internal features enabled"), and with
   `GF.ForceDirectXCompute = 1` in the Debug Database (0 by default; the string sits next to that list in the DLL) After
   Effects still offers only SOFTWARE.
4. vkd3d-proton logs `Buffer size ... exceeds maxBufferSize of 0` for the buffers After Effects creates: dzn advertises
   `VK_KHR_maintenance4` but `dzn_physical_device_get_properties()` never sets `maxBufferSize`, which the specification
   requires to be at least 2^30. vkd3d-proton logs it as a FIXME and goes on.

## 18. AMD Radeon RX 6700 XT, real hardware (December 2026)

Measured on bare hardware: CachyOS (Arch Linux), kernel 7.3.8-cachyos, AMD Radeon RX 6700 XT (Navi22,
PowerColor), Mesa 26.3.2 (`radeonsi`, `radv`), ROCm OpenCL runtime 10.2 (`rocm-opencl-runtime`), After Effects
24.6.2, Wine TkG 11.12, DXVK 3.0.1 and vkd3d-proton 3.0.1, host-driver route (no dzn). This section is the AMD
counterpart of section 17: everything below was measured with the GPU modes After Effects actually offered on
this machine (OPENCL, and DIRECTX with the flag of point 3).

1. The Calder gate, disassembled. `BEE_IsCalderHardwareSupported` (BEE.dll) delegates to a registered prober in
   AfterFXLib.dll. Its probe takes the device from `aedisplay!GetGfDevice()` (chosen by the PF renderer GUID:
   CUDA, OpenCL, DirectX, ...; no project argument, gated by `MF::IsGPUAccelerationAvailable` and the
   `GF.DisableAcceleratedDisplay` pref), then requires three things: the device's
   `vtable+0x70` interop call succeeds, its D3D11 device reports feature level >= 11.0 (`0xB000`), and the
   DXGI adapter reports >= 4,000,000,000 bytes of video memory. For a `DirectXDevice` the `+0x70` slot is a
   stub that always returns false; for `OpenCLDevice` it returns true once the interop adapter field
   (`[this+0x1A8]`, an `IDXGIAdapter*`) is filled. That field is filled only at context creation
   (`vtable+0xB0`), which looks up `clGetDeviceIDsFromD3D11KHR` by
   `clGetExtensionFunctionAddressForPlatform`, enumerates DXGI adapters and stores the one whose
   `clGetDeviceIDsFromD3D11KHR` answer includes the device's own `cl_device_id`. There is no CUDA requirement
   and no card-name list in this path (Adobe's published Advanced 3D list names Radeon Pro cards only, but the
   gate itself checks capabilities, not names). Neither Wine's `opencl.dll` thunk nor ROCm's ICD exports the
   D3D11 interop entry points, and ROCm's extension strings do not contain `cl_khr_d3d11_sharing`, so without
   help the field stays null and every new comp falls back to Classic 3D with the not-supported box.
2. The shim. `scripts/opencl_shim` is an `opencl.dll` proxy built by `scripts/build_opencl_shim.sh` and placed
   in the After Effects folder: it forwards every OpenCL entry point to Wine's builtin `opencl.dll` (loaded
   from `system32` by absolute path), appends `cl_khr_d3d11_sharing` to the platform and device extension
   strings, answers `clGetDeviceIDsFromD3D11KHR` with the AMD GPU device - in the seven-argument calling
   convention GPUFoundation uses (a textbook six-argument implementation reads the device count from the
   wrong slot and the gate stays shut) - and strips `CL_CONTEXT_D3D11_DEVICE_KHR` from `clCreateContext`
   properties, which ROCm rejects. It substitutes this process's own AMD device into single-device
   `clCreateContext`/`clBuildProgram` calls (the DisplaySurface preload manager builds with device handles
   read from the GPUSniffer shared-memory struct - handles minted in the sniffer subprocess, which ROCm
   rejects instantly in this process), and prepends `#pragma clang diagnostic ignored
   "-Wincompatible-pointer-types"` to every source program (point 4). Sharing actual D3D11 resources with OpenCL
   (`clCreateFromD3D11KhrMemory` and friends) is not implemented and reports `CL_INVALID_OPERATION`; the gate
   and the Calder renderer (its own `D3D11CreateDevice` through DXVK) do not need it. Mesa's Rusticl ICD is
   not a substitute: GPUSniffer rejects its device on the platform vendor check ("Mesa/X.org"), so
   `aegnux_env` pins `OCL_ICD_VENDORS` to the ROCm ICD and loads the shim first (`opencl=n,b` when the shim
   is built - `opencl=b` alone would load Wine's builtin and bypass it).
3. DirectX compute on 24. With `GF.ForceDirectXCompute = 1` in the Debug Database, After Effects 24 offers
   `DIRECTX` on this AMD host (section 17 point 3 measured it never offered on 26/27, with the flag on or off;
   GPUSniffer prints `Try DirectX: 1` here either way and accepts the adapter, 12,272 MB). `ae_prefs.sh` sets
   the flag on the AMD route only. Effects then run through vkd3d-proton on RADV.
4. Results (`tests/run_ae_amd_opencl_test.sh` packages points 1-3 as one check):
   - GPUSniffer accepts the ROCm OpenCL device (`gfx1031`, "No capability restrictions detected") and the
     DirectX adapter; the Rusticl device is rejected on its vendor.
   - Advanced 3D works: `tests/run_ae_advanced3d_scene_test.sh` keeps `ADBE Calder` in OPENCL mode for all six
     scenes (camera move, point light, Environment-light shadow, extruded text - extrusion depth is
     accepted only under Calder - environment light, 30-solid stress), no magenta frames; the only failure
     the test prints is its own "expected CUDA" GPU-type assertion.
   - Effects in OPENCL mode (the default here): all 40 tested effects render, bit-identical to software
     (max mean difference 0.00). Getting there took one compiler flag: GPUFoundation compiles its transfer
     kernels from embedded OpenCL C source, and ROCm's LLVM frontend promotes the
     `int*` -> `float*` implicit conversion in `Memory.cl` (`ReadFloat((__global const int*)inSrc, ...)`)
     to an error (`-Wincompatible-pointer-types`, build log captured through the shim), which the Windows
     AMD driver accepts as a warning - every GPU render needs those transfer kernels, so every frame failed.
     The shim prepends `#pragma clang diagnostic ignored "-Wincompatible-pointer-types"` to every program
     it creates from source (measured on a standalone reproducer: ROCm's option parser rejects the `-Wno-*`
     spellings outright with `CL_INVALID_PROGRAM_EXECUTABLE` on every build, the pragma is accepted), and
     the kernels build. (The precompiled `.clz` containers still fail with
     `CL_INVALID_PROGRAM_EXECUTABLE` on ROCm; GPUFoundation falls back to the source builds and renders.)
   - Effects in DIRECTX mode (point 3): only the first few renders of a session produce frames (three of
     the forty in list order). Reordering the list (Radial Blur and Glow first) moves the failures with the
     position, not the effect, and deleting `vkd3d-proton.cache` changes nothing, so the DirectX device dies
     after the first few compute dispatches and never recovers in that session. Nothing is logged anywhere:
     no amdgpu hang or reset in the kernel journal, no vkd3d error at `WINEDEBUG=+vkd3d,+dxgi`, no AE log
     line. Suspects, in order: GPUFoundation's DirectX backend state (pipeline-library store/flush -
     "Pipeline cache marked dirty. Flush is scheduled" appears in GPUSniffer's log - or descriptor-heap
     bookkeeping) interacting with vkd3d-proton on RADV. With OPENCL working this mode is not needed on AMD;
     it is kept documented because 26/27 may differ.
   - Third-party `.aex` plugins are unaffected by the shim either way: none of the 357 bundled plugins
     imports `nvcuda` directly (the CUDA dependency lives in GPUFoundation and the project GPU type), so
     MediaCore loading works as on NVIDIA; a third-party plugin that imports CUDA itself still cannot load
     on AMD, with or without this setup.

## 19. Panels that lose their controls during playback (December 2026)

After Effects 27 under Wine 11.17, X11 driver, NVIDIA. When a RAM preview started, most controls of the Composition
panel's bottom bar, the timeline's search field and the values of the Properties panel disappeared. Round buttons
looked like bones, and the "Save changes" dialog was black in 4 of 6 starts. There were four causes:

1. `PushLayer()` and `PopLayer()` do nothing in Wine's Direct2D. After Effects pushes a layer whose mask is the area to
   redraw, paints the background and then only the controls in that area. Without the mask the background covers the
   whole panel.
2. `d2d_arc_to_bezier()` uses the wrong matrix for the centre of an arc whose ellipse is turned. After Effects gives
   the arcs of its round corners a rotation of 90 degrees. `d2d_rounded_rectangle_geometry_stream()` has wrong signs.
3. Wine joins the segments of an outline without a miter limit. Two arcs of a pill button meet at a line whose length is
   a rounding error; when it points backwards, the corner runs through the whole window.
4. Wine's X11 driver copies the frame of a child window as soon as the present returns, sometimes before the X server
   has drawn it. When no other frame follows, the window keeps the old picture, or stays black.

`scripts/tools/d2d1_layers.c` repairs 1 to 3 by replacing methods in the tables of Wine's objects. `scripts/tools/vk_present.c`
repairs 4: the present returns when the frame is there (0.2 to 2 ms, 8 ms at most). With both, no pixel outside of the
picture and the timeline changed during 5 seconds of playback, and the dialog was complete in every start.

Two things to know when changing the library. Adobe's modules import `d2d1.dll` by ordinal, so
`scripts/tools/d2d1_layers.def` has to keep Microsoft's numbers. And Wine does not load a copy under another name while
it has the "Wine builtin DLL" signature at offset 64, so `build_d2d1.sh` clears it.

## 20. A slow time ruler, spikes, and doubled menu entries (December 2026)

Dragging the current-time indicator over cached frames kept After Effects' main thread busy for 96% of the time, 70% of
it in Wine's Direct2D. `Close()` on a path divides its inside into triangles and looks for crossings of all its
segments with each other. A motion path is one figure of about 1000 lines, which takes 10 to 16 ms, and After Effects
puts it into several geometry groups for each step. It only draws the line of these groups, and the line is ready before
`Close()`.

`scripts/tools/d2d1_layers.c` now keeps the `Close()` of a path with 32 segments or more until something needs the
inside: a filling, a layer mask, a transformed geometry or a question such as `GetBounds()`. Wine copies the inside of a
group when it makes the group, so a group that is filled after all gets a second, complete one. From the motion of the
mouse to the first changed pixel, over cached frames (RTX 4060 Ti, median of 40 steps, both under the same load):

| | before | after |
|---|---|---|
| picture in the Composition panel | 59.9 ms | 14.7 ms |
| time indicator in the timeline | 72.0 ms | 28.2 ms |

Motion paths also had a thin spike at their end. `d2d_geometry_outline_add_join()` extends an outline by 25 units where
two segments have exactly the same direction, whether the line goes back or straight on. Straight on, the extension lies
under the next segments and shows only where the line ends or bends soon after. The library sets the factor to 0 in the loaded
copy, if it is the only constant of 25 and has one reader. Moving the points a little instead made Wine's `Close()` run
for ever at After Effects' start. Sharp corners still had no miter limit; section 21 adds it.

`AEGNUX_GL_DISPLAY=1` was tried again with these repairs: the frames of the Composition panel still stay black, so After
Effects 27 keeps its software path there.

`draw_menu_item()` in Wine's `win32u.so` draws a disabled entry in white, one pixel off, and in grey over it. That
suits a light menu; in After Effects' dark ones the letters look doubled. `scripts/tools/menu_text.c` turns off the two
jumps to the white text in the memory of After Effects' processes. The runner's file does not change, because PremiereNux
may share it. When the code looks different, nothing happens.

## 21. Less work for each picture, and an end for sharp corners (December 2026)

A profile of After Effects' main thread between a motion of the time indicator and the last picture it causes showed
three things that Wine's Direct2D does for every drawing, although nothing changed since the one before:

- It swaps the whole state of Direct3D in and out with `SwapDeviceContextState()`. The library now leaves the state of
  Direct2D in place between `BeginDraw()` and `EndDraw()`. Every other method of the Direct3D context that depends on the
  state puts the one of its user back first, and so does `EndDraw()`. In one session 37498 of 38374 swaps were left out.
- It asks DirectWrite for each text again, and FreeType draws the letters again. The results of texts with up to 64
  letters are kept, 1024 at most.
- It multiplies colours in a mapped constant buffer, which is slow to read in the memory of the graphics card.
  `launch_ae.sh` sets DXVK's `d3d11.cachedDynamicResources = c`.

After Effects also gives a motion path one point for each third of a pixel. Points that lie on the way between others
are left out before Wine sees them. None is moved, and the line stays within 1/50000 of its size.

Old and new library in turn, four videos, RTX 4060 Ti, other programs running (load 10 to 18), two runs each:

| for each step of the time indicator | before | after |
|---|---|---|
| processor time of the main thread | 46.8 and 42.2 ms | 35.2 and 36.4 ms |
| until all panels are drawn, median | 102 and 91 ms | 69 and 63 ms |
| until the first picture, median | 10.3 and 17.5 ms | 15.1 and 14.0 ms |

The time to the first picture did not change beyond the noise, and on a quiet machine neither did the second row.

Wine's vertex shaders put no limit to the length of a corner, so two lines that nearly go back on each other ended in a
spike across the panel. The library adds the limit to the text of these shaders when Wine compiles them: 10 times half
of the width, the default of Direct2D. Direct2D cuts such a corner off there; here it still ends in a point. The points
of the path stay as they are.

Wine 11.23 and DXVK 3.2.1 were measured as well. DXVK 3.2.1 made no difference beyond the noise, Wine 11.23 a small one
in a single run, so the versions stay.

One start of an earlier build of this library, on a busy machine, stopped before the project opened: the main thread waited
in DXVK for the lock of the memory allocator, which no living thread held. The cause is not known. That build could write
8 bytes past a buffer for a text of 64 letters, which is repaired; nothing shows that this was the reason. The build
of this section then started 52 times without a stop, 12 of them in turn with 12 starts of the release before, which did
not stop either.
If After Effects stops this way, `scripts/build_d2d1.sh --remove` goes back to Wine's own Direct2D.
