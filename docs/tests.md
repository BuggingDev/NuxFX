# Tests

Every test is a script in `tests/` (`run_*.sh`) with the C and GLSL sources it builds. They print
`PASS` or `FAIL` and exit with 0 or 1. Run them from the repository root:

```sh
tests/run_shader_cache_test.sh     # the interface shader cache gives the compiler's own results, also with a damaged file (After Effects is not started)
tests/run_d2d1_layers_test.sh      # layers, outlines, sharp corners, groups, late fillings, texts and the state of Direct3D with Direct2D, read back as pixels (--plain: Wine's own, which fails; After Effects is not started)
tests/run_menu_text_test.sh        # disabled menu entries lose their white shadow, and other code stays as it is (neither Wine nor After Effects is started)
tests/run_image_cache_test.sh      # the module cache maps the bytes of the module, also after changes and damage (neither Wine nor After Effects is started)
tests/run_vk_startup_test.sh       # the Vulkan layer for faster panels, against a driver that the test plays (no graphics card needed)
tests/run_startup_pages_test.sh    # the page list for the first start after a boot; its folder must be on a disk
tests/run_gl_window_test.sh        # an OpenGL child window reaches the screen (no After Effects needed)
tests/run_ae_viewer_test.sh        # the Composition panel shows a rendered comp
tests/run_ae_wayland_test.sh       # the same, on a Wayland compositor (sway, headless) with XWayland
AEGNUX_TEST_COMPOSITOR=kwin tests/run_ae_wayland_test.sh   # ... on KDE Plasma's KWin
tests/run_ae_amd_opencl_test.sh    # AMD route: GPUSniffer OpenCL, Advanced 3D (Calder) text scene, DIRECTX effects (AMD hosts only)
tests/run_ae_advanced3d_test.sh    # Advanced 3D renders a tilted 3D solid; the project uses CUDA
tests/run_ae_advanced3d_scene_test.sh  # cameras, lights, shadows, Environment-light IBL, text and stress
tests/run_ae_advanced3d_size_test.sh   # Advanced 3D frames from 480x270 to 1920x1080
tests/run_ae_advanced3d_viewer_test.sh # a 1080p Advanced 3D scene in the Composition panel; Draft 3D clicked twice (patch 21)
tests/run_ae_ram_preview_test.sh   # RAM preview plays a 10 s comp at about real time; the red preview needle follows the picture
tests/run_ae_ram_preview_cached_test.sh # the classic RAM preview: renders the range into RAM first, then plays it in real time
tests/run_ae_ram_preview_cycles_test.sh # RAM preview starts and stops three times in one session (with the audio output launch_ae.sh gives)
tests/run_ae_ram_preview_heavy_test.sh  # a 4K, 120 s comp fills the RAM cache; After Effects stays up, plays at real time, memory is logged (needs ~12 GB free)
tests/run_pulse_resume_test.sh     # the sound server resumes a stream created corked after its output suspended (no Wine, no After Effects)
tests/run_ae_text_test.sh          # a new text layer gets a font with letters (Myriad Pro, After Effects' default)
tests/run_ae_effects_test.sh       # 40 common effects render in a GPU mode (CUDA) and in software mode
tests/run_ae_plugins_test.sh       # third-party .aex plugins load; their effects apply and render
tests/run_ae_features_test.sh      # imports of ten formats, an expression, save and open again, Render Queue to AVI, H.264 + AAC and AIFF
tests/run_push_descriptor_test.sh  # dzn push descriptors reach a compute shader (patch 20)
tests/run_push_constants_test.sh   # 16 dispatches of one command buffer each read the push constants set before them (patch 27)
tests/run_descriptor_features_test.sh  # null buffer descriptors and inline uniform blocks on the Vulkan device
tests/run_robustness_test.sh       # out-of-range buffer and image accesses, null images and texel buffers (patch 22)
tests/run_xfb_stub_test.sh         # dzn warns once that transform feedback is not implemented (patch 23)
tests/run_d3d11_tessellation_test.sh   # a D3D11 hull/domain shader draws through DXVK for factors 1, 8, 64 (patches 24 and 25)
tests/run_semaphore_share_test.sh  # two Vulkan devices share a timeline semaphore (patch 21)
tests/run_d3d11_shared_texture_test.sh  # two Direct3D 11 devices share a texture, with and without a keyed mutex (patch 21)
tests/run_dxgi_present_test.sh     # a Direct3D 11 swapchain shows its backbuffer (patch 17)
tests/run_prebuilt_test.sh         # the prebuilt Mesa packages match the patches, download, install and load; bad input is refused (no Wine, no After Effects)
scripts/gpu_sniffer_test.sh        # dzn entrypoint audit, then After Effects' GPUSniffer test
```

