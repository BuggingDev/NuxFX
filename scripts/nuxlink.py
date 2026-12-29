#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Pair an installed NuxFX prefix with PremiereNux. Close both editors first."""
import argparse
import contextlib
import fcntl
import json
import os
from pathlib import Path
import re
import sys
import tempfile
from urllib.parse import quote

REPO = Path(__file__).resolve().parents[1]
CORE = Path("Program Files/Adobe/Common/Plug-ins/7.0/MediaCore")
CEP = Path("Program Files (x86)/Common Files/Adobe/CEP/extensions/org.buggingdev.nuxlink")
CEP4 = Path("Program Files/Common Files/Adobe/CEPServiceManager4/extensions") / CEP.name
PANEL = Path("Scripts/ScriptUI Panels/NuxLink.jsx")
STARTUP = Path("Scripts/Startup/NuxLink.jsx")


def settings(key, name):
    cfg = Path(os.environ.get(key + "_CONFIG", Path(os.environ.get("XDG_CONFIG_HOME", Path.home() / ".config"))
                              / name / (name + ".conf")))
    values = {}
    if cfg.is_file():
        for line in cfg.read_text().splitlines():
            k, _, v = line.partition("=")
            if k in (key + "_HOME", "WINEPREFIX", "AE_DIR"):
                values.setdefault(k, v.strip("'\"") if key == "AEGNUX" else v)
    home = Path(os.environ.get(key + "_HOME", values.get(key + "_HOME", Path.home() / ".local/share" / name)))
    prefix = Path(os.environ.get(key + "_PREFIX", values.get("WINEPREFIX", home / "wineprefix")))
    return prefix.resolve(), Path(os.environ.get("AE_DIR", values.get("AE_DIR", home / "AE"))).resolve()


def bundles(drive):
    base = drive / CORE
    if not base.is_dir():
        return {}
    found = {}
    for entry in sorted(base.iterdir()):
        if entry.is_symlink():
            continue
        files = [entry] if entry.is_file() else entry.rglob("*")
        effects = set()
        mixed = False
        for file in files:
            if file.is_symlink() or file.suffix.lower() == ".prm":
                mixed = True
                break
            if file.suffix.lower() == ".aex" and file.is_file():
                effects.add(file.name.casefold())
        if effects and not mixed:
            found[entry] = effects
    return found


def plugin_links(source, target):
    base = target / CORE
    occupied = {p.name.casefold() for p in base.iterdir()} if base.is_dir() else set()
    names = {p.name.casefold() for p in base.rglob("*") if p.suffix.lower() == ".aex"}
    for bundle, effects in bundles(source).items():
        dest = base / bundle.name
        if dest.is_symlink() and dest.readlink() == bundle:
            yield dest, bundle
        elif bundle.name.casefold() in occupied or names & effects:
            print("Keep existing effects:", dest)
        else:
            print(f"{len(effects)} effects in {bundle.name}")
            yield dest, bundle
        names.update(effects)


def atomic(path, text):
    with tempfile.NamedTemporaryFile("w", dir=path.parent, delete=False, encoding="utf8") as f:
        try:
            f.write(text)
            f.flush()
            os.replace(f.name, path)
        finally:
            Path(f.name).unlink(missing_ok=True)


