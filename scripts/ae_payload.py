#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Extract After Effects Support Files or the optional Object Mask models from a local ZIP."""
import argparse
import contextlib
from pathlib import Path
import re
import shutil
import stat
import sys
import tempfile
from zipfile import ZipFile, BadZipFile

LIMIT = 24 * 1024**3
AEFT = "adobeaftereffects27alltrial"
MODELS = Path("27.0/269D396B-30D3-44E5-96A4-9D4D2E74D7BF/ObjectMask")


def nested_zip(archive, stack, filename):
    entries = [i for i in archive.infolist() if i.filename.rsplit("/", 1)[-1].lower() == filename]
    if not entries:
        return None
    if len(entries) != 1 or entries[0].file_size > LIMIT:
        raise ValueError("ambiguous or oversized AEFT payload")
    entry = entries[0]
    stream = stack.enter_context(archive.open(entry))
    # Seeking backwards in an outer compressed ZIP re-inflates the whole member.
    if entry.compress_type:
        scratch = stack.enter_context(tempfile.TemporaryFile())
        shutil.copyfileobj(stream, scratch, 1024 * 1024)
        scratch.seek(0)
        stream = scratch
    return stack.enter_context(ZipFile(stream))


def packaged(source):
    """Whether SOURCE is After Effects itself. Reads names only, so a large package takes no time."""
    if source.is_dir():
        return any((source / p).is_file() for p in ("AfterFX.exe", "Support Files/AfterFX.exe"))
    if source.suffix.lower() != ".zip" or not source.is_file():
        return False
    with ZipFile(source) as archive:
        names = ["/" + name.lower() for name in archive.namelist()]
    return any(n.endswith(("/support files/afterfx.exe", f"/{AEFT}.zip")) for n in names)


def subtree(archive, root):
    files = {}
    seen = set()
    total = 0
    for entry in archive.infolist():
        if entry.is_dir() or not entry.filename.startswith(root):
            continue
        name = entry.filename[len(root):]
        total += entry.file_size
        if (any(part in ("", ".", "..") or part.rstrip(" .") != part for part in name.split("/"))
                or "\\" in name or ":" in name or name.casefold() in seen or stat.S_ISLNK(entry.external_attr >> 16)
                or total > LIMIT or len(files) >= 100000):
            raise ValueError(f"unsafe or duplicate payload entry: {name}")
        files[name] = entry
        seen.add(name.casefold())
    return files


def payload(package, stack):
    outer = stack.enter_context(ZipFile(package))
    archive = nested_zip(outer, stack, AEFT + ".zip") or outer
    roots = [p[:-len("AfterFX.exe")] for p in archive.namelist()
             if ("/" + p).endswith("/Support Files/AfterFX.exe")]
    if len(roots) != 1:
        raise ValueError("expected one Support Files/AfterFX.exe")
    files = subtree(archive, roots[0])
    if "AMT/application.xml" not in files:
        raise ValueError("missing AMT/application.xml")
    return archive, files


def unpack(archive, files, destination):
    if destination.exists() or destination.is_symlink():
        raise ValueError(f"choose a new directory: {destination}")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as folder:
        stage = Path(folder) / "payload"
        for name, entry in files.items():
            path = stage / name
            path.parent.mkdir(parents=True, exist_ok=True)
            with archive.open(entry) as source, path.open("xb") as out:
                shutil.copyfileobj(source, out, 1024 * 1024)
        stage.rename(destination)


def extract(package, destination, version=False):
    with contextlib.ExitStack() as stack:
        archive, files = payload(package, stack)
        if version:
            with archive.open(files["AMT/application.xml"]) as meta:
                xml = meta.read(1024 * 1024)
            for key in (b'ProductVersion">', b'Specifier">aftereffects-'):
                match = re.search(key + rb'([0-9]+(?:\.[0-9]+)+)<', xml)
                if match:
                    print(match[1].decode("ascii"))
                    return
            raise ValueError("unknown After Effects version")
        total = sum(entry.file_size for entry in files.values())
        print(f"Support Files: {len(files)} files, {total / 1024**3:.2f} GiB", flush=True)
        if destination is not None:
            unpack(archive, files, destination)


def models(package, root):
    # Fixed AEFT 27 target from the Object Mask package. Never execute installer instructions.
    dest = root / MODELS
    if (dest / "module").is_dir():
        return
    with contextlib.ExitStack() as stack:
        outer = stack.enter_context(ZipFile(package))
        archive = nested_zip(outer, stack, AEFT + "-objectmask.zip")
        if not archive:
            print("No optional Object Mask package in this ZIP")
            return
        files = subtree(archive, "3/support/MLModels/ObjectMask/")
        if "ModuleSpec.yaml" not in files or not any(p.startswith("module/") for p in files):
            raise ValueError("incomplete Object Mask package")
        if dest.resolve() != dest.absolute():
            raise ValueError("redirected model directory")
        unpack(archive, files, dest)
        print(f"Object Mask: {len(files)} files in {dest}")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("archive", type=Path)
    cli.add_argument("destination", nargs="?", type=Path, help="new folder, omit for inspection")
    mode = cli.add_mutually_exclusive_group()
    mode.add_argument("--version", action="store_true")
    mode.add_argument("--models", type=Path, metavar="ROOT")
    args = cli.parse_args()
    try:
        if args.models:
            models(args.archive, args.models)
        else:
            extract(args.archive, args.destination, args.version)
    except (ValueError, OSError, RuntimeError, BadZipFile) as error:
        sys.exit(str(error))