## What they need

- The OpenGL window test and the After Effects tests run on a private display, so nothing appears
  on your desktop and no input can interfere: a private Xvfb server, or for the Wayland test a
  private sway or KWin compositor. (`run_dxgi_present_test.sh` and `gpu_sniffer_test.sh` open their
  windows on your current display.)
- Packages: `xdotool`, `xwininfo` (`x11-utils`), `xvfb`, `python3` and `gcc` with X11 headers; the
  Windows test programs need `x86_64-w64-mingw32-gcc`; the tests that build a native Vulkan program
  (push descriptors, push constants, descriptor features, robustness, transform feedback, semaphores, GPUSniffer) need the
  Vulkan headers (`libvulkan-dev`) and `glslangValidator`; the Wayland test needs `Xwayland` and, for
  sway, `sway` and `grim`, for KWin `kwin_wayland`, `dbus-run-session`, `spectacle` and ImageMagick.
  `scripts/doctor.sh` prints the install command for your distribution. On openSUSE's image for
  the Direct3D 12 route, `xorg-x11-server-Xvfb` conflicts with the package `patterns-wsl-tmpfiles`:
  answer zypper's question with the solution that removes that package (non-interactively:
  `zypper install --force-resolution ...`). The tests ran as intended after that.
- `run_push_descriptor_test.sh`, `run_descriptor_features_test.sh`, `run_robustness_test.sh` and
  `run_xfb_stub_test.sh` need the Vulkan headers and loader (`libvulkan-dev`), `glslangValidator`
  (not the last one) and the dzn build. `gpu_sniffer_test.sh` needs the dzn build and the After
  Effects files.
- The After Effects tests, `run_d3d11_shared_texture_test.sh` and `run_d3d11_tessellation_test.sh`
  use the Wine prefix and stop its Wine server when they finish: do not run them at the same time.

## What each test checks

- `run_gl_window_test.sh` opens a Windows window with an OpenGL child window (how After Effects
  draws the Composition panel) and looks for its cyan fill in a screenshot. It fails and names the
  missing library when Wine cannot show the child window. About 15 seconds.
- `run_ae_viewer_test.sh` starts After Effects with a temporary startup script that creates a comp
  with a red solid and an Invert effect, and passes if the panel shows cyan.
- `run_ae_wayland_test.sh` does the same inside a private compositor with XWayland and its own
  sockets, started so that `WAYLAND_DISPLAY` and `DISPLAY` are both set, as in a Wayland desktop
  session. The default is sway with the headless backend (screenshot with `grim`);
  `AEGNUX_TEST_COMPOSITOR=kwin` uses KDE Plasma's KWin with the virtual backend and its own D-Bus
  session (screenshot with Spectacle). It also prints which Wine display driver After Effects
  loaded. With `AEGNUX_WAYLAND=1` it runs Wine's own Wayland driver instead of X11 through XWayland.
  About 3 minutes.
- `run_ae_advanced3d_test.sh` selects the Advanced 3D renderer for a comp with a tilted red 3D
  solid, saves frame 0 as a PNG and passes if the renderer stays `ADBE Calder`, the project uses
  CUDA and the PNG shows red and no magenta. The result travels in the name of a comp in a project
  the script saves, because After Effects scripts may not write files by default.
- `run_ae_advanced3d_scene_test.sh` starts After Effects once and builds six small comps: a moving
  camera, a point light, an Environment light that casts shadows, extruded 3D text against Classic
  3D, an Environment light that lights a wall and text, and a 30-solid stress scene. Each frame
  must be valid (no magenta, not one colour) and each feature must change the picture in the
  expected direction. `AEGNUX_A3D_SCENES=cam,light,...` runs a subset. About 4 minutes.
