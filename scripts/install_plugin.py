#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Install a trusted AE effect, script panel, preset, or CEP extension. Close both editors first."""
import argparse
import fcntl
import os
from pathlib import Path
import re
import shutil
import stat
import sys
import tempfile
import xml.etree.ElementTree as ET
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ae_payload import packaged
from nuxlink import CORE, CEP, PANEL

TYPES = {".aex": "MediaCore", ".jsx": "ScriptUI", ".jsxbin": "ScriptUI", ".ffx": "Presets"}


def validate(name):
    if (not name or name.rstrip(" .") != name or any(ord(c) < 32 or c in '<>:"/\\|?*' for c in name)
            or name.casefold() in ("nuxlink.jsx", CEP.name)):
        raise ValueError(f"Invalid or reserved name: {name}")


def unpack(source, scratch):
    with zipfile.ZipFile(source) as archive:
        entries = archive.infolist()
        if len(entries) > 25000 or sum(i.file_size for i in entries) > 4 * 1024**3:
            raise ValueError("Plug-in archive exceeds 25,000 entries or 4 GiB")
        seen = set()
        for entry in entries:
            name = entry.filename.removesuffix("/")
            for part in name.split("/"):
                validate(part)
            if name.casefold() in seen or stat.S_ISLNK(entry.external_attr >> 16):
                raise ValueError(f"Duplicate or linked member: {name}")
            seen.add(name.casefold())
            if not entry.is_dir():
                path = scratch / name
                path.parent.mkdir(exist_ok=True, parents=True)
                with archive.open(entry) as src, path.open("xb") as out:
                    shutil.copyfileobj(src, out)
    children = list(scratch.iterdir())
    return children[0] if len(children) == 1 else scratch


def classify(source, name):
    files = [source] if source.is_file() else list(source.rglob("*"))
    effects = []
    for path in files:
        validate(path.name)
        if path.is_symlink() or not (path.is_file() or path.is_dir()):
            raise ValueError(f"Unsupported file: {path}")
        if path.is_file() and path.suffix.lower() == ".aex":
            with path.open("rb") as f:
                if f.read(2) != b"MZ":
                    raise ValueError(f"Expected a Windows plug-in: {path}")
            effects.append(path)
    if source.is_file():
        kind = TYPES.get(source.suffix.lower())
        if kind and source.stat().st_size:
            return kind, source.name
    else:
        manifest = source / "CSXS/manifest.xml"
        if manifest.is_file():
            if manifest.stat().st_size > 1024 * 1024:
                raise ValueError("CEP manifest too large")
            root = ET.parse(manifest).getroot()
            bundle = root.get("ExtensionBundleId", "")
            hosts = [e.get("Name", "") for e in root.iter() if e.tag.split("}")[-1] == "Host"]
            if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_.-]*", bundle) or "AEFT" not in hosts:
                raise ValueError("CEP extension needs a valid bundle ID and an AEFT host")
            return "CEP", bundle
        if effects:
            return "MediaCore", name
    raise ValueError("Expected .aex, effect bundle, .jsx, .jsxbin, .ffx or CEP panel (.zxp)")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    action = cli.add_mutually_exclusive_group(required=True)
    action.add_argument("source", nargs="?", type=Path)
    action.add_argument("--remove")
    action.add_argument("--list", action="store_true")
    args = cli.parse_args()
    if args.source is not None and packaged(args.source):
        flag = "--ae-dir" if args.source.is_dir() else "--ae-zip"
        raise ValueError(f"{args.source.name} is After Effects itself, not a plug-in. Choose it as the source on the "
                         f"Setup page of NuxApps and press Install, or run ./install.sh {flag} PATH")
    prefix = Path(os.environ["WINEPREFIX"]).resolve()
    app = Path(os.environ["AE_DIR"]).resolve()
    if not (prefix / "system.reg").is_file() or not (app / "AfterFX.exe").is_file():
        raise ValueError("After Effects is not installed yet, and plug-ins go into it. Install it first: on the Setup "
                         "page of NuxApps, or with ./install.sh")
    roots = {"MediaCore": prefix / "drive_c" / CORE, "CEP": prefix / "drive_c" / CEP.parent,
             "ScriptUI": app / PANEL.parent, "Presets": app / "Presets/NuxFX"}
    with open(str(prefix) + ".plugins.lock", "a") as lock:
        fcntl.flock(lock, (fcntl.LOCK_SH if args.list else fcntl.LOCK_EX) | fcntl.LOCK_NB)
        if any(p.resolve() != p for p in roots.values()):
            raise ValueError("Refusing redirected plug-in directory")
        if args.list:
            for label, folder in roots.items():
                print(f"{label} ({folder})")
                if folder.is_dir():
                    for p in sorted(folder.iterdir()):
                        note = " [linked]" if p.is_symlink() else ""
                        if label == "MediaCore" and p.is_dir():
                            note += f" ({sum(f.suffix.lower() == '.aex' for f in p.rglob('*'))} .aex)"
                        print(f"  {p.name}{note}")
            return
        if args.remove is not None:
            validate(args.remove)
            matches = [p for folder in roots.values() if folder.is_dir() for p in folder.iterdir()
                       if args.remove.casefold() in (p.name.casefold(), p.stem.casefold() if p.suffix.lower() in TYPES else "")]
            if len(matches) != 1 or matches[0].is_symlink():
                raise ValueError("Select one unlinked item by exact name. See --list.")
            target = matches[0]
            validate(target.name)
            if target.parent == roots["ScriptUI"] and target.suffix.lower() not in (".jsx", ".jsxbin"):
                raise ValueError("Select a ScriptUI panel file")
            backup = Path(tempfile.mkdtemp(prefix=".nuxfx-backup-", dir=target.parent.parent))
            target.rename(backup / target.name)
            print(f"Removed {target.name}. Backup: {backup / target.name}")
            return
        src = args.source.absolute()
        if src.is_symlink() or not src.exists():
            raise ValueError("Choose a file or directory without a symbolic link")
        with tempfile.TemporaryDirectory(dir=prefix.parent) as scratch:
            name = src.name
            if src.is_file() and src.suffix.lower() in (".zip", ".zxp"):
                src = unpack(src, Path(scratch))
                name = Path(name).stem if src == Path(scratch) else src.name
            kind, name = classify(src, name)
            validate(name)
            folder = roots[kind]
            if src.is_dir() and folder.is_relative_to(src.resolve()):
                raise ValueError("Source contains the plug-in directory")
            folder.mkdir(parents=True, exist_ok=True)
            if any(p.name.casefold() == name.casefold() for p in folder.iterdir()):
                raise ValueError(f"{name} exists. Remove it first to keep a backup.")
            with tempfile.TemporaryDirectory(dir=folder.parent) as staging:
                staged = Path(staging) / name
                if src.is_file():
                    shutil.copyfile(src, staged)
                else:
                    shutil.copytree(src, staged)
                staged.rename(folder / name)
            print(f"Installed {kind}: {folder / name}")


if __name__ == "__main__":
    try:
        main()
    except BlockingIOError:
        sys.exit("Close both editors and any plug-in installers first.")
    except (OSError, ValueError, RuntimeError, zipfile.BadZipFile, ET.ParseError) as exc:
        sys.exit(f"NuxFX: {exc}")
