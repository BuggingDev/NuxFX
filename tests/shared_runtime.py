#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline tests with a disposable shared Wine prefix and no Adobe software."""
import fcntl
import getpass
import os
from pathlib import Path
import subprocess
import tempfile
import time
import unittest
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "scripts/install_plugin.sh"


class SharedRuntime(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.prefix = self.root / "one prefix"
        self.media = self.prefix / "drive_c/Program Files/Adobe/Common/Plug-ins/7.0/MediaCore"
        self.media.mkdir(parents=True)
        self.ae = self.root / "Support Files"
        (self.ae / "AMT").mkdir(parents=True)
        (self.ae / "AMT/application.xml").write_text('<Data key="Specifier">aftereffects-27.0</Data>')
        (self.ae / "AfterFX.exe").touch()
        (self.prefix / "system.reg").touch()
        (self.prefix / "user.reg").write_text("untouched\n")
        (self.prefix / ".nuxfx-shared").touch()
        self.runner = self.root / "bin"
        self.runner.mkdir()
        env = {k: v for k, v in os.environ.items() if not k.startswith(("AEGNUX_", "PRNUX_", "WINE"))}
        self.env = dict(env, AEGNUX_CONFIG="/dev/null", AE_DIR=str(self.ae),
                        AEGNUX_PR_HOME=str(self.root / "pr"),
                        AEGNUX_HOME=str(self.root / "home"), WINEPREFIX=str(self.prefix),
                        WINE_BIN_DIR=str(self.runner), AEGNUX_SHARED="1", AEGNUX_TIMER_SLACK_NS="12345",
                        AEGNUX_AUDIO_DEVICES="0", AEGNUX_VIRTUAL_DESKTOP="0", AEGNUX_WAYLAND="0",
                        AEGNUX_FETCH_UCRT="0", AEGNUX_VULKAN="system", AEGNUX_NATIVE_LAUNCH="1")

    def call(self, *args, ok=True):
        r = subprocess.run(args, env=self.env, text=True, capture_output=True, timeout=20)
        self.assertEqual(r.returncode == 0, ok, r.stdout + r.stderr + "".join(p.read_text() for p in self.root.rglob("err.log")))
        return r.stdout

    def test_effect_bundle_and_backup(self):
        src = self.root / "Pack"
        src.mkdir()
        (src / "Effect.aex").write_bytes(b"MZ")
        (src / "Support.dll").write_bytes(b"MZ")
        with open(str(self.prefix) + ".plugins.lock", "a") as lock:
            fcntl.flock(lock, fcntl.LOCK_SH)
            self.call(TOOL, src, ok=False)
        self.call(TOOL, src)
        self.assertTrue((self.media / "Pack/Support.dll").is_file())
        self.assertIn("Pack (1 .aex)", self.call(TOOL, "--list"))
        self.call(TOOL, src, ok=False)
        self.call(TOOL, "--remove", "Pack")
        self.assertFalse((self.media / "Pack").exists())
        self.assertEqual(len(list(self.root.rglob("Effect.aex"))), 2)
        (src / "linked").symlink_to(self.ae)
        self.call(TOOL, src, ok=False)

    def test_script_presets_and_cep(self):
        for name in ("Panel.jsx", "Tool.jsxbin", "Demo.ffx"):
            src = self.root / name
            src.write_bytes(b"demo")
            self.call(TOOL, src)
            self.assertIn(name, self.call(TOOL, "--list"))
            self.call(TOOL, "--remove", name)
        self.call(TOOL, "--remove", "NuxLink.jsx", ok=False)
        src = self.root / "panel.zxp"
        for host in ("PPRO", "AEFT"):
            with ZipFile(src, "w") as z:
                z.writestr("CSXS/manifest.xml", f'<ExtensionManifest ExtensionBundleId="org.demo"><Host Name="{host}"/></ExtensionManifest>')
                z.writestr("index.html", "demo")
            self.call(TOOL, src, ok=host == "AEFT")
        self.assertIn("org.demo", self.call(TOOL, "--list"))
        self.call(TOOL, "--remove", "org.demo")

    def test_zip_validation(self):
        for bad in ("../../escaped", "/bad", "EFFECT.aex", "test:stream", "foo\\bar"):
            src = self.root / "demo.zip"
            with ZipFile(src, "w") as z:
                z.writestr("effect.aex", b"MZ")
                z.writestr(bad, b"MZ")
            self.call(TOOL, src, ok=False)
        self.assertFalse(any(self.media.iterdir()))

    def test_shared_crash_records(self):
        temp = self.prefix / "drive_c/users" / getpass.getuser() / "AppData/Local/Temp/Adobe"
        for editor in ("Premiere Pro", "After Effects"):
            folder = temp / editor / "27.0/SentryIO-db"
            folder.mkdir(parents=True)
            (folder / "last_crash").touch()
        self.call(ROOT / "scripts/clear_crash_state.sh")
        self.assertTrue((temp / "Premiere Pro/27.0/SentryIO-db/last_crash").exists())
        self.assertFalse((temp / "After Effects/27.0/SentryIO-db/last_crash").exists())

    def test_ucrt_safeguards(self):
        tool = ROOT / "scripts/shared_ucrt.sh"
        dst = self.prefix / "drive_c/windows/system32/ucrtbase.dll"
        dst.parent.mkdir(parents=True)
        original = b"Wine builtin DLL"
        dst.write_bytes(original)
        dll = self.root / "ucrtbase.dll"
        dll.write_bytes(b"MZinvalid")
        with open(str(self.prefix) + ".plugins.lock", "a") as lock:
            fcntl.flock(lock, fcntl.LOCK_SH)
            busy = subprocess.run([tool, dll], env=self.env, text=True, capture_output=True, timeout=5)
            self.assertNotEqual(busy.returncode, 0)
            self.assertIn("Close both editors", busy.stderr)
        self.call(tool, dll, ok=False)
        self.env["XDG_CACHE_HOME"] = str(self.root / "cache")
        cache = self.root / "cache/winetricks/ucrtbase2019/VC_redist.x64.exe"
        cache.parent.mkdir(parents=True)
        cache.write_bytes(b"wrong package")
        self.call(tool, "--download", ok=False)
        self.assertEqual(dst.read_bytes(), original)
        self.assertFalse((self.prefix / ".nuxfx-ucrt").exists())
        self.assertEqual(list(dst.parent.iterdir()), [dst])

    @unittest.skipUnless((ROOT.parent / "PremiereNux/scripts/launch_premiere.sh").is_file(),
                         "requires the sibling PremiereNux checkout")
    def test_concurrent_launchers(self):
        pr = ROOT.parent / "PremiereNux/scripts/launch_premiere.sh"
        premiere = self.root / "Premiere Pro"
        (premiere / "AMT").mkdir(parents=True)
        (premiere / "Adobe Premiere Pro.exe").touch()
        (premiere / "AMT/application.xml").write_text('<Data key="ProductVersion">27.0.1</Data>')
        self.env.update(PRNUX_CONFIG="/dev/null", PRNUX_HOME=str(self.root / "pr"),
                        PRNUX_LOG_DIR=str(self.root / "pr-logs"), PP_DIR=str(premiere),
                        PRNUX_PRIORITY="0", PRNUX_AUDIO_CHECK="0", PRNUX_PANEL_FIX="0",
                        PRNUX_THREAD_HINTS="0", PRNUX_CPU_WAKE_US="off", PRNUX_TIMER_SLACK_NS="0",
                        PRNUX_NOTIFY="0", PRNUX_VULKAN="system", PRNUX_RESTART="0",
                        PRNUX_IMPORT_CONVERT="0", PRNUX_EXT_CHECK="0", PRNUX_DARK_MENU="0")
        (self.prefix / ".nuxfx-ucrt").touch()
        server = self.runner / "wineserver"
        server.write_text('#!/bin/bash\ntouch "$WINEPREFIX/server-called"\n')
        server.chmod(0o755)
        wine = self.runner / "wine"
        wine.write_text("""#!/bin/bash
set -eu
case "$1" in
    AfterFX.exe) [[ "$WINEDLLOVERRIDES" = *"ucrtbase=n,b"* ]]; marker=ae ;;
    "Adobe Premiere Pro.exe") [[ "$WINEDLLOVERRIDES" = *"ucrtbase=b"* ]]; marker=pr ;;
    *) exit 2 ;;
esac
touch "$WINEPREFIX/$marker.ready"
for i in {1..200}; do
    if [ -f "$WINEPREFIX/finish" ]; then exit 0; fi
    sleep .05
done
exit 3
""")
        wine.chmod(0o755)
        commands = [[pr, "--home"], [ROOT / "scripts/launch_ae.sh"]]
        children = [subprocess.Popen(cmd, env=self.env, text=True, stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT) for cmd in commands]
        try:
            for _ in range(150):
                if all((self.prefix / marker).exists() for marker in ("ae.ready", "pr.ready")):
                    break
                if any(proc.poll() is not None for proc in children):
                    break
                time.sleep(0.05)
            simultaneous = all((self.prefix / marker).exists() for marker in ("ae.ready", "pr.ready"))
            with open(str(self.prefix) + ".plugins.lock", "a") as lock:
                with self.assertRaises(BlockingIOError):
                    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        finally:
            (self.prefix / "finish").touch()
            outputs = [proc.communicate(timeout=15)[0] for proc in children]
        self.assertEqual([proc.returncode for proc in children], [0, 0], outputs)
        self.assertTrue(simultaneous, outputs)
        self.assertFalse((self.prefix / "server-called").exists())

    def test_launcher_keeps_server_and_registry(self):
        self.call(ROOT / "scripts/build_launch.sh")
        for name, body in (("wineserver", 'touch "$WINEPREFIX/server-called"'),
                           ("wine", '''set -eu
[ "$1" = AfterFX.exe ]
[ "$(cat /proc/self/timerslack_ns)" = 12345 ]
[[ "$WINEDLLOVERRIDES" = *"d2d1,d3dcompiler_47=n,b"* ]]
[[ "$WINEDLLOVERRIDES" = *"ucrtbase=n,b"* ]]
touch "$WINEPREFIX/launched"''')):
            tool = self.runner / name
            tool.write_text("#!/bin/bash\n" + body + "\n")
            tool.chmod(0o755)
        with open(str(self.prefix) + ".plugins.lock", "a") as lock:
            fcntl.flock(lock, fcntl.LOCK_SH)
            self.call(ROOT / "scripts/launch_ae.sh")
            self.call(ROOT / "scripts/stop_ae.sh")
        self.assertTrue((self.prefix / "launched").exists())
        self.assertFalse((self.prefix / "server-called").exists())
        self.assertEqual((self.prefix / "user.reg").read_text(), "untouched\n")


if __name__ == "__main__":
    unittest.main()
