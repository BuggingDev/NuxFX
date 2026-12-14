# How NuxFX works

```mermaid
flowchart LR
    AE["After Effects 2024, 2026, 2027<br/>AfterFX.exe"] --> WINE["Wine<br/>(newest TkG staging build)"]
    WINE -- "window system" --> DISPLAY["X11 / XWayland"]
    WINE -- "Direct3D 11" --> DXVK["DXVK 3.0.1"]
    WINE -- "Direct3D 12" --> VKD3D["vkd3d-proton 3.0.1"]
    WINE -- "OpenGL (Composition panel)" --> GL["Mesa OpenGL (EGL)"]
    WINE -- "CUDA (NVIDIA only)" --> NVCUDA["nvcuda bridge<br/>(nvidia-libs)"]
    DXVK --> VK["Vulkan"]
    VKD3D --> VK
    VK -- "host driver: RADV, ANV, NVIDIA" --> GPU["GPU"]
    VK -- "Direct3D 12 route: Mesa dzn<br/>(patches/)" --> D3D12["Direct3D 12"]
    GL -- "host driver" --> GPU
    GL -- "Direct3D 12 route: Mesa d3d12" --> D3D12
    D3D12 --> GPU
    NVCUDA --> LIBCUDA["libcuda"] --> GPU
```

- **Wine** (the newest TkG staging build, a prebuilt runner by Kron4ek that `install.sh` looks up on
  GitHub every time it runs and checks against the SHA-256 GitHub publishes for it; `AEGNUX_WINE_VERSION`
  pins one) runs `AfterFX.exe`. `scripts/patch_wine_d2d1.sh` puts two fixes into its Direct2D
  (`patches-wine/`). The Wine prefix gets DXVK 3.0.1 for Direct3D 11, vkd3d-proton 3.0.1 for
  Direct3D 12, nvidia-libs 1.0.2 (`nvcuda.dll`) for CUDA, the Visual C++ runtime and Adobe's own
  `d3dcompiler_47.dll`.
- **Display.** Wine's X11 driver, which is XWayland on a Wayland desktop ([wayland.md](wayland.md)).
- **GPU route, host drivers.** The system has a native GPU driver. Vulkan, OpenGL and CUDA come
  from the host (`AEGNUX_VULKAN=system`); the installer skips dzn and the Mesa packages. This route has
  been run on bare AMD hardware (Radeon RX 6700 XT, [technical note 18](technical-note.md#18-amd-radeon-rx-6700-xt-real-hardware-december-2026));
  on bare NVIDIA hardware it is still untested.
- **GPU route, Direct3D 12.** The GPU is reachable only through Direct3D 12 (`/dev/dxg`).
  [Mesa's Dozen driver](https://docs.mesa3d.org/drivers/dozen.html) provides Vulkan. The 27
  patches in `patches/` apply to pristine Mesa 25.2.8 and make it good enough for DXVK,
  vkd3d-proton and After Effects. Wine's OpenGL (the Composition panel) uses Mesa's Direct3D 12
  OpenGL driver and EGL from the same Mesa source, in their own folder; the scripts put it first
  in `LD_LIBRARY_PATH`, so it does not depend on the Mesa of the distribution (Mesa 26 left the
  panel empty). All five verification runs took this route.
  Nothing is compiled on your machine: dzn and the OpenGL driver are built from those patches
  once, on Ubuntu 24.04, and attached to a release of this project as two small packages
  (`prebuilt/manifest.txt` has their SHA-256 and the hash of the patch series). `install.sh`
  downloads them with `scripts/fetch_prebuilt.sh`, and builds from source with `build_dzn.sh` and
  `build_gl.sh` only when no package fits the system.
- **CUDA** needs an NVIDIA GPU (the `libcuda.so.1` of its driver). With an AMD GPU `install.sh` leaves the CUDA
  bridge out and uses the ROCm OpenCL ICD through Wine's `opencl.dll` thunk plus the OpenCL shim
  (`scripts/opencl_shim`): After Effects then offers OPENCL (the mode the Advanced 3D gate needs, and the
  one its GPU effects render in - the shim downgrades the one ROCm compiler error in Adobe's kernel source)
  and, with `GF.ForceDirectXCompute = 1`, DIRECTX through vkd3d-proton, which dies after the first few
  renders of a session and is not needed; Advanced 3D works (measured on an RX 6700 XT). An Intel GPU has
  neither route and renders in software. The routes work otherwise the same way
  ([technical notes 17 and 18](technical-note.md#17-amd-and-intel-gpus-december-2026)).
- **Audio.** After Effects plays through winmm, Wine's PulseAudio driver and the machine's sound
  server (PulseAudio, or PipeWire's PulseAudio server). RAM preview needs that path to work or to be
  absent. The sound server of the Direct3D 12 route suspends its output when idle and does not resume
  the stream that After Effects opened at its start, which breaks RAM preview after the first stop,
  so `launch_ae.sh` plays a silent stream next to After Effects (`scripts/sound_keepalive.sh`;
  [troubleshooting.md](troubleshooting.md) has the details). `AEGNUX_AUDIO_DEVICES=0` turns After Effects'
  audio devices off instead.
- **The scripts** keep the setup stable: they install the libraries Wine opens at run time, pick
  the Wine display driver, set the After Effects preferences, clear crash state, keep the sound
  output awake, and check everything (`doctor.sh`).

More: [known-issues.md](known-issues.md) (what is open),
[technical-note.md](technical-note.md) (how each problem was narrowed down),
[manual-installation.md](manual-installation.md) (the installer's steps by hand).
