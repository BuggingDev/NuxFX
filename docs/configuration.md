# Configuration

Each setting comes from the environment. If it is not set there, it comes from
`~/.config/aegnux/aegnux.conf` (plain `KEY=value` lines; `AEGNUX_CONFIG` points elsewhere). If it
is not there either, the default in `scripts/common.sh` is used. The code and the configuration
keep the `aegnux` name (`AEGNUX_*`, `~/.local/share/aegnux`), as in
[AEGNUX](https://github.com/relativemodder/aegnux), which NuxFX is based on.

| Variable | Default | Meaning |
|---|---|---|
| `AEGNUX_NATIVE_LAUNCH` | `1` | Use the C helper built by `scripts/build_launch.sh` for preference checks, read-ahead, timer slack and scheduling. Existing DXVK and OpenGL environment settings take precedence over the NVIDIA queue defaults. |
| `AEGNUX_SHADER_CACHE` | `1` | Keep compiled interface shaders in `$AEGNUX_HOME/cache/shaders.bin`. Needs the library that `scripts/build_shader_cache.sh` puts next to `AfterFX.exe`. `0` compiles them each time. |
| `AEGNUX_IMAGE_CACHE_MB` | `6144` | Size limit of the module cache in `$AEGNUX_HOME/cache/images`, in MiB. After Effects 27 with the plug-ins of the test machine uses about 1700. `0` turns it off. |
| `AEGNUX_VK_STARTUP` | `1` | On NVIDIA with Wine's X11 driver, load the Vulkan layer from `scripts/tools/vk_startup.c`, which makes panels open faster. `0` turns it off. |
| `AEGNUX_PRESENT_WAIT` | `1` | With Wine's X11 driver, load the Vulkan layer from `scripts/tools/vk_present.c`, which makes sure that the last frame of a panel or dialog reaches the screen. `0` turns it off. |
| `AEGNUX_MENU_TEXT` | `1` | Draw disabled menu entries once, in grey, without the white shadow that Wine puts behind them (`scripts/tools/menu_text.c`). `0` turns it off. |
| `DXVK_CONFIG` | not set | DXVK's own variable. NuxFX adds `d3d11.cachedDynamicResources = c`, which keeps constant buffers in memory that the processor reads quickly, unless your value already sets this option. |
| `AEGNUX_START_BOOST` | `1` | Give After Effects a systemd scope of its own and put it before other applications for processor time and disk access during the first 30 seconds. The desktop itself is not affected. `0` starts it with the usual share. |
| `AEGNUX_CRASH_REPORTER` | `0` | `1` keeps Adobe's crash reporter, which waits about a second at every start. NuxFX turns it off with Adobe's own switch, `DVA_DISABLE_CRASH_REPORTER`. |
| `AEGNUX_PREFETCH_MB` | `64` | Total read-ahead budget in MiB for startup modules and plug-ins. Accepts 0 to 1024. Zero disables it. The worker uses at most one sixteenth of available memory and skips read-ahead below 1 GiB available. Once `$AEGNUX_HOME/cache/startup.pages` exists, the pages in that list are read instead, up to a quarter of the available memory and 3 GiB. |
| `AEGNUX_TIMER_SLACK_NS` | `1` | Timer slack for Wine in nanoseconds. Zero keeps the system setting. |
| `AEGNUX_THREAD_HINTS` | `1` | Apply scheduling hints to the editor and its playback, display and audio threads. Requires Linux pidfds. Timed runs and virtual desktops skip this step. The helper exits with the editor. |
| `AEGNUX_CACHE_BEFORE_PLAYBACK` | unset | Preserve the existing Spacebar setting. Set to `1` to cache the preview range before playing or `0` to start playing immediately. The setting is saved in the After Effects preferences. |
| `AEGNUX_HOME` | `~/.local/share/aegnux` | Data folder |
| `WINE_BIN_DIR` | `$AEGNUX_HOME/runner/bin` | Wine runner. `install.sh` updates the runner there and keeps one you put elsewhere |
| `AEGNUX_WINE_VERSION` | empty | Read by `install.sh` and `doctor.sh`. Empty: the newest Wine TkG staging build of [Kron4ek/Wine-Builds](https://github.com/Kron4ek/Wine-Builds), looked up on GitHub every time `install.sh` runs (running it again updates the runner; without GitHub it takes the tested version, `AEGNUX_WINE_TESTED` in `scripts/common.sh`). A version such as `11.23` pins that build. The download is checked against the SHA-256 that GitHub publishes for it |
| `WINEPREFIX` | `$AEGNUX_HOME/wineprefix` | Wine prefix |
| `AE_DIR` | `$AEGNUX_HOME/AE` | Folder that contains `AfterFX.exe` |
| `AEGNUX_WAYLAND` | `auto` | `auto`: X11 when `DISPLAY` exists (XWayland on a Wayland desktop), Wine's Wayland driver only when it does not. `0`: always X11. `1`: always Wine's Wayland driver (not recommended, see [wayland.md](wayland.md)) |
| `AEGNUX_VULKAN` | `auto` | `dzn`, `system` or `auto` (dzn on the Direct3D 12 route, the host's driver elsewhere) |
| `AEGNUX_D3D12_LIBDIR` | `/usr/lib/wsl/lib` | Where the GPU driver of the Direct3D 12 route installs `libd3d12.so`, `libdxcore.so` and `libcuda.so.1` (`doctor.sh` and `install.sh` look there) |
| `DZN_PREFIX` | `$AEGNUX_HOME/dzn` | dzn install, written by `fetch_prebuilt.sh` (the prebuilt package) or `build_dzn.sh` |
| `AEGNUX_GL_PREFIX` | `$AEGNUX_HOME/mesa-gl` | Install of `scripts/fetch_prebuilt.sh gl` or `scripts/build_gl.sh` (Mesa's EGL and d3d12 OpenGL driver). Used first when it exists on the Direct3D 12 route |
| `AEGNUX_PREBUILT` | `1` | Read by `install.sh` only. `0` builds dzn and the OpenGL driver from source instead of downloading the prebuilt packages (the same as `--build-from-source`) |
| `AEGNUX_PREBUILT_BASE_URL` | the one in `prebuilt/manifest.txt` | Read by `fetch_prebuilt.sh`: download the packages from this URL or local folder (a mirror, offline use). The SHA-256 of every package is still checked |
| `AEGNUX_SYSTEM_GL` | `0` | `1` uses the distribution's OpenGL even when `AEGNUX_GL_PREFIX` exists |
| `AEGNUX_REP_MOVSB` | `0` | `1` keeps glibc's `memcpy` on `rep movsb`. By default, on the Direct3D 12 route, `aegnux_env` sets a glibc tunable that avoids it: with `rep movsb` RAM preview ran at a fifth of real time |
| `AEGNUX_DISABLE_CUDA` | `0` | `1` turns CUDA off for After Effects. It then renders in software and reports Advanced 3D as unsupported. `install.sh` sets it when the host has no `libcuda` (an AMD or Intel GPU) and with `--no-cuda` |
| `AEGNUX_OPENCL` | `1` on an AMD GPU with the ROCm ICD | `0` turns the AMD OpenCL route off: Wine's `opencl.dll` thunk and the ICD pin (`opencl=b`, `OCL_ICD_VENDORS`) are not set, and After Effects renders in software. `install.sh` writes `1` when the host GPU is AMD and the ROCm OpenCL ICD is installed (it installs it as a system package otherwise; `--no-opencl` skips that). Mesa's Rusticl ICD alone does not count: After Effects rejects its platform vendor |
| `AEGNUX_VIRTUAL_DESKTOP` | auto (on in a Hyprland session) | `0` launches After Effects in a plain window. `1` launches it in a Wine virtual desktop (`explorer /desktop=AfterEffects,<focused monitor size>`, 1920x1080 fallback) and `"WxH"` forces that size. On Hyprland the virtual desktop keeps popup menus inside Wine's desktop window: without it every context menu maps as a compositor window and Hyprland drops the main window's fullscreen state the moment a menu opens (measured). See [troubleshooting](troubleshooting.md) |
| `AEGNUX_FORCE_DIRECTX_COMPUTE` | `1` on the AMD OpenCL route | `0` leaves `GF.ForceDirectXCompute` at its `-1` default in the Debug Database. On the AMD route `ae_prefs.sh` sets it to `1`, which is what makes After Effects 2024 offer its DirectX GPU mode on an AMD host at all (effects then render through vkd3d-proton; see [technical note 18](technical-note.md#18-amd-radeon-rx-6700-xt-real-hardware-december-2026)) |
| `AEGNUX_DIRECTX_DISPLAY` | `0` | `1` keeps After Effects' DirectX display, and switches it back on where an earlier start disabled it (the panel stays empty while CUDA is used) |
| `AEGNUX_GL_DISPLAY` | `0` | `1` keeps After Effects 26's OpenGL display surface on (under Wine its Composition, Layer and Footage panels stay black), and After Effects 27's hardware blit path (its frames in those panels stay black) |
| `AEGNUX_SCR_AT_STARTUP` | `0` | `1` leaves After Effects 26's System Compatibility Report on at startup (it opens a box at every start that waits for a click) |
| `AEGNUX_DEFAULT_FONT` | `1` | `0` does not copy After Effects' own `pdfl/Fonts/MyriadPro-Regular.otf` into the prefix's Fonts folder (see the preferences below) |
| `AEGNUX_SOUND_KEEPALIVE` | `auto` | RAM preview breaks on the sound server of the Direct3D 12 route's display stack: its output suspends after five idle seconds and does not resume the audio stream that After Effects opened at its start. `auto`: when an output of the sound server is an RDP sink, `launch_ae.sh` plays a silent stream for as long as After Effects runs (`scripts/sound_keepalive.sh`: `pacat` from `pulseaudio-utils` when it is installed, otherwise `python3` with `scripts/tools/silent_stream.py`), sound included. `0` never, `1` always (for a sound server that behaves the same way). Without both After Effects is told there is no audio device (`doctor.sh` warns) |
| `AEGNUX_AUDIO_DEVICES` | `1` | `0` tells After Effects there is no audio device (`dvaaudiodevice.ForceNoDevices`): it plays no sound and opens no audio stream, RAM preview works |
| `AEGNUX_NULL_AUDIO` | `0` | `1` gives After Effects a silent audio output from a PulseAudio server of its own (`scripts/null_audio.sh`; `launch_ae.sh` starts and stops it, and `aegnux_env` points `PULSE_SERVER` at it) and leaves the machine's sound server alone. Needs `pulseaudio` and `pactl`. `AEGNUX_AUDIO_RUN` moves the folder of that server and of the pid files of `sound_keepalive.sh` |
| `AEGNUX_HIDE_HOME_SCREEN` | `1` | `0` keeps After Effects' Home screen setting. On a first start `ae_prefs.sh` writes a preferences file with the Home screen off |
| `AEGNUX_COACHMARKS` | `1` | `0` switches off the first-start tips (the tests use it) |
| `AEGNUX_SCRIPT_FILE_ACCESS` | `0` | `1` switches on "Allow Scripts to Write Files and Access Network" in After Effects' preferences (`ae_prefs.sh` sets `Pref_SCRIPTING_FILE_NETWORK_SECURITY`). Off by default, as in After Effects; the text and effects tests set it, because their startup script reports its result through a file |
| `AEGNUX_EXTRA_OVERRIDES` | empty | Extra `WINEDLLOVERRIDES` entries |
| `AEGNUX_WINEDEBUG` | errors only | `WINEDEBUG` for After Effects |
| `AEGNUX_APIVER_LAYER` | `0` | `1` enables the optional apiVersion layer (not needed with patch 04) |

## Preferences set by `scripts/ae_prefs.sh`

`launch_ae.sh` runs `ae_prefs.sh` before every start. It is idempotent.

| Setting | Why | Opt out |
|---|---|---|
| `DS.DisableDirectXDisplay = true` (Debug Database) | With CUDA available, After Effects shows Composition panel frames through its DirectX display, which passes images between CUDA and Direct3D 12. The CUDA bridge cannot share those resources, so the panel stayed empty. | `AEGNUX_DIRECTX_DISPLAY=1` |
| `DSEnableOpenGL = false` (Debug Database), After Effects 26 | With the DirectX display off, After Effects 26 draws its Composition, Layer and Footage panels through an OpenGL display surface, and under Wine that surface stays black. The software display works (the viewer says "Display Acceleration Disabled"); rendering with CUDA is not affected. | `AEGNUX_GL_DISPLAY=1` |
| `DSEnableOpenGL = true` and `AEDisplay.ForceCompleteHardwareBlitPipeFailure = true` (Debug Database), After Effects 27 and newer | After Effects 27 has no software display surface: with the DirectX and the OpenGL surface both off it stops at its start ("No valid Surface implementation found. DXEnabled:0, glEnabled:0", then "Crash in progress"). Its OpenGL surface draws the interface under Wine; only the frames of the Composition, Layer and Footage panels stay black, and the second setting sends them through the software path (the viewer says "Display Acceleration Disabled"). | `AEGNUX_GL_DISPLAY=1` (the hardware path) |
| `"show_issues_at_startup": false` (`SCRPriorState.json` in the preferences folder), After Effects 26 and newer | The System Compatibility Report opens at every start and waits for a click. This is what the box "Show System Compatibility Issues" in Preferences > Startup & Repair writes. | `AEGNUX_SCR_AT_STARTUP=1` |
| `dvaaudiodevice.ForceNoDevices = true` (Debug Database), only when the audio plan is `nodevice` | After Effects is told there is no audio device. Set when the sound output is an RDP sink and neither `pacat` nor `python3` is installed, or with `AEGNUX_AUDIO_DEVICES=0`; set back to `false` on every start when it is not needed. | install `python3` (or `pulseaudio-utils`), or `AEGNUX_SOUND_KEEPALIVE=0` |
| `"Show Welcome Screen" = 00` (Prefs) | The HTML Home screen renders as an empty panel that covers the workspace. | `AEGNUX_HIDE_HOME_SCREEN=0` |
| `HKCU\Software\Wine\Drivers` `Graphics` = `x11` or `wayland` | Pins the Wine display driver to the one that `launch_ae.sh` chose for the session (see [wayland.md](wayland.md)). | `AEGNUX_WAYLAND` |
| `drive_c/windows/Fonts/MyriadPro-Regular.otf` in the prefix | After Effects' default font for new text layers is Myriad Pro. Without it in the prefix, After Effects picks a font of its own, and with many fonts installed (Noto) that was `NotoSansSignWriting`, which has no Latin letters: new text looked empty. The file is copied from After Effects' own `pdfl/Fonts` folder. | `AEGNUX_DEFAULT_FONT=0` |
