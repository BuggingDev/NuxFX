# NuxFX: Adobe After Effects on Linux

[![Release](https://img.shields.io/github/v/release/BuggingDev/NuxFX)](https://github.com/BuggingDev/NuxFX/releases/latest)
[![License: GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-blue)](LICENSE)
![Linux x86-64](https://img.shields.io/badge/platform-Linux%20x86--64-informational)
![After Effects 2024 (24.6.2), 2026 (26.5) and 2027 (27.0)](https://img.shields.io/badge/After%20Effects-2024%20(24.6.2)%20%2B%202026%20(26.5)%20%2B%202027%20(27.0)-9999FF)
![X11 and Wayland](https://img.shields.io/badge/display-X11%20%2B%20Wayland-success)

**NuxFX runs Adobe After Effects 2024 (24.6.2), 2026 (26.5) and 2027 (27.0) on Linux**, on X11 and
Wayland. It sets up Wine, DXVK, vkd3d-proton and a CUDA bridge for you. The Composition panel, CUDA
acceleration and the Advanced 3D renderer work, in 2026 also Roto Brush and Content-Aware Fill, and
third-party `.aex` plugins load from Adobe's shared MediaCore folder. Adobe's files stay unmodified.
One command installs it on Ubuntu, Debian, Fedora, Arch Linux and openSUSE.

NuxFX is based on [AEGNUX](https://github.com/relativemodder/aegnux), which is inspired by
[AeNux](https://github.com/cutefishaep/AeNux). It contains no Adobe software and does not touch
Adobe's licensing: bring your own licensed copy of After Effects 2024, 2026 or 2027.

> **Special thanks:** [@VulpesNoct1s](https://github.com/VulpesNoct1s) (Yakup ÜNAL).

![Adobe After Effects 2027 on Linux: an Advanced 3D composition with extruded text, two point lights and an Environment light with shadows; fastfetch, the Wine version and the AfterFX.exe process in the terminal](docs/screenshots/after-effects-2027-advanced-3d.png)

*After Effects 2027 (27.0): the Advanced 3D renderer, 1920x1080, with the terminal of the same session (Wine 11.23).*

**Using Premiere Pro too?** [Pair NuxFX with PremiereNux](nuxlink/README.md) to share
MediaCore effects, turn selected clips into editable layers and send finished renders back.

## Quick start

```sh
git clone https://github.com/BuggingDev/NuxFX.git
cd NuxFX
./install.sh            # asks a few questions, then installs everything (a few minutes, nothing is compiled)
scripts/launch_ae.sh    # or start "After Effects (NuxFX)" from your application menu
```

You need:

- x86-64 Linux with `sudo`, about 10 GB of free disk space and internet access
- a GPU with a current driver: with NVIDIA, After Effects uses CUDA and the Advanced 3D renderer; with AMD it uses
  the ROCm OpenCL route (Advanced 3D works, GPU effects through DirectX; measured on an RX 6700 XT) and with Intel it
  renders in software ([Which GPU do I need?](#which-gpu-do-i-need))
- the `Support Files` folder of your own After Effects 2024, 2026 or 2027 installation (on Windows:
  `C:\Program Files\Adobe\Adobe After Effects 2027\Support Files`; for 2026 and 2027 also the Windows
  folder with `--windows`, see [After Effects 2026](#after-effects-2026-265) and
  [After Effects 2027](#after-effects-2027-270))

The installer shows its plan and asks once. Downloads are checked by SHA-256, and finished parts are
skipped when you run it again. Options: `./install.sh --help`. Update: `git pull`, then
`./install.sh`. Uninstall: `scripts/uninstall.sh` shows what it removes and asks first. With `--shared` it takes only
After Effects out of PremiereNux's prefix. Projects and your own files stay. The same steps by hand:
[docs/manual-installation.md](docs/manual-installation.md).

## Share PremiereNux

Install PremiereNux first and use current versions of both launchers. Close both editors.
From the NuxFX checkout, use a trusted ZIP from your licensed installation, or substitute
`--ae-dir "/path/to/Support Files"`. The ZIP reader accepts a Support Files tree or the
nested AEFT 27 payload and can extract the optional Object Mask models. It skips Setup.

```sh
./install.sh --shared --ae-zip "/path/to/After Effects.zip" --dry-run
./install.sh --shared --ae-zip "/path/to/After Effects.zip"
scripts/nuxlink.py
scripts/launch_ae.sh
```

The PremiereNux configuration supplies the Wine runner, prefix, registry and MediaCore folder.
NuxFX keeps its own settings and logs. Its Direct2D fixes live next to AfterFX.exe.
The shared prefix needs Adobe Desktop Common. Supply a Windows drive with `--windows DIR`
if required. Keep Premiere closed for the first launch of After Effects 27. Shared ZIP installs and
installs without Premiere default to `AEGNUX_FETCH_UCRT=1`. When the prefix still uses Wine's C runtime, NuxFX downloads
a Microsoft redistributable over HTTPS, verifies its SHA-256 and extracts the x64 UCRT with
`cabextract`. It backs up the Wine DLL in system32 and sets per-process Wine overrides.
Use `--windows DIR` for a local System32 copy. Set `AEGNUX_FETCH_UCRT=0` to disable the download.
When editor internet is off, the launcher can use a verified copy from the local Winetricks cache.
If the package is missing, setup stops without trying to connect. Adobe activation is unchanged.

With both editors closed, run `scripts/install_plugin.sh --list`, install a trusted file or
folder with `scripts/install_plugin.sh PATH`, or move an item to a backup with
`scripts/install_plugin.sh --remove NAME`. Supported inputs include .aex bundles, ZIP, AEFT
CEP panels (.zxp), ScriptUI scripts (.jsx and .jsxbin) and .ffx presets. Shared Windows
installers use the PremiereNux helper, which can create a full prefix backup. MediaCore
changes affect both editors. Compatibility and activation depend on the vendor and host.

Run `scripts/build_launch.sh` after updating the native launcher. It reads startup modules and
plug-ins in parallel with initialization and gives playback, display and audio threads scheduling
hints. Use `scripts/doctor.sh` to check whether the CUDA driver can enumerate devices. The GPU
stored in Wine's registry may still be listed when the driver is inaccessible.

Wine's Direct2D compiles the same six shaders for every drawing surface. After Effects 27 asked for
about 1200 compilations in one start, all on its main thread. `scripts/build_shader_cache.sh` builds a
small C library that keeps the results. On the test machine the interface was ready after 9 to 12
seconds, compared with 23 to 24 before, and new panels no longer wait about 70 ms for their shaders.
`install.sh` builds the library when clang with lld or MinGW-w64 is installed. Run the script again
after updating After Effects, or with `--remove` to go back to Adobe's compiler.

Adobe's modules store their sections at positions that Linux cannot map. Wine therefore read them into
memory at every start, about 2.4 GB on After Effects' main thread. `scripts/build_launch.sh` builds a C
library and a program that keep a copy which can be mapped, in `~/.local/share/aegnux/cache/images`. The
copy is made when After Effects closes, from the modules that this session loaded, so the second start is
the first to use it. Adobe's files are not changed, and a changed module gets a new copy. Delete the folder
at any time while After Effects is closed, or set `AEGNUX_IMAGE_CACHE_MB=0`.
`~/.local/share/aegnux/lib/nuxfx-images --verify ~/.local/share/aegnux/cache/images` compares all copies
with the modules.

After Effects redraws panels in part, with Direct2D layers that Wine does not have: buttons, search fields
and values disappeared from panels during playback, and round buttons were drawn wrong. Wine also spent 10 to
16 ms on the inside of each motion path that After Effects only draws as a line, several times for each step of the
time ruler.
`scripts/build_d2d1.sh` builds a small C library (`scripts/tools/d2d1_layers.c`) that adds what is missing.
It also leaves out that work until the inside is needed, which shows the picture about four times sooner while
you drag over cached frames. It goes into After Effects' folder as `d2d1.dll`, next to Wine's own as `nuxfx_d2d1.dll`. `install.sh` runs
it when clang with lld or MinGW-w64 is installed. Run it again after updating the Wine runner, or with
`--remove` to go back to Wine's Direct2D.

`scripts/build_launch.sh` also builds some smaller improvements, which work without any setup:

- Disabled menu entries are drawn once, in grey, without the white shadow of Wine that doubles the letters in a
  dark menu.
- After Effects draws each panel through its own swapchain, about 30 in one start. NVIDIA's driver needs
  20 to 50 ms for each. A Vulkan layer in C prepares spare ones on another thread while After Effects
  loads, which took this from about 800 ms to 40 ms on After Effects' main thread.
- Adobe's crash reporter, which does not work under Wine, no longer holds up every start for a second.
- During its first 30 seconds After Effects goes before other applications for processor time and disk access.

The first start after a boot has to read After Effects from the disk. Half a minute after such a start, a
list of the pages that were needed is written to `~/.local/share/aegnux/cache/startup.pages`, and the next
one reads them ahead. The list covers After Effects, its plug-ins, Wine and the module cache, not your
projects. A new list is made after updates.

With all of this, the interface of After Effects 27 was ready about 7 seconds after the launch on the test
machine, and about 8 seconds with its files out of memory. The [configuration
reference](docs/configuration.md) has a switch for each part.

For effects that cannot render in real time, set `AEGNUX_CACHE_BEFORE_PLAYBACK=1` in
`~/.config/aegnux/aegnux.conf`. Select a short work area and press Space. After Effects fills
the preview cache before playing, which can delay the first frame. Set it to `0` for immediate
playback. The [configuration reference](docs/configuration.md) describes the native options.

To try PremiereNux's frame library with NVIDIA,
enable `AEGNUX_CUDA_CACHE=1` or `AEGNUX_GL_UPLOAD=1` in `~/.config/aegnux/aegnux.conf`.
Both switches are experimental. Disable them if frames display incorrectly.

Before removing either checkout, close both editors and run `scripts/nuxlink.py --unlink`.
Keep the shared prefix and runner while either editor uses them.

## What works

| Feature | Status |
|---|---|
| Composition panel and CUDA acceleration | Works |
| AMD GPUs (RX 6700 XT measured) | Advanced 3D works through the OpenCL shim, and GPU effects render in OPENCL mode (all 40 tested effects, identical to software; the shim also downgrades one ROCm compiler error in Adobe's kernel source). DIRECTX mode is not usable beyond the first few renders of a session - see [technical note 18](docs/technical-note.md#18-amd-radeon-rx-6700-xt-real-hardware-december-2026). Intel GPUs: software rendering ([Which GPU do I need?](#which-gpu-do-i-need)) |
| Advanced 3D renderer: cameras, lights, shadows, extruded text, up to 1920x1080 | Works (NVIDIA) |
| Classic 3D renderer and Direct3D 11 windows | Works |
| 40 common effects, rendered with CUDA and in software | Work |
| X11 and Wayland sessions | Work (Wayland through XWayland; tested on KDE Plasma's KWin and on sway) |
| RAM preview | Works: real-time playback with sound, and as in After Effects itself the blue playhead stays put while a red preview-time needle follows the picture and the playhead jumps to the stop frame |
| Warp Stabilizer VFX | Works |
| Import, export, expressions | Work: H.264 (MP4 with audio), AVI, AIFF and TIFF sequence export; PNG, JPEG, TIFF, PSD, EXR, ProRes, HEVC, WAV and MP3 import; expressions; saving and reopening projects |
| Roto Brush, Content-Aware Fill | Work: a stroke makes the matte and propagates it to the other frames (15 frames in about a minute), and Content-Aware Fill removed the object from them in about a minute. The panel keeps the text "Initializing FastMask2ImgEncoder" |
| Cinema 4D renderer | Does not work |

Verified on Ubuntu 24.04, Debian 13, Fedora 44, Arch Linux and openSUSE Tumbleweed, with Wine TkG
staging 11.12, DXVK 3.0.1, vkd3d-proton 3.0.1 and Mesa 25.2.8. The host-driver route was verified on bare
AMD hardware (CachyOS, Radeon RX 6700 XT, Mesa 26.3.2; [technical note 18](docs/technical-note.md#18-amd-radeon-rx-6700-xt-real-hardware-december-2026)).
What was tested, and how: [docs/tests.md](docs/tests.md).

The Wine runner is the newest Wine TkG staging build of [Kron4ek/Wine-Builds](https://github.com/Kron4ek/Wine-Builds):
`install.sh` looks it up on GitHub every time it runs and checks the download against the SHA-256 that GitHub publishes
for it, so running `./install.sh` again moves an install to a newer build (and updates its Wine prefix). Two fixes in
Wine's Direct2D that After Effects needs are patched into each build ([patches-wine](patches-wine),
`scripts/patch_wine_d2d1.sh`); they are found by the code they change, and `install.sh` and `scripts/doctor.sh` say so
when a future build differs. `AEGNUX_WINE_VERSION=11.23 ./install.sh` keeps a fixed version. After Effects 2024 was
verified with 11.12 and has not run on a newer build yet; `AEGNUX_WINE_VERSION=11.12 ./install.sh` keeps that build.

### After Effects 2027 (27.0)

For a local AEFT package, see [extracting Support Files from a ZIP](nuxlink/README.md#after-effects-2027-packages).


The installer takes the files of After Effects 2027 like those of 2026: with `--windows`, Adobe Desktop Common and the
machine learning models of Roto Brush (`Common Files/Adobe/After Effects/27.0`, 885 MB), and Microsoft's
`vcruntime140_1.dll` next to AfterFX.exe. Under Wine, version 27 stopped at three places before its window was usable,
and `./install.sh` handles all three ([technical note](docs/technical-note.md#16-after-effects-27-three-stops-at-the-start-december-2026)):

- **Display surface.** With both its DirectX and its OpenGL display off, as NuxFX runs 2024 and 2026, After Effects 27
  finds no display surface and stops at the start. `scripts/ae_prefs.sh` keeps its OpenGL surface on and sends the frames
  of the Composition, Layer and Footage panels through After Effects' software path ("Display Acceleration Disabled", as
  in 2026); the hardware path shows black frames under Wine.
- **Direct2D.** Wine's `d2d1.dll` reads a null pointer while After Effects 27 draws its first window (a path whose
  triangulation failed is streamed through a geometry group). `scripts/patch_wine_d2d1.sh` fixes it in the runner; the
  source patch is [`patches-wine/0002`](patches-wine/0002-d2d1-reset-the-figure-count-with-the-figures.patch).
- **C runtime.** About ten seconds after the start, After Effects 27 dies in Wine's builtin `ucrtbase.dll`. The installer
  copies Microsoft's `ucrtbase.dll` of the Windows installation into the prefix's `system32` and loads it for
  `AfterFX.exe` only. Without a Windows installation it downloads Microsoft's redistributable and checks its SHA-256.

Tested on Arch Linux (the Direct3D 12 route) with After Effects 27.0, Wine 11.23, DXVK 3.0.1, vkd3d-proton 3.0.1 and Mesa
25.2.8, on an install that `./install.sh` made from scratch:

| Feature | Status |
|---|---|
| Composition panel (software display path) and CUDA | Works (`tests/run_ae_viewer_test.sh`) |
| Advanced 3D: camera, point lights, an Environment light with shadows, extruded text, 1920x1080 | Works (the screenshot at the top) |
| 40 common effects, in CUDA and in software mode | Work (`tests/run_ae_effects_test.sh`) |
| Text layers in After Effects' default font (Myriad Pro) | Work (`tests/run_ae_text_test.sh`) |
| Import (H.264, HEVC, ProRes, PNG, JPEG, TIFF, EXR, PSD, WAV, MP3), expressions, saving and reopening, export to H.264 (MP4 with AAC), AVI, AIFF and a TIFF sequence | Work (`tests/run_ae_features_test.sh`) |
| Startup scripts (ExtendScript, `app.scheduleTask`), which the tests drive After Effects with | Work |
| Third-party `.aex` effects in the MediaCore folder | Load (164 non-Adobe effects listed); 19 of the first 20 applied and rendered: Cryptomatte, EXtractoR, IDentifier and Cycore's CC effects (`tests/run_ae_plugins_test.sh`; the 20th, Cineware, applies only to Cinema 4D layers) |
| Without CUDA (the setup of an AMD or Intel GPU, tested with CUDA hidden): Composition panel, 40 effects, import and export | Work, in software mode; Advanced 3D is unavailable |
| Roto Brush, Content-Aware Fill, RAM preview, Wayland | Not tested with 2027 yet |

### After Effects 2026 (26.5)

The installer also takes the files of After Effects 2026 (`./install.sh --help` shows
`--windows`, the Windows folder that also holds Adobe Desktop Common and the machine learning models of Roto Brush,
`Common Files/Adobe/After Effects/26.5`, 700 MB). It puts the `vcruntime140_1.dll` of Microsoft's Visual C++ 14.44
redistributable (a pinned download, checked against its SHA-256) next to AfterFX.exe: with Wine's own copy the Photoshop
engine of After Effects 26 fails. Tested on Arch Linux with Wine 11.17, DXVK 3.0.1, vkd3d-proton 3.0.1 and Mesa 25.2.8
(an install moved to Wine 11.23 by `./install.sh` passes the Composition panel test too):

| Feature | Status |
|---|---|
| Composition panel (software display), CUDA, Advanced 3D (cameras, lights, shadows, 1920x1080), text | Work |
| 40 common effects, in CUDA and in software mode | Work |
| RAM preview (also 4K, 120 s), X11 and Wayland (sway, KWin) | Work |
| Warp Stabilizer VFX | Works |
| H.264 (MP4 with audio), AVI, AIFF, PNG, TIFF and Photoshop sequence export | Work |
| Photoshop-engine effects (Vibrance, Brightness & Contrast in software mode) | Work (the `vcruntime140_1.dll` above) |
| Roto Brush (Object Matte), Content-Aware Fill | Work: a stroke makes the matte and propagates it to the other frames, and "Generate Fill Layer" writes its fill frames and fills the hole (needs the machine learning models above and dzn patch 28) |
| Without CUDA (tested with CUDA hidden, on an install moved to Wine 11.23): Composition panel, 40 effects, import and export | Work, in software mode; Advanced 3D is unavailable |

![After Effects 2026 on Linux: Roto Brush with the Object Matte effect, the matte of the first frame in the Composition panel and the stroke on the Layer panel](docs/screenshots/after-effects-2026-roto-brush-stroke.png)

*Roto Brush (Object Matte): one stroke on the disc of a test clip makes the matte of the first frame.*

![After Effects 2026 on Linux: the matte after the propagation to the other frames](docs/screenshots/after-effects-2026-roto-brush-propagated.png)

*The propagation follows the disc over the next frames (the centre of the matte moves from x = 170 to x = 220 px in 6 frames).*

![Content-Aware Fill in After Effects 2026: the frame of the clip with the disc, and the same frame with the fill layer that After Effects wrote](docs/screenshots/after-effects-2026-content-aware-fill.png)

*Content-Aware Fill: the frame with the disc (left) and the same frame with the fill layer that "Generate Fill Layer" wrote (right).*

## Screenshots

After Effects 2027 (27.0) is at the top of this page. After Effects 2026 (26.5) with the same kind of Advanced 3D scene
(Roto Brush and Content-Aware Fill are in the section above):

![Adobe After Effects 2026 on Linux: an Advanced 3D composition with extruded text, two point lights and an Environment light with shadows; fastfetch and the Wine version in the terminal](docs/screenshots/after-effects-2026-advanced-3d.png)

*After Effects 2026 (26.5): the Advanced 3D renderer, 1920x1080, with the terminal of the same session.*

After Effects 2024 under Wine on an X11 desktop (Openbox on a private X server) and in a KDE Plasma Wayland session:

![Adobe After Effects 2024 on Linux: an Advanced 3D composition with extruded text, two point lights and an Environment light with shadows; fastfetch and the Wine version in the terminal](docs/screenshots/after-effects-advanced-3d.png)

*After Effects 2024 (24.6.2): the Advanced 3D renderer.*

![After Effects 2024 on Linux: a 1080p title composition with shape layers, text and a Glow effect](docs/screenshots/after-effects-title.png)

*A 1080p title composition with shape layers, text and a Glow effect (Openbox, X11).*

![After Effects 2024 on KDE Plasma (Wayland): an Aurora composition of gradient ramps, fractal noise and a blur, with Konsole and fastfetch](docs/screenshots/after-effects-kde-plasma.png)

*KDE Plasma 5.27 on Wayland (KWin, XWayland): an "Aurora" composition made of gradient ramps, fractal
noise and a blur. Konsole shows `echo $XDG_SESSION_TYPE` (wayland) and fastfetch.*

### AMD Radeon (measured on an RX 6700 XT)

After Effects 2024 (24.6.2) on CachyOS Linux, Radeon RX 6700 XT (Mesa RADV/radeonsi, ROCm OpenCL),
Hyprland/Wayland through XWayland, Wine TkG 11.12 — the Advanced 3D renderer included
([technical note 18](docs/technical-note.md#18-amd-radeon-rx-6700-xt-real-hardware-december-2026)):

![After Effects 2024 on AMD Radeon RX 6700 XT: two tilted 3D solids in the Composition panel, Advanced 3D renderer selected, timeline and layers below](docs/screenshots/amd-after-effects-advanced3d.png)

*Full After Effects window on the RX 6700 XT: an Advanced 3D composition (tilted solids, Active Camera) in the Composition panel (Xvfb capture).*

![Extruded 3D text rendered by the Advanced 3D (Calder) renderer on an AMD Radeon RX 6700 XT](docs/screenshots/amd-advanced3d-text.png)

*Advanced 3D extruded text (scene test frame).*

![An Environment-light shadow from the Advanced 3D scene test on AMD](docs/screenshots/amd-advanced3d-shadow.png)

*Advanced 3D Environment-light shadow (scene test frame).*

![Terminal output on the AMD test machine: lspci and Vulkan/OpenCL device lines for the Radeon RX 6700 XT, the OpenCL (AMD) section of scripts/doctor.sh, the GPUSniffer result and the viewer test PASS line](docs/screenshots/amd-terminal-proof.png)

*The same machine, from the terminal: GPU and driver lines, `doctor.sh` (AMD sections), GPUSniffer result 801 and the viewer test PASS.*

## FAQ

### Does Adobe After Effects run on Linux?

Yes, with NuxFX. It runs After Effects 2024 (24.6.2), 2026 (26.5) and 2027 (27.0) through Wine. The
Composition panel, CUDA acceleration, the Advanced 3D renderer, RAM preview and 40 tested effects
work, in 2026 Roto Brush and Content-Aware Fill, and third-party `.aex` plugins load from Adobe's
shared plugin folder. The Cinema 4D renderer does not.

### How do I install After Effects on Linux?

Clone this repository and run `./install.sh` (see [Quick start](#quick-start)). It installs the system
packages, Wine, DXVK, vkd3d-proton, the CUDA bridge and your After Effects files, and ends with
`scripts/doctor.sh`. Nothing is compiled: the patched Mesa (Vulkan and OpenGL driver) is downloaded as
a prebuilt package from this project's releases, checked by SHA-256, and built from source only when no
package fits your system. You provide the files of your own licensed After Effects 2024, 2026 or 2027.

### Does NuxFX include After Effects or a license?

No. NuxFX contains no Adobe software and does not change Adobe's licensing or activation. You need
your own licensed copy of After Effects 2024, 2026 or 2027. NuxFX itself is free software (GPL-3.0-or-later).

### Does it work on Wayland?

Yes. After Effects runs through Wine's X11 driver, which is XWayland on a Wayland desktop (GNOME,
KDE Plasma, sway, Hyprland), so there is nothing to configure. It was tested on KDE Plasma's KWin
and on sway (`tests/run_ae_wayland_test.sh`); GNOME was not tested. Wine's own Wayland driver is not
recommended. [Details](docs/wayland.md).

### Which GPU do I need?

An NVIDIA GPU with a current driver gives CUDA acceleration and the Advanced 3D renderer, which needs CUDA.

An AMD GPU has no CUDA. `install.sh` then skips the CUDA bridge and installs the ROCm OpenCL ICD (system package)
plus a small OpenCL shim (`scripts/opencl_shim`, built into the After Effects folder): Wine's `opencl.dll` thunk
shows After Effects the ROCm device, and the shim supplies the D3D11 interop queries GPUFoundation needs, which is
what lets the **Advanced 3D renderer open on AMD** - camera, lights, shadows and extruded text all verified on an
RX 6700 XT ([technical note 18](docs/technical-note.md#18-amd-radeon-rx-6700-xt-real-hardware-december-2026)). Two
one caveat remains, measured: the DIRECTX mode that `ae_prefs.sh` enables with `GF.ForceDirectXCompute = 1`
produces frames only for the first few renders of a session before the DirectX device dies (verified by reordering
the effects test - the failures follow the position, not the effect). It is not needed: in OPENCL mode all 40 tested
effects render identical to software, once the shim downgrades the one ROCm compiler error in Adobe's kernel source
(`Memory.cl`'s incompatible-pointer-types, an error on ROCm and a warning on the Windows AMD driver) - see
[technical note 18](docs/technical-note.md#18-amd-radeon-rx-6700-xt-real-hardware-december-2026). In software mode
everything renders on the CPU. An Intel GPU has no OpenCL route here and renders in software only (the
hidden-CUDA measurements of [technical note 17](docs/technical-note.md#17-amd-and-intel-gpus-december-2026) were made
on the NVIDIA machine with `AEGNUX_DISABLE_CUDA=1`). `scripts/doctor.sh` names the GPU that Wine shows to After
Effects and checks the ICD and the shim. After Effects 26 and 27 also contain a DirectX (Direct3D 12) GPU mode, but
they do not offer it here.

### Which Linux distributions are supported?

Ubuntu 24.04, Debian 13, Fedora 44, Arch Linux and openSUSE Tumbleweed are verified: a fresh image,
`./install.sh --yes`, a clean `scripts/doctor.sh` and four tests passing. Other releases and
derivatives (Linux Mint, Pop!_OS, Manjaro, Rocky, Alma, ...) use the same four package families (apt,
dnf, pacman, zypper) but were not verified.

### Does it run on a PC with a native GPU driver?

The five verification runs used one NVIDIA GPU that the system reaches through Direct3D 12, with
Mesa's Dozen (dzn) Vulkan driver and the patches in [`patches/`](patches). On a machine with a native
driver the installer takes another route: it skips dzn and the Mesa packages and uses the host's Vulkan
and OpenGL drivers and `libcuda`. That route has been run on bare AMD hardware (Radeon RX 6700 XT,
host-driver route with the ROCm OpenCL shim; [technical note 18](docs/technical-note.md#18-amd-radeon-rx-6700-xt-real-hardware-december-2026)
and the screenshots under [AMD Radeon](#amd-radeon-measured-on-an-rx-6700-xt)); on bare NVIDIA hardware it is still
untested. Reports are welcome; attach the output of `scripts/doctor.sh`.

### Which After Effects versions work?

NuxFX targets After Effects 2024 (24.6.2), 2026 (26.5) and 2027 (27.0). Other versions were not tested.

### How is NuxFX related to AEGNUX?

NuxFX is based on AEGNUX and keeps its folder layout (`~/.local/share/aegnux`) and `aegnux` naming.
This repository contains an installer for five distributions, a Mesa patch series for GPU
acceleration, X11 and Wayland handling, a health check (`scripts/doctor.sh`) and automated tests.

### After Effects crashes when memory use is high. What can I do?

Check `vm.max_map_count`. Some distributions ship the old default of 65530, a likely cause.
`scripts/doctor.sh` warns below 1048576 and the installer raises it. A crash with nearly full memory
was not reproduced: a 4K, 120 s comp previewed until the RAM cache was full (9.7 GB on a 24 GB
machine) played at real time and After Effects stayed up (`tests/run_ae_ram_preview_heavy_test.sh`).
More: [docs/troubleshooting.md](docs/troubleshooting.md).

### What does not work yet?

The Cinema 4D renderer (it needs Maxon's `cineware.dll`), sharing images between CUDA and Direct3D, and imported 3D models (not tested). On AMD, effects in DIRECTX mode stop producing frames after the first few renders of a session ([technical note 18](docs/technical-note.md#18-amd-radeon-rx-6700-xt-real-hardware-december-2026)); OPENCL and software modes render. Intel GPUs render in software. Bare NVIDIA hardware was not tested.
The full list: [docs/known-issues.md](docs/known-issues.md).

## Documentation

- [How it works](docs/how-it-works.md): Wine, DXVK, vkd3d-proton, CUDA, Mesa dzn and the two GPU routes
- [Configuration](docs/configuration.md): every `AEGNUX_*` setting
- [Troubleshooting](docs/troubleshooting.md): symptoms, causes and fixes
- [After Effects on Wayland](docs/wayland.md)
- [Tests](docs/tests.md), [known issues](docs/known-issues.md), [technical notes](docs/technical-note.md)
- [Contributing](CONTRIBUTING.md): patches, scripts, tests, bug reports, repository layout

## Credits and license

NuxFX is based on [AEGNUX](https://github.com/relativemodder/aegnux) by relativemodder (GPL-3.0),
which is inspired by [AeNux](https://github.com/cutefishaep/AeNux) by cutefish. It builds on
[Wine](https://www.winehq.org/) (TkG builds by [Kron4ek](https://github.com/Kron4ek/Wine-Builds)),
[DXVK](https://github.com/doitsujin/dxvk),
[vkd3d-proton](https://github.com/HansKristian-Work/vkd3d-proton),
[nvidia-libs](https://github.com/SveSop/nvidia-libs) and [Mesa](https://www.mesa3d.org/).

NuxFX is free software under the GNU General Public License, version 3 or later
(GPL-3.0-or-later): see [LICENSE](LICENSE) and [NOTICE](NOTICE) (Mesa and its dzn driver are
MIT-licensed). Adobe and After Effects are trademarks of Adobe. NuxFX is not affiliated with Adobe.
Running After Effects requires your own license from Adobe.

## Nux Control

For an optional local MCP server, CLI, CSS and preview memory profiles, use the
[Nux Control installer and guide](https://github.com/BuggingDev/PremiereNux/tree/main/control)
in the PremiereNux checkout. For a standalone NuxFX prefix run the following from NuxFX with both checkouts side by side.

```sh
( . scripts/common.sh && ../PremiereNux/control/install.sh "$WINEPREFIX" )
```

Open Window > Extensions > Nux Control to allow trusted local clients to run arbitrary ExtendScript for this session.
Use `nux ae inspect` to check the connection. Set `preview { --memory-mb: 4096; }` in
`~/.config/nuxcontrol/ae.css` for a 4096 MiB preview budget at the next launch. Remove the rule to restore automatic sizing.

For native colors, append [Dusk](https://github.com/BuggingDev/PremiereNux/blob/main/control/examples/dusk.css)
to `ae.css` and restart. The Direct2D layer remaps matching solid brushes and clears across the editor,
including any graphics using those colors. Remove the rules for color-critical work. Browser CSS applies
inside Nux Control. Native widgets have no browser layout tree.