- `run_ae_advanced3d_size_test.sh` builds one scene (extruded text, a wall, a camera, a point light;
  and a variant with an Environment light that casts shadows) at 480x270, 960x540, 1280x720 and
  1920x1080, renders frame 0 of each to a PNG and checks that the picture is valid and shows the
  text. About 2 minutes. `AEGNUX_A3D_SIZES=1920x1080` runs one size.
- `run_ae_advanced3d_viewer_test.sh` shows a 1920x1080 Advanced 3D comp in the Composition panel
  and clicks the Draft 3D button of the viewer twice (a script cannot take the path that the button
  takes). It passes when After Effects is still running, no error box appeared and the orange 3D
  text is on screen before and after. Before patch 21 the first click ended with "Crash in
  progress". About 4 minutes.
- `run_semaphore_share_test.sh` (no Wine, no After Effects) lets two Vulkan devices share a
  timeline semaphore as an opaque fd: CPU signals, queue signals and queue waits must cross, and
  an imported semaphore must be exportable again. It skips when the device has no external
  semaphore fd support. `run_d3d11_shared_texture_test.sh` does the same one level up: two
  Direct3D 11 devices share a texture with and without a keyed mutex, and the second device must
  read the pixel the first one wrote.
- `run_ae_ram_preview_test.sh` builds a 10 s comp with a moving, rotating layer, presses space in
  the Composition panel and follows the picture in screenshots (the position of the layer is the
  comp time on screen). It prints the playback speed (the better of the first pass and a repeat from
  the cache: the screenshots come at uneven intervals) and passes at 0.8 times real time or more. It
  also follows the timeline: during a preview After Effects keeps the blue playhead at the start
  and a red needle runs along the ruler; the test passes if the needle covers the comp and is on
  average less than 0.6 s from the picture (0.03 to 0.06 s in the runs). It also fails (exit status
  6) when After Effects ends during the run, which is how a crash shows. `AEGNUX_RP_COMP=WxHxS`
  changes the comp (the knobs are listed at the top of the script). About 3 minutes.
  `run_ae_ram_preview_cached_test.sh` is the same test for the classic RAM preview: with
  `AEGNUX_RP_CACHE_FIRST=1` it switches "Cache Before Playback" on for the Space shortcut (the
  numpad-0 key cannot be sent on a bare Xvfb display: no NumLock) and puts it back afterwards, so
  After Effects renders the whole range into RAM first and then plays it from the cache with its
  audio. `run_ae_ram_preview_heavy_test.sh` previews a 3840x2160, 120 s comp for four minutes so the
  RAM cache grows to After Effects' limit, logs the memory of After Effects and Wine every two
  seconds (`mem.txt` in `AEGNUX_TEST_LOGDIR`), stops After Effects if the machine drops below
  `AEGNUX_RP_MIN_AVAILABLE_MB` (default 2500) and reports the peak. The red needle is reported but
  does not decide the verdict there (it can stop in a preview that long, see `docs/known-issues.md`).
  It needs about 12 GB of available memory (it skips below that) and takes about 7 minutes.
  `run_ae_ram_preview_cycles_test.sh` (the same script with `AEGNUX_RP_CYCLES=3`) starts and stops
  the preview three times in one session: a cycle passes if the preview starts and, after the key
  that stops it, the needle is gone and the blue playhead has moved to the stop frame. The sound
  server of the Direct3D 12 route's display stack breaks this unless a silent stream keeps its
  output awake: the first stop takes a second longer and the next preview does not start (see
  `docs/troubleshooting.md`). Both tests give After Effects the audio output that `launch_ae.sh`
  gives it (`AEGNUX_TEST_AUDIO=auto`, the default: the machine's sound server, plus the silent
  stream of `scripts/sound_keepalive.sh` when its output is an RDP sink). `AEGNUX_TEST_AUDIO=host`
  uses the machine's sound server as it is (the cycles test fails on that server: the check that
  the fix is what makes it work), `null` a silent PulseAudio server of its own
  (`scripts/null_audio.sh`, needs `pulseaudio` and `pactl`) and `none` no audio device. About 3
  minutes.
