# NuxLink for After Effects

[NuxLink in PremiereNux](https://github.com/BuggingDev/PremiereNux/tree/main/nuxlink)
sends a selection to this ScriptUI panel, preserving the original media and relative
layer timing. In a shared Wine prefix the composition can stay
[live in Premiere](https://github.com/BuggingDev/PremiereNux/tree/main/nuxlink#live-link) without a render. After
Effects takes the clips by itself, also in the background and with this panel closed. (In the
background this needs the library of `scripts/build_d2d1.sh`; without it, click the window of After Effects once.) Otherwise a new render updates the linked item in Premiere. NuxFX can [reuse PremiereNux's Wine prefix](../GUIDE.md#share-premierenux)
or pair existing standalone installations. No server is required.

For an optional importer in both editors, see [Influx](../INFLUX.md).

## Host compatibility

Premiere and After Effects can use different release years. The Premiere panel
targets Premiere Pro CC 7.0 and later while CEP and ExtendScript remain available.
Older releases are experimental. See [tested workflows](https://github.com/BuggingDev/PremiereNux/blob/main/nuxlink/README.md#tested-workflows).

The After Effects panel uses ScriptUI and the render queue without a version check.
If a composition does not open automatically, open it in the Project panel.
Use Lossless AVI when the queue has no H.264 template. On Premiere versions
without relinking, replace the timeline clip with the newly imported bin item.

## Pair and share effects

Install both applications. Keep the two repositories side by side and close the editors.
In a shared prefix, run `scripts/nuxlink.py` from NuxFX to pair just the panels.
Both hosts already see the same MediaCore and vendor folders.

For two standalone prefixes, run from the NuxFX checkout.

```sh
scripts/nuxlink.py --plugins both --dry-run
scripts/nuxlink.py --plugins both
```

The first command previews the plan. Use `--premiere-repo PATH` to locate another checkout.
Open **Window > Extensions > NuxLink** in Premiere and **Window > NuxLink.jsx** in After
Effects. [Clip transfer, publishing and troubleshooting](https://github.com/BuggingDev/PremiereNux/blob/main/nuxlink/README.md).

| Option | Effect |
| --- | --- |
| No plug-in flags | Pair panels without adding effect links |
| `--cep4` | Also link the panel under CEPServiceManager4 for a custom Premiere CC 7.x installation |
| `--plugins premiere` | Share Premiere's eligible MediaCore effects with After Effects |
| `--plugins ae` | Share After Effects' eligible MediaCore effects with Premiere |
| `--plugins both` | Share missing effects in both directions |
| `--boris` | Also link Premiere's BorisFX application folders matching `Program Files/BorisFX/* Adobe` into After Effects |
| `--unlink` | Remove links created by the tool, preserving originals and rendered media |

Share only trusted effects. Links are writable in both directions. Manage the originals in
their source prefix, and close both editors before installing, removing or upgrading a suite.
Re-run pairing to discover new bundles. Unlink before moving or uninstalling either checkout.
Unlinking disconnects the `C:\NuxLink` paths until you pair again. Save renders separately
before permanent removal.

Between standalone prefixes the tool shares top-level folders containing `.aex` effects and standalone `.aex` files.
It skips mixed Premiere importer bundles containing `.prm`, symbolic links and name conflicts.
The host still decides whether an effect loads. Vendor dependencies, installer registry entries,
licenses, CEP and UXP extensions and effect parameters are separate. Use the vendor installer
in the target prefix if required. Pairing does not change activation or copy user settings.

The default config files are `~/.config/aegnux/aegnux.conf` and
`~/.config/premierenux/premierenux.conf`. Override with `AEGNUX_CONFIG`, `PRNUX_CONFIG`,
`AEGNUX_PREFIX`, `PRNUX_PREFIX`, `AE_DIR` or `NUXLINK_HOME`. Use a private local workspace.
The workspace holds the managed link list, drive mappings, source paths, job requests and
renders. Each prefix must have normal Wine drive mappings including Z: for the Linux root.

## Render notifications

The After Effects panel reads request headers for its list and loads layer details only
when opening a composition. Once a render finishes, it writes a completion marker with
the byte count and updates a small local file named `latest.txt` in the jobs folder.
Premiere uses that file to detect changes. If publishing the notification fails, the
completed render remains available through **Import finished renders**.

## After Effects 2027 packages

If your local ZIP contains an AEFT 27 payload, inspect it first. The second command below
extracts **Support Files** into a new directory. Substitute your own archive and Windows root.

```sh
scripts/ae_payload.py "/path/to/After.Effects.2027.zip"
scripts/ae_payload.py "/path/to/After.Effects.2027.zip" "$HOME/AE-source/Support Files"
./install.sh --ae-dir "$HOME/AE-source/Support Files" --windows /mnt/windows
```

The helper reads a nested `AdobeAfterEffects27AllTrial.zip` or an archive containing
one Support Files tree. It never runs setup programs. Package extraction alone does not
install Adobe Desktop Common, the Windows runtime, optional models or licenses.
See [the 2027 requirements](../GUIDE.md#after-effects-2027-270).
