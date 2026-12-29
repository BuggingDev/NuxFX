#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Test offline pairing and package intake without either Windows application."""
import fcntl
from io import BytesIO
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import ae_payload
import nuxlink


class Pairing(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.base = Path(temp.name)
        self.pp = self.base / "Premiere test"
        self.ae = self.base / "AE"
        self.app = self.base / "Support Files"
        self.repo = self.base / "PremiereNux"
        self.store = self.base / "NuxLink"
        self.env = dict(os.environ, PRNUX_PREFIX=str(self.pp), AEGNUX_PREFIX=str(self.ae),
                        NUXLINK_HOME=str(self.store), AE_DIR=str(self.app), PRNUX_CONFIG="/dev/null",
                        AEGNUX_CONFIG="/dev/null")
        for prefix in (self.pp, self.ae):
            (prefix / "drive_c" / nuxlink.CORE).mkdir(parents=True)
            (prefix / "dosdevices").mkdir()
            (prefix / "dosdevices/z:").symlink_to("/")
        (self.pp / "dosdevices/e:").symlink_to(self.pp)
        (self.repo / "nuxlink/panel/CSXS").mkdir(parents=True)
        (self.repo / "nuxlink/panel/CSXS/manifest.xml").touch()
        self.app.mkdir()
        (self.app / "AfterFX.exe").touch()

    def pair(self, *args, ok=True):
        result = subprocess.run([sys.executable, ROOT / "scripts/nuxlink.py", "--premiere-repo", self.repo, *args],
                                env=self.env, text=True, capture_output=True)
        self.assertEqual(result.returncode == 0, ok, result.stderr + result.stdout)

    def test_importer_is_a_separate_action(self):
        (self.repo / "scripts").mkdir()
        helper = self.repo / "scripts/influx.py"
        helper.write_text("import sys\nfrom pathlib import Path\n"
                          "Path(__file__).with_suffix('.args').write_text('\\n'.join(sys.argv[1:]))")
        self.pair("--influx", "test package.zip", "--dry-run")
        prefixes = ["--prefix", str(self.pp), "--prefix", str(self.ae)]
        self.assertEqual(helper.with_suffix(".args").read_text().splitlines(),
                         prefixes + ["--install", "test package.zip", "--dry-run"])
        self.pair("--remove-influx")
        self.assertEqual(helper.with_suffix(".args").read_text().splitlines(),
                         prefixes + ["--remove"])
        self.pair("--influx", "test.zip", "--plugins", "both", ok=False)
        self.assertFalse(self.store.exists())

    def test_pair(self):
        src = self.pp / "drive_c" / nuxlink.CORE
        dst = self.ae / "drive_c" / nuxlink.CORE
        (src / "Suite").mkdir()
        (src / "Suite/Fx.aex").touch()
        (src / "NukeAV.prm").touch()
        (dst / "Unique.aex").touch()
        (dst / "other.aex").touch()
        (src / "OTHER.aex").write_text("local")
        self.pair("--plugins", "both", "--dry-run")
        self.assertFalse(self.store.exists())
        with open(str(self.pp) + ".plugins.lock", "a") as lock:
            fcntl.flock(lock, fcntl.LOCK_SH)
            self.pair(ok=False)
        for _ in range(2):
            self.pair("--plugins", "both")
        self.assertTrue((dst / "Suite/Fx.aex").samefile(src / "Suite/Fx.aex"))
        self.assertTrue((src / "Unique.aex").is_symlink())
        self.assertFalse((dst / "NukeAV.prm").exists())
        self.assertEqual((src / "OTHER.aex").read_text(), "local")
        self.assertTrue((self.app / nuxlink.PANEL).is_file())
        self.assertIn("Premiere%20test", (self.store / "jobs/drives.tsv").read_text())
        (self.store / "jobs/movie.avi").touch()
        self.pair("--unlink")
        self.assertFalse((self.app / nuxlink.PANEL).is_symlink())
        self.assertFalse((dst / "Suite").exists())
        self.assertTrue((src / "Suite/Fx.aex").exists())
        self.assertTrue((self.store / "jobs/movie.avi").exists())

    def test_shared_prefix(self):
        self.env["AEGNUX_PREFIX"] = str(self.pp)
        media = self.pp / "drive_c" / nuxlink.CORE
        (media / "Effect.aex").write_bytes(b"MZ")
        for _ in range(2):
            self.pair("--plugins", "both", "--boris")
        self.assertFalse((media / "Effect.aex").is_symlink())
        self.assertTrue((self.pp / "drive_c/NuxLink").samefile(self.store / "jobs"))
        self.assertTrue((self.app / nuxlink.PANEL).is_symlink())
        self.assertTrue((self.app / nuxlink.STARTUP).samefile(self.app / nuxlink.PANEL))
        self.pair("--unlink")
        self.assertFalse((self.app / nuxlink.STARTUP).is_symlink())
        self.assertFalse((self.pp / "drive_c/NuxLink").exists())
        self.assertTrue((media / "Effect.aex").is_file())

    def test_legacy_panel(self):
        legacy = self.pp / "drive_c" / nuxlink.CEP4
        self.pair("--cep4", "--dry-run")
        self.assertFalse(legacy.exists())
        self.pair("--cep4")
        self.assertTrue(legacy.samefile(self.repo / "nuxlink/panel"))
        self.pair("--unlink")
        self.assertFalse(legacy.is_symlink())
        self.pair()  # existing legacy extension directory
        self.assertTrue(legacy.is_symlink())
        self.pair("--unlink")
        legacy.mkdir()
        self.pair("--cep4", ok=False)
        self.assertTrue(legacy.is_dir())

    def test_legacy_x86_directory(self):
        folder = self.pp / "drive_c/Program Files (x86)/Common Files/Adobe/CEPServiceManager4/extensions"
        folder.mkdir(parents=True)
        self.pair()
        self.assertTrue((folder / nuxlink.CEP.name).samefile(self.repo / "nuxlink/panel"))
        self.assertFalse((self.pp / "drive_c" / nuxlink.CEP4).exists())
        self.pair("--unlink")
        self.assertFalse((folder / nuxlink.CEP.name).is_symlink())

    def test_conflict(self):
        (self.ae / "drive_c/NuxLink").mkdir()
        self.pair(ok=False)
        self.assertFalse((self.pp / "drive_c" / nuxlink.CEP).exists())

    def test_package(self):
        for bad in (True, False):
            stream = BytesIO()
            with ZipFile(stream, "w") as inner:
                path = "1/universal/Professional/Support Files/"
                inner.writestr(path + "AfterFX.exe", b"stub")
                inner.writestr(path + "AMT/application.xml", '<Data key="Specifier">aftereffects-27.0</Data>')
                if bad:
                    inner.writestr(path + "../escaped", "bad")
            source = self.base / "test.zip"
            dest = self.base / "output"
            with ZipFile(source, "w") as outer:
                outer.writestr("products/AEFT/AdobeAfterEffects27AllTrial.zip", stream.getvalue())
                outer.writestr("setup.exe", b"ignored")
            if bad:
                with self.assertRaises(ValueError):
                    ae_payload.extract(source, dest)
                self.assertFalse(dest.exists())
            else:
                ae_payload.extract(source, dest)
                self.assertFalse((dest / "setup.exe").exists())
                version = subprocess.check_output(["bash", "-c", ". scripts/common.sh; aegnux_ae_version"],
                                                  env=dict(self.env, AE_DIR=str(dest)), cwd=ROOT)
                self.assertEqual(version.strip(), b"27.0")


if __name__ == "__main__":
    unittest.main()
