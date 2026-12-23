#!/usr/bin/env python3
"""Check the experimental XPDM setup without a guest disk or compiler.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
from argparse import Namespace
from contextlib import redirect_stdout
from io import StringIO
import os
from pathlib import Path
import runpy
import subprocess
import tempfile
import unittest
from unittest.mock import patch

XP = runpy.run_path(str(Path(__file__).resolve().parents[4] / "Scripts/test-rs-xpdm"))
PCI = XP["V2"]["PCI"]


class PrivateDisplay(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.folder = Path(work.name).resolve()
        self.source = self.folder / "input.hdi"
        self.source.write_bytes(b"base disk")
        self.output = self.folder / "output.hdi"
        self.calls = []

    def setup(self, fail=None, *, prepare=False, cards=2):
        run = subprocess.run
        installer = self.folder / "installer.hdm"

        def fake(cmd, **kwargs):
            if cmd[0] == "host":
                self.assertEqual(cmd[2], installer)
                self.assertIn(cmd[-1], ("--install-display", "--select-display"))
                self.assertEqual(kwargs["env"]["XPDM_CARDS"], str(cards))
                self.assertNotIn("NP2A_RS_VERIFY_V2_METAL", kwargs["env"])
                disk = cmd[3]
                self.assertFalse(disk.samefile(self.source))
                if cmd[-1] == "--install-display":
                    self.assertNotIn("NP2A_TEST_ND2", kwargs["env"])
                    self.assertEqual(disk.read_bytes(), b"ready" if prepare else b"base disk")
                    disk.write_bytes(b"drivers")
                    step = "setup"
                else:
                    self.assertEqual(kwargs["env"]["NP2A_TEST_ND2"], "1")
                    self.assertEqual(disk.read_bytes(), b"drivers")
                    disk.write_bytes(b"restarted")
                    step = "desktop"
            elif Path(cmd[0]).name == "test-rs-app-win2000":
                self.assertIn("--rshal-fd", cmd)
                self.assertIn("--rshal-light", cmd)
                self.assertEqual(cmd[cmd.index("--frames")+1], "32000")
                self.assertEqual(cmd[cmd.index("--display")+1], "npdisp")
                self.assertEqual(cmd[cmd.index("--voodoo2")+1], str(cards))
                self.assertIn("--pci", cmd)
                self.assertNotIn(installer, cmd)
                disk = cmd[cmd.index("--hdi")+1]
                self.assertEqual(disk.read_bytes(), b"restarted")
                self.assertNotEqual(disk, self.source)
                if fail == "candidate":
                    disk.write_bytes(b"late change")
                if fail == "source":
                    self.source.write_bytes(b"late change")
                if fail == "link":
                    self.output.symlink_to(self.source)
                step = "app"
            else:
                return run(cmd, **kwargs)
            self.assertTrue(kwargs["check"])
            self.calls.append(step)
            if fail == step:
                raise subprocess.CalledProcessError(1, cmd)

        def migrate(binary, tmp, llvm, old, *, output):
            self.calls.append("pci")
            self.assertEqual(old, self.source)
            output.write_bytes(b"ready")

        args = Namespace(hdi=self.source, prepare_pci=prepare, cards=cards, texture=False, modulate=False,
                         compare_upload=False,
                         llvm_mingw=self.folder, frames=12, verify_metal=False, cpu=False,
                         app=self.folder / "NP2A-RS.app", save_d3d7_hdi=self.output, png=None)
        with patch.dict(PCI, build_host=lambda folder: "pci", windows=migrate), \
                patch.object(subprocess, "run", fake), redirect_stdout(StringIO()):
            XP["windows"](self.folder, "host", installer, args)

    def test_verified_copy(self):
        self.setup()
        self.assertEqual(self.calls, ["setup", "desktop", "app"])
        self.assertEqual(self.output.read_bytes(), b"restarted")
        self.assertEqual(self.output.stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.source.read_bytes(), b"base disk")

    def test_migration(self):
        self.setup(prepare=True, cards=1)
        self.assertEqual(self.calls, ["pci", "setup", "desktop", "app"])
        self.assertEqual(self.source.read_bytes(), b"base disk")

    def check_failure(self, stage, kind):
        with self.assertRaises(kind):
            self.setup(stage)
        self.assertFalse(os.path.lexists(self.output))

    def test_interactive_excludes_instrumentation(self):
        for opts in ({"guest": False}, {"guest": True, "retire": True}):
            with self.assertRaises(ValueError):
                XP["driver_files"](self.folder, None, None, 2, 12, interactive=True, **opts)

    def test_user_disk_rejects_lab_programs(self):
        media = runpy.run_path(str(XP["ROOT"] / "Scripts/build-rs-voodoo2"))
        drivers = {"RS3D.INF", "RS3D.SYS", "RS2D.INF", "RS2D.DLL", "RS2D.SYS", "RSSETUP.EXE"}
        for extra in ("NDSET.EXE", "DX.EXE"):
            contents = {k: b"driver" for k in drivers | {extra}}
            lab = {"inputs": lambda *a: None, "driver_files": lambda *a, **kw: contents}
            with patch.object(runpy, "run_path", return_value=lab), self.assertRaisesRegex(SystemExit, "file list"):
                media["setup_files"](self.folder, None, None)

    def test_setup_error(self):
        self.check_failure("setup", subprocess.CalledProcessError)
        self.assertEqual(self.calls, ["setup"])

    def test_desktop_error(self):
        self.check_failure("desktop", subprocess.CalledProcessError)
        self.assertEqual(self.calls, ["setup", "desktop"])

    def test_app_error(self):
        self.check_failure("app", subprocess.CalledProcessError)

    def test_candidate_changed(self):
        self.check_failure("candidate", SystemExit)

    def test_source_changed(self):
        self.check_failure("source", SystemExit)

    def test_existing_output(self):
        self.output.write_bytes(b"already here")
        with self.assertRaises(ValueError):
            self.setup()
        self.assertEqual(self.output.read_bytes(), b"already here")
        self.assertFalse(self.calls)

    def test_link_race(self):
        with self.assertRaises(FileExistsError):
            self.setup("link")
        self.assertTrue(self.output.is_symlink())
        self.assertEqual(self.source.read_bytes(), b"base disk")


if __name__ == "__main__":
    unittest.main()