def pair(args, pp, ae, app, store):
    pr, fx = pp / "drive_c", ae / "drive_c"
    jobs = store / "jobs"
    record = store / "links.json"
    if jobs.is_symlink() or record.is_symlink():
        raise ValueError("use a private workspace without redirected jobs or state")
    previous = json.loads(record.read_text()) if record.is_file() else {}
    if not isinstance(previous, dict):
        raise ValueError("invalid pairing record")
    roots = (pr, fx, app)
    for name in previous:
        path = Path(name)
        if ".." in path.parts or not any(path.is_relative_to(r) for r in roots):
            raise ValueError("different prefixes already paired with this workspace")
    if args.unlink:
        for name, source in previous.items():
            dest = Path(name)
            if dest.is_symlink() and str(dest.readlink()) == source and dest.parent.resolve() == dest.parent:
                print("Unlink", dest)
                if not args.dry_run:
                    dest.unlink()
        if not args.dry_run:
            record.unlink(missing_ok=True)
        return
    panel = args.premiere_repo.resolve() / "nuxlink/panel"
    if not (panel / "CSXS/manifest.xml").is_file() or not (app / "AfterFX.exe").is_file():
        raise ValueError("expected a PremiereNux checkout with nuxlink/panel and an installed AfterFX.exe")
    if not (ae / "dosdevices/z:").is_dir() or (ae / "dosdevices/z:").resolve() != Path("/"):
        raise ValueError("NuxFX needs Wine drive Z: mapped to /")
    links = {pr / CEP: panel, app / PANEL: REPO / "nuxlink/NuxLink.jsx",
             app / STARTUP: REPO / "nuxlink/NuxLink.jsx",
             pr / "NuxLink": jobs, fx / "NuxLink": jobs}
    # Premiere CC 7 looks for HTML panels in the pre-2014 CEP directory.
    cc = pr / "Program Files/Adobe/Adobe Premiere Pro CC/Adobe Premiere Pro.exe"
    legacy = pr / CEP4
    x86 = pr / "Program Files (x86)" / CEP4.relative_to("Program Files")
    if x86.parent.is_dir() and not legacy.parent.is_dir():
        legacy = x86
    if args.cep4 or legacy.parent.is_dir() or cc.is_file():
        links[legacy] = panel
    if pp == ae:
        print("Shared Wine prefix: MediaCore and vendor folders are already available to both editors.")
    if pp != ae and args.plugins in ("premiere", "both"):
        links.update(plugin_links(pr, fx))
    if pp != ae and args.plugins in ("ae", "both"):
        links.update(plugin_links(fx, pr))
    if pp != ae and args.boris:
        vendor = Path("Program Files/BorisFX")
        for source in sorted((pr / vendor).glob("* Adobe")):
            if source.is_dir() and not source.is_symlink():
                links[fx / vendor / source.name] = source
    plan = {}
    for dest, source in links.items():
        if dest.parent.resolve() != dest.parent:
            raise ValueError(f"redirected installation directory: {dest.parent}")
        if dest.is_symlink() and dest.readlink() == source:
            continue
        if dest.exists() or dest.is_symlink():
            raise ValueError(f"will not overwrite {dest}")
        if source != jobs and not source.exists():
            raise ValueError(f"missing source: {source}")
        print(f"Link {dest} to {source}")
        plan[dest] = source
    drives = []
    for p in sorted((pp / "dosdevices").glob("?:")):
        if re.fullmatch("[a-zA-Z]:", p.name) and p.is_dir():
            drives.append(p.name[0].upper() + "\t" + quote(str(p.resolve()), safe="/"))
    if not drives:
        raise ValueError("no Premiere Wine drive mappings")
    if args.dry_run:
        return
    store.mkdir(mode=0o700, parents=True, exist_ok=True)
    jobs.mkdir(mode=0o700, exist_ok=True)
    created = []
    try:
        for dest, source in plan.items():
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.symlink_to(source)
            created.append(dest)
            previous[str(dest)] = str(source)
        atomic(jobs / "drives.tsv", "\n".join(drives) + "\n")
        atomic(record, json.dumps(previous, indent=2) + "\n")
    except BaseException:
        for dest in reversed(created):
            if dest.is_symlink() and dest.readlink() == plan[dest]:
                dest.unlink()
        raise
    print("NuxLink ready. Restart both editors and open Window > Extensions > NuxLink in Premiere.")


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--premiere-repo", type=Path, default=REPO.parent / "PremiereNux")
    cli.add_argument("--plugins", choices=("premiere", "ae", "both"), help="share .aex bundles from these hosts")
    cli.add_argument("--cep4", action="store_true", help="also link the panel for Premiere Pro CC 7.x")
    cli.add_argument("--boris", action="store_true", help="also link Premiere's BorisFX program folders into AE")
    cli.add_argument("--dry-run", action="store_true")
    cli.add_argument("--unlink", action="store_true", help="remove managed links, keep all projects and renders")
    imports = cli.add_mutually_exclusive_group()
    imports.add_argument("--influx", type=Path, help="install a local Influx package in both editors")
    imports.add_argument("--remove-influx", action="store_true", help="remove managed Influx files")
    args = cli.parse_args()
    pp, _ = settings("PRNUX", "premierenux")
    ae, app = settings("AEGNUX", "aegnux")
    store = Path(os.environ.get("NUXLINK_HOME", Path.home() / ".local/share/nuxlink")).resolve()
    prefixes = list(dict.fromkeys((pp, ae)))
    if (not all((p / "drive_c").is_dir() and not (p / "drive_c").is_symlink()
                            for p in prefixes)):
        raise ValueError("install both applications first")
    if args.influx or args.remove_influx:
        if args.plugins or args.boris or args.cep4 or args.unlink:
            cli.error("run importer changes separately from pairing")
        helper = args.premiere_repo.resolve() / "scripts/influx.py"
        if not helper.is_file():
            raise ValueError("update PremiereNux or pass --premiere-repo")
        action = ["--install", str(args.influx)] if args.influx else ["--remove"]
        if args.dry_run:
            action.append("--dry-run")
        os.execv(sys.executable, [sys.executable, "-IB", str(helper), *[v for p in prefixes for v in ("--prefix", str(p))], *action])
    with contextlib.ExitStack() as stack:
        if not args.dry_run:
            for prefix in prefixes:
                lock = stack.enter_context(open(str(prefix) + ".plugins.lock", "a"))
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        pair(args, pp, ae, app, store)


if __name__ == "__main__":
    try:
        main()
    except BlockingIOError:
        sys.exit("Close both editors and plug-in installers before pairing.")
    except (OSError, ValueError) as error:
        sys.exit(f"NuxLink: {error}")
