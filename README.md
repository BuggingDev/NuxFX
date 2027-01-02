<div align="center">

<img src="assets/readme/icon.svg" alt="" width="76">

# NuxFX

Adobe After Effects on Linux with Wine.

[![NuxLink tests](https://github.com/BuggingDev/NuxFX/actions/workflows/nuxlink.yml/badge.svg?branch=main)](https://github.com/BuggingDev/NuxFX/actions/workflows/nuxlink.yml)
[![Release](https://img.shields.io/github/v/release/BuggingDev/NuxFX?color=9999ff)](https://github.com/BuggingDev/NuxFX/releases/latest)
[![License](https://img.shields.io/badge/license-GPL--3.0--or--later-9999ff)](LICENSE)
[![Discord](https://img.shields.io/badge/Discord-Join_us-5865F2?logo=discord&logoColor=white)](https://discord.gg/AuFs3x7EZC)

<a href="#quick-start"><img src="assets/readme/install.svg" alt="" width="16"> Install</a> &nbsp;&nbsp; <a href="#screenshots"><img src="assets/readme/photos.svg" alt="" width="16"> Screenshots</a> &nbsp;&nbsp; <a href="nuxlink/README.md"><img src="assets/readme/link.svg" alt="" width="16"> NuxLink</a> &nbsp;&nbsp; <a href="GUIDE.md"><img src="assets/readme/guide.svg" alt="" width="16"> Guide</a>
<br><sub><a href="https://github.com/BuggingDev/PremiereNux/tree/main/control">Let your agent use Adobe apps on Linux</a></sub>

</div>

<p align="center">
<a href="docs/screenshots/after-effects-2027-advanced-3d.png"><img src="docs/screenshots/after-effects-2027-advanced-3d.png" alt="After Effects 2027 with extruded type, two point lights and environment shadows" width="100%"></a>
<br><sub>After Effects 27.0 on Arch Linux · Wine 11.23 · Advanced 3D</sub>
</p>

## The easy way: NuxApps

<a href="https://github.com/BuggingDev/AdobeNuxApp"><img src="assets/readme/nuxapps.png" alt="NuxApps installs, updates and opens both editors from one window" width="100%"></a>

[NuxApps](https://github.com/BuggingDev/AdobeNuxApp) is our launcher. It downloads NuxFX for you, installs it, keeps it up to date and manages plug-ins. Paste this into a terminal once:

```sh
curl -fsSL https://raw.githubusercontent.com/BuggingDev/AdobeNuxApp/main/get.sh | sh
```

It takes a few seconds, builds nothing and does not use `sudo`. No terminal? Download `nuxapps` from the [latest release](https://github.com/BuggingDev/AdobeNuxApp/releases/latest), allow it to run in its file properties, and open it.
Open **NuxApps** from your applications menu and press **Get NuxFX**. Prefer the terminal? Continue with the quick start.

## Quick start

Already use PremiereNux? Close both editors and [reuse its Wine prefix](GUIDE.md#share-premierenux).
Run `./install.sh --shared --ae-zip "/path/to/After Effects.zip"` from this checkout.
In NuxApps, use **Set up shared** on the **Setup** page.

Bring the `Support Files` folder from a licensed Windows installation of **After Effects 2024, 2026 or 2027**.
For 2026 and 2027, keep the Windows drive mounted for the shared Adobe files and runtime.
You’ll need x86-64 Linux and about 10 GB free.

```sh
git clone https://github.com/BuggingDev/NuxFX.git
cd NuxFX
./install.sh
```

Review the plan before confirming. Start **After Effects (NuxFX)** from your applications menu.

[2027 requirements](GUIDE.md#after-effects-2027-270) · [GPU support](GUIDE.md#which-gpu-do-i-need) · [Influx](INFLUX.md) · [FAQ](GUIDE.md#faq)

## Tested configurations

| Version | Checked on Linux |
| --- | --- |
| **2027** · 27.0 | Advanced 3D, 40 effects, H.264 export and [NuxLink](nuxlink/README.md) on 27.0.1 |
| **2026** · 26.5 | Roto Brush propagation and Content-Aware Fill |
| **2024** · 24.6.2 | Advanced 3D, text and shape layers, including tests on a Radeon RX 6700 XT |

The 2027 Composition panel uses software display. RAM preview, Wayland and Roto Brush still need verification on that release.
[Test results](GUIDE.md#what-works) · [Known issues](docs/known-issues.md)

## Screenshots

<details>
<summary>After Effects 2026 · Roto Brush, Content-Aware Fill and Advanced 3D</summary>

<p align="center">
<a href="docs/screenshots/after-effects-2026-roto-brush-stroke.png"><img src="docs/screenshots/after-effects-2026-roto-brush-stroke.png" width="48%" alt="Initial stroke"></a>
<a href="docs/screenshots/after-effects-2026-roto-brush-propagated.png"><img src="docs/screenshots/after-effects-2026-roto-brush-propagated.png" width="48%" alt="Propagated matte"></a>
<br><sub>Initial stroke &nbsp; · &nbsp; Propagated matte</sub>
</p>

<p align="center">
<a href="docs/screenshots/after-effects-2026-content-aware-fill.png"><img src="docs/screenshots/after-effects-2026-content-aware-fill.png" width="48%" alt="Content-Aware Fill"></a>
<a href="docs/screenshots/after-effects-2026-advanced-3d.png"><img src="docs/screenshots/after-effects-2026-advanced-3d.png" width="48%" alt="Advanced 3D"></a>
<br><sub>Content-Aware Fill &nbsp; · &nbsp; Advanced 3D</sub>
</p>

</details>

<details>
<summary>After Effects 2024 · Compositions and KDE Plasma</summary>

<p align="center">
<a href="docs/screenshots/after-effects-advanced-3d.png"><img src="docs/screenshots/after-effects-advanced-3d.png" width="48%" alt="Advanced 3D"></a>
<a href="docs/screenshots/after-effects-title.png"><img src="docs/screenshots/after-effects-title.png" width="48%" alt="Title composition"></a>
<br><sub>Advanced 3D &nbsp; · &nbsp; Title composition</sub>
</p>

<p align="center">
<a href="docs/screenshots/after-effects-kde-plasma.png"><img src="docs/screenshots/after-effects-kde-plasma.png" width="97%" alt="KDE Plasma on Wayland"></a>
<br><sub>KDE Plasma on Wayland</sub>
</p>

</details>

<details>
<summary>AMD Radeon RX 6700 XT · Scene and diagnostics</summary>

<p align="center">
<a href="docs/screenshots/amd-after-effects-advanced3d.png"><img src="docs/screenshots/amd-after-effects-advanced3d.png" width="48%" alt="3D solids"></a>
<a href="docs/screenshots/amd-advanced3d-text.png"><img src="docs/screenshots/amd-advanced3d-text.png" width="48%" alt="Extruded text"></a>
<br><sub>3D solids &nbsp; · &nbsp; Extruded text</sub>
</p>

<p align="center">
<a href="docs/screenshots/amd-advanced3d-shadow.png"><img src="docs/screenshots/amd-advanced3d-shadow.png" width="48%" alt="Environment shadow"></a>
<a href="docs/screenshots/amd-terminal-proof.png"><img src="docs/screenshots/amd-terminal-proof.png" width="48%" alt="GPU and viewer checks"></a>
<br><sub>Environment shadow &nbsp; · &nbsp; GPU and viewer checks</sub>
</p>

</details>

## Community

<a href="https://discord.gg/AuFs3x7EZC"><img src="assets/readme/discord.png" alt="Join us on Discord" width="100%"></a>

Based on [AEGNUX](https://github.com/relativemodder/aegnux). Adobe software and licenses are not included.
[Documentation](GUIDE.md#documentation) · [Credits](GUIDE.md#credits-and-license)
