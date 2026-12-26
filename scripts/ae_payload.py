#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Extract only After Effects Support Files from a local Adobe package."""
import argparse
import contextlib
from pathlib import Path
import shutil
import stat
import sys
import tempfile
from zipfile import ZipFile, BadZipFile

LIMIT = 24 * 1024**3


def payload(package, stack):
    archive = stack.enter_context(ZipFile(package))
    nested = [i for i in archive.infolist()
              if i.filename.lower().endswith("adobeaftereffects27alltrial.zip")]
    if nested:
        if len(nested) != 1 or nested[0].file_size > LIMIT:
            raise ValueError("ambiguous or oversized AEFT payload")
        archive = stack.enter_context(ZipFile(stack.enter_context(archive.open(nested[0]))))
    roots = [p[:-len("AfterFX.exe")] for p in archive.namelist()
             if p.endswith("Support Files/AfterFX.exe")]
    if len(roots) != 1:
        raise ValueError("expected one Support Files/AfterFX.exe")
    root = roots[0]
    files = {}
    seen = set()
    total = 0
    for entry in archive.infolist():
        if entry.is_dir() or not entry.filename.startswith(root):
            continue
        name = entry.filename[len(root):]
        total += entry.file_size
        if (any(part in ("", ".", "..") for part in name.split("/")) or "\\" in name
                or ":" in name or name.casefold() in seen or stat.S_ISLNK(entry.external_attr >> 16)
                or total > LIMIT or len(files) >= 100000):
            raise ValueError(f"unsafe or duplicate payload entry: {name}")
        files[name] = entry
        seen.add(name.casefold())
    if "AMT/application.xml" not in files:
        raise ValueError("missing AMT/application.xml")
    print(f"Support Files: {len(files)} files, {total / 1024**3:.2f} GiB", flush=True)
    return archive, files


def extract(package, destination):
    with contextlib.ExitStack() as stack:
        archive, files = payload(package, stack)
        if destination is None:
            return
        if destination.exists() or destination.is_symlink():
            raise ValueError(f"choose a new directory: {destination}")
        destination.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=destination.parent) as folder:
            stage = Path(folder) / "Support Files"
            for name, entry in files.items():
                path = stage / name
                path.parent.mkdir(parents=True, exist_ok=True)
                with archive.open(entry) as source, path.open("xb") as out:
                    shutil.copyfileobj(source, out, 1024 * 1024)
            stage.rename(destination)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("archive", type=Path)
    cli.add_argument("destination", nargs="?", type=Path, help="new folder, omit for inspection")
    args = cli.parse_args()
    try:
        extract(args.archive, args.destination)
    except (ValueError, OSError, RuntimeError, BadZipFile) as error:
        sys.exit(str(error))