- `run_pulse_resume_test.sh` runs the stream sequence of Wine's PulseAudio driver against the
  machine's sound server with a small Python program (`pulse_resume_test.py`, libpulse through
  ctypes): a stream is created corked, then three times it is uncorked, fed for three seconds,
  corked and left idle for seven seconds (the server suspends its output after five). A server that
  works answers at once and keeps asking for data. The RDP sink of the Direct3D 12 route's display
  stack does for the first round only; the second uncork is answered one to two seconds late and
  the stream takes about 1% of the data or less. The test then plays the silent stream of
  `sound_keepalive.sh` and repeats the sequence, which must work. It passes when the sequence works
  as it is, or with the silent stream, or when there is no sound server. About 30 to 70 seconds.
- `run_ae_text_test.sh` creates a text layer with the default font and measures the box of its text
  with `sourceRectAtTime`; a font without Latin letters measures 0 x 0. It passes at 100 x 50 or
  more. Without Myriad Pro in the prefix After Effects chose `NotoSansSignWriting` on a machine with
  the Noto fonts (see `docs/troubleshooting.md`); `ae_prefs.sh` copies Myriad Pro from After Effects'
  own folder. About 1.5 minutes.
- `run_ae_effects_test.sh` applies 40 common effects (blur, glow, colour, noise, distort, stylize
  and transform effects), each with one non-default parameter, renders frame 0 of each in a GPU
  mode and again in software mode, and compares both with a comp without the effect. The GPU mode
  is CUDA when After Effects offers it, otherwise the first other GPU mode it offers;
  `AEGNUX_FX_GPU` (a `GpuAccelType` name such as `CUDA`) chooses one, and the output lists the modes
  After Effects offers. Without CUDA (an AMD or Intel GPU, or `AEGNUX_DISABLE_CUDA=1`) After Effects
  26 and 27 offer only software mode here, so both passes run in software and the test checks the
  effects alone. It passes when every applied effect renders in both modes; the table shows which
  effects change the picture and how far the two modes differ. About 5 to 8 minutes.
