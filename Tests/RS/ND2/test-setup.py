#!/usr/bin/env python3
"""Exercise setup and publication without drivers, a compiler or Windows.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
from contextlib import redirect_stdout
from io import StringIO
import hashlib
import os
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

SCRIPT = Path(__file__).resolve().parents[3] / "Scripts/prepare-rs-win2000-display"
SETUP = runpy.run_path(str(SCRIPT))


class DisplayCopies(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.original = self.root / "Xe10.hdi"
        self.original.write_bytes(b"Xe10")
        self.copy = self.root / "display.hdi"
        self.steps = []

    def trial(self, *, failure=None, export=True, wheel=False, pci=False):
        runner = subprocess.run

        def boot(cmd, **kw):
            if cmd[0] != "guest":
                return runner(cmd, **kw)
            _, directory, fd, copy, phase = cmd
            self.assertNotEqual(self.original.stat().st_ino, copy.stat().st_ino)
            self.assertEqual(copy.stat().st_mode & 0o777, 0o600)
            self.assertEqual(kw["cwd"], directory)
            self.assertTrue(kw["check"])
            self.assertEqual(fd, "HDM")
            ini = (directory / "np2a.ini").read_text().splitlines()
            nd = phase != "--install-display"
            self.assertEqual("rs_nd2=true" in ini, nd)
            self.assertEqual("USE_CLGD=true" in ini, not nd)
            self.assertEqual("USE98PCI=true" in ini, pci)
            self.assertEqual("NP2A_TEST_ND2" in kw["env"], nd)
            self.assertNotIn("NP2A_RS_NPDISP_POINTER", kw["env"])
            self.steps.append(phase)
            if phase == failure:
                raise subprocess.CalledProcessError(1, cmd)
            before, after = {
                "--install-display": (b"Xe10", b"installed"),
                "--select-display": (b"installed", b"primary"),
                "--verify-display": (b"primary", b"unclean verification"),
            }[phase]
            self.assertEqual(copy.read_bytes(), before)
            copy.write_bytes(after)
            if phase == "--verify-display" and failure == "collision":
                self.copy.write_bytes(b"do not replace")

        def mouse(host, root, llvm, disk, **kw):
            self.steps.append("wheel")
            self.assertTrue(kw["npdisp"])
            self.assertEqual(kw["pci"], pci)
            self.assertEqual(disk.read_bytes(), b"primary")
            if export:
                kw["output"].write_bytes(b"wheel")
                if failure == "wheel":
                    raise RuntimeError
            else:
                self.assertIsNone(kw["output"])

        argv = [str(SCRIPT), "--hdi", str(self.original), "--driver", "unused", "--llvm-mingw", "unused"]
        if export:
            argv += ["--output", str(self.copy)]
        if pci:
            argv.append("--pci")
        if wheel:
            argv.append("--install-wheel")
        with patch.dict(SETUP["TEST"], build_host=lambda *a: "guest", run_trial=mouse), \
                patch.dict(SETUP["main"].__globals__, media=lambda *a: "HDM"), \
                patch.object(subprocess, "run", boot), patch.object(sys, "argv", argv), \
                patch.dict(os.environ, NP2A_TEST_ND2="0", NP2A_RS_NPDISP_POINTER="0"), \
                redirect_stdout(StringIO()):
            SETUP["main"]()

    def test_does_not_keep_verification_disk(self):
        self.trial()
        self.assertEqual(self.steps, ["--install-display", "--select-display", "--verify-display"])
        self.assertEqual(self.copy.read_bytes(), b"primary")
        self.assertEqual(self.copy.stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.original.read_bytes(), b"Xe10")

    def test_known_media_only(self):
        with self.assertRaisesRegex(SystemExit, "original Windows"):
            SETUP["media"](self.root, self.root, self.original)

    def test_display_revisions(self):
        win = SETUP["WIN"]
        self.assertEqual(set(win["DISPLAY_DISKS"].values()), {"0.3", "0.4"})
        archive = self.root / "test.zip"
        disk = bytes(1232 * 1024)
        with zipfile.ZipFile(archive, "w") as z:
            z.writestr("npdisp2k.hdm", disk)
        with self.assertRaisesRegex(ValueError, "Unrecognised revision"):
            win["driver_disk"](archive)
        with patch.dict(win["DISPLAY_DISKS"], {hashlib.sha256(disk).hexdigest(): "test"}):
            self.assertEqual(win["driver_disk"](archive), ("NPDISP2K.HDM", disk))
            changed = b"X" + disk[1:]
            with zipfile.ZipFile(archive, "w") as z:
                z.writestr("npdisp2k.hdm", changed)
            with self.assertRaisesRegex(ValueError, "Unrecognised revision"):
                win["driver_disk"](archive)

    def test_stops_if_any_boot_fails(self):
        for step in ("--install-display", "--select-display", "--verify-display"):
            with self.subTest(step=step), self.assertRaises(subprocess.CalledProcessError):
                self.trial(wheel=True, failure=step)
            self.assertEqual(self.steps[-1], step)
            self.assertFalse(self.copy.exists())
            self.assertEqual(self.original.read_bytes(), b"Xe10")

    def test_no_overwrite_at_publication(self):
        with self.assertRaises(FileExistsError):
            self.trial(failure="collision")
        self.assertEqual(self.copy.read_bytes(), b"do not replace")

    def test_optional_wheel_pci_and_trial_only(self):
        self.trial(export=False, wheel=True)
        self.assertFalse(self.copy.exists())
        self.trial(wheel=True, pci=True)
        self.assertEqual(self.copy.read_bytes(), b"wheel")
        self.assertEqual(self.steps.count("wheel"), 2)

    def test_failed_wheel_probe_blocks_publication(self):
        with self.assertRaises(RuntimeError):
            self.trial(failure="wheel", wheel=True)
        self.assertFalse(self.copy.exists())
        self.assertEqual(self.original.read_bytes(), b"Xe10")


if __name__ == "__main__":
    unittest.main()
