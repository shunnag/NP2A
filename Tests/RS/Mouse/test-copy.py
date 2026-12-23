#!/usr/bin/env python3
"""Test disk staging, rollback and refusal paths without Windows or a toolchain.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
from contextlib import redirect_stdout
from io import StringIO
import os
from pathlib import Path
import runpy
import subprocess
import tempfile
import unittest
from unittest.mock import patch

TEST = runpy.run_path(str(Path(__file__).resolve().parents[3] / "Scripts/test-rs-mouse"))


class WheelCopies(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.original = self.root / "original.hdi"
        self.original.write_bytes(b"NPMOUSE")
        self.output = self.root / "copy.hdi"
        self.events = []

    def trial(self, *, callback=None, export=True, **options):
        run = subprocess.run
        pci = options.get("pci", False)

        def boot(command, **kw):
            if command[0] != "mock-guest":
                return run(command, **kw)
            self.assertTrue(kw["check"])
            _, directory, fd, image, *args = command
            self.assertEqual(fd.read_bytes(), b"floppy")
            self.assertNotEqual(image.stat().st_ino, self.original.stat().st_ino)
            self.assertEqual(image.stat().st_mode & 0o777, 0o600)
            ini = (directory / "np2a.ini").read_text().splitlines()
            self.assertIn("USE98PCI=" + str(pci).lower(), ini)
            mode = args[0] if args else "trial"
            self.events.append(mode)
            if mode == "--installed":
                self.assertEqual(image.read_bytes(), b"RSMOUSE / clean restart")
                image.write_bytes(b"restored NPMOUSE")
            elif mode == "--prepare":
                self.assertEqual(image.read_bytes(), b"NPMOUSE")
                image.write_bytes(b"RSMOUSE / clean restart")
            if callback:
                callback(mode)

        with patch.dict(TEST["MOUSE"], build=lambda *a, **kw: {}, MEDIA={"floppy": lambda _: b"floppy"}), \
                patch.object(subprocess, "run", boot), redirect_stdout(StringIO()):
            TEST["run_trial"]("mock-guest", self.root / "vm", None, self.original,
                              output=self.output if export else None, **options)

    def test_keeps_only_the_clean_restart(self):
        self.trial()
        self.assertEqual(self.events, ["--prepare", "--installed"])
        self.assertEqual(self.output.read_bytes(), b"RSMOUSE / clean restart")
        self.assertEqual(self.original.read_bytes(), b"NPMOUSE")
        self.assertEqual(self.output.stat().st_mode & 0o777, 0o600)
        self.assertFalse(self.output.samefile(self.original))

    def test_existing_pci_mode(self):
        self.trial(pci=True)
        self.assertEqual(self.events, ["--prepare", "--installed"])

    def test_legacy_never_writes_output(self):
        self.trial(export=False, legacy=True)
        self.assertEqual(self.events, ["--legacy"])
        self.assertFalse(self.output.exists())

    def test_never_exports_an_alternate_or_unverified_driver(self):
        for args in [{"trial_driver": b"test"}, {"legacy": True}]:
            with self.assertRaises(ValueError):
                self.trial(**args)
        self.assertEqual(self.events, [])
        self.assertFalse(self.output.exists())

    def test_failed_restore(self):
        def fail(mode):
            if mode == "--installed":
                raise subprocess.CalledProcessError(1, "mock-guest")
        with self.assertRaises(subprocess.CalledProcessError):
            self.trial(callback=fail)
        self.assertFalse(self.output.exists())

    def test_source_changed(self):
        with self.assertRaisesRegex(SystemExit, "Source HDI changed"):
            self.trial(callback=lambda mode: self.original.write_bytes(b"other writer"))
        self.assertFalse(self.output.exists())

    def test_no_overwrite(self):
        def race(mode):
            if mode == "--installed":
                self.output.symlink_to(self.original)
        with self.assertRaises(FileExistsError):
            self.trial(callback=race)
        self.assertTrue(self.output.is_symlink())
        self.assertEqual(self.original.read_bytes(), b"NPMOUSE")


if __name__ == "__main__":
    unittest.main()