- `run_ae_amd_opencl_test.sh` is the AMD route check (skips on non-AMD hosts): GPUSniffer must accept the
  ROCm OpenCL device, the Advanced 3D text scene must pass under Calder in OPENCL mode (the scene test's
  own CUDA expectation is parsed around, see [technical note 18](technical-note.md#18-amd-radeon-rx-6700-xt-real-hardware-december-2026)),
  and all 40 effects must render in OPENCL mode (the DIRECTX mode is not checked: it dies after the first
  few renders of a session on this stack, see technical note 18). About 15 minutes.
- `run_ae_plugins_test.sh` is the compatibility check for third-party plugins: it reads
  `app.effects`, keeps every effect whose match name is not Adobe's (`ADBE ...`), applies each one
  to a layer over a test pattern, and renders frame 0. It reports the number of third-party effects
  After Effects listed, the plugin families, and the status of every tried effect. It also watches
  the windows: After Effects' box "The following plugins have failed to load" fails the test. With
  `AEGNUX_TEST_PLUGIN_DIR=/path/to/aex/folder` and `AEGNUX_TEST_PLUGIN_INSTALL=1` it copies the
  plugins into the prefix first; without them it uses the prefix's MediaCore folder.
  `AEGNUX_TEST_PLUGIN_LIMIT` (default 20) and `AEGNUX_TEST_PLUGIN_FILTER` narrow the run. It skips
  when there is no `.aex` file. About 4 minutes.
- `run_ae_features_test.sh` does what a user does: it imports files made with ffmpeg (H.264 with AAC, HEVC, ProRes, PNG,
  JPEG, TIFF, PSD, EXR, WAV, MP3), evaluates an expression, saves the project and opens it again, and renders a comp through
  the Render Queue into Lossless AVI, H.264 MP4 with AAC, AIFF and a TIFF sequence. The files
  are read back with ffprobe and ffmpeg: codec, length, frame count, a frame that is not one colour. About 3 minutes.
- `run_push_descriptor_test.sh` checks that push descriptors reach a compute shader.
  `run_descriptor_features_test.sh` checks which descriptor features the Vulkan device supports:
  null buffer descriptors work, inline uniform blocks do not (dzn advertises them but does not
  implement them; DXVK and vkd3d-proton never allocate one).
- `run_workgroup_barrier_test.sh` (no Wine, no After Effects) runs a compute shader whose group shared memory is
  read behind a workgroup barrier that makes memory available and visible (the Vulkan memory model, as vkd3d-proton emits
  it for DirectML) and counts the atomics in the NIR that dzn prints (`DZN_DEBUG=nir`). Before patch 28 dzn made one
  atomic of every group shared access around such a barrier (2 in the test shader, 128 in a Roto Brush kernel), and the
  Direct3D 12 driver of an NVIDIA GPU crashed while compiling that. Skips when the device has no Vulkan memory model.
- `run_push_constants_test.sh` (no Wine, no After Effects) records 16 dispatches in one command buffer, each
  after its own `vkCmdPushConstants`, and checks that each writes its own value. Before patch 27 dzn gave
  every dispatch the values of the last one (1 of 16 correct).
- `run_robustness_test.sh` (no Wine, no After Effects) runs five compute shaders, each as its own
  process, for the VK_EXT_robustness2 behaviour that DXVK and vkd3d-proton rely on for Direct3D's
  out-of-range rules: a storage and a uniform buffer descriptor whose range is smaller than the
  buffer (reads inside the range return the data, reads past the range rounded up to the reported
  alignment return zero, writes past it are dropped), a 4x4 storage image (out-of-bounds `imageLoad`
  returns zero, an out-of-bounds `imageStore` writes nothing, no stray texel changes), and null
  storage image, sampled image and texel buffer descriptors (read as zero, the shader runs on). It
  found that dzn reported invalid size alignments (patch 22).
- `run_xfb_stub_test.sh` (no Wine, no After Effects) binds transform feedback buffers in two command
  buffers and passes when dzn prints its one warning line (patch 23).
- `run_d3d11_tessellation_test.sh` compiles a vertex, hull, domain and pixel shader with the prefix's
  `d3dcompiler_47.dll`, draws one tessellated quad through DXVK for the factors 1, 8 and 64 and
  counts its red pixels (about 2700 each time). DXVK clamps the factor to dzn's
  `maxTessellationGenerationLevel`, which was 0 before patch 24, and the hull shader it generates
  reads `gl_PatchVerticesIn`, which crashed `vkCreateGraphicsPipelines` before patch 25. The program
  releases its objects before it returns: a Wine process that exits while DXVK's compiler threads are
  still inside dzn can die at exit ("nested exception on signal stack"). About 1 minute.
- `run_prebuilt_test.sh` (no Wine, no After Effects) checks that `prebuilt/manifest.txt` is for the
  patch series of the checkout, downloads both Mesa packages, installs them into a private folder
  (your installation is not touched) and checks that dzn has patch 21 and that the libraries load.
  It then checks that `fetch_prebuilt.sh` refuses a damaged download (the install stays), a checkout of
  another patch series and an archive with a path outside its folder, all with exit status 3 (the
  installer builds from source then). It skips without network access. About 20 seconds.

## Notes for people who run the tests

- **A Wayland test on a machine whose X11 socket folder is a mount.** wlroots compositors (sway) refuse
  to start XWayland when `/tmp/.X11-unix` lacks the sticky bit; a desktop distribution creates it with
  mode 1777, but on the Direct3D 12 route the folder is a mount of another system's socket directory and
  has none. The test then fails with a message that names the folder. A private mount namespace with a
  tmpfs of mode 1777 over the folder fixes it without touching the real one, for example
  `sudo unshare -m --propagation private sh -c 'mount -t tmpfs -o mode=1777 tmpfs /tmp/.X11-unix &&
  exec su - "$SUDO_USER" -c "cd $PWD && tests/run_ae_wayland_test.sh"'`.
- **First-start tips and the Home screen come back in every test session.** After Effects saves its
  preferences only when it quits normally, and `scripts/stop_ae.sh` ends it by killing it. The tests
  switch the tips off (`AEGNUX_COACHMARKS=0`, written by `ae_prefs.sh`) and the Home screen is off by
  default; quit After Effects normally to keep the state of your own session.
- **Removing a font for a test.** Wine reads every file in the prefix's Fonts folder, whatever its
  extension: to run `run_ae_text_test.sh` without Myriad Pro, move the file out of the folder.
