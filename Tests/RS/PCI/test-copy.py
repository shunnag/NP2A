#!/usr/bin/env python3
"""Check publication and rollback on tiny dummy files without Windows.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
from contextlib import redirect_stdout
from io import StringIO
from pathlib import Path
import os
import runpy
import subprocess
import tempfile
import unittest
from unittest.mock import patch

PCI = runpy.run_path(str(Path(__file__).resolve().parents[3] / "Scripts/prepare-rs-win2000-pci"))


class Copies(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.tmp = Path(folder.name)
        self.original = self.tmp / "original.hdi"
        self.original.write_bytes(b"original")
        self.path = self.tmp / "prepared.hdi"

    def run_trial(self, action, **kw):
        # Only stub the guest boots. Use the same HDI copying code as the CLI.
        original_run = subprocess.run

        def run(command, **options):
            if command[0] == "mock-guest":
                self.assertTrue(options["check"])
                target = command[-1]
                self.assertFalse(self.original.samefile(target))
                self.assertEqual(target.stat().st_mode & 0o777, 0o600)
                action(command[2], target)
                return
            return original_run(command, **options)

        ceiling = PCI["windows"].__globals__
        with patch.dict(ceiling, build_guest=lambda *a, **k: "mock-disk"), \
                patch.object(subprocess, "run", run), redirect_stdout(StringIO()):
            PCI["windows"]("mock-guest", self.tmp, None, self.original, output=self.path, **kw)

    def boot(self, operation, target):
        if operation == "prepare":
            self.assertEqual(target.read_bytes(), b"original")
            target.write_bytes(b"clean restart")
        else:
            self.assertEqual(operation, "0")
            self.assertEqual(target.read_bytes(), b"clean restart")
            target.write_bytes(b"verification in progress")

    def test_export_only_shutdown_disk(self):
        self.run_trial(self.boot)
        self.assertEqual(self.original.read_bytes(), b"original")
        self.assertEqual(self.path.read_bytes(), b"clean restart")
        self.assertEqual(self.path.stat().st_mode & 0o777, 0o600)
        self.assertFalse(self.path.samefile(self.original))

    def test_failed_validation_never_exports(self):
        def fail(operation, target):
            self.boot(operation, target)
            if operation != "prepare":
                raise subprocess.CalledProcessError(1, "mock-guest")
        with self.assertRaises(subprocess.CalledProcessError):
            self.run_trial(fail)
        self.assertEqual(self.original.read_bytes(), b"original")
        self.assertFalse(os.path.lexists(self.path))

    def test_source_changed(self):
        def change(operation, target):
            self.boot(operation, target)
            self.original.write_bytes(b"other writer")
        with self.assertRaisesRegex(SystemExit, "Source HDI changed"):
            self.run_trial(change)
        self.assertEqual(self.original.read_bytes(), b"other writer")
        self.assertFalse(os.path.lexists(self.path))

    def test_destination_appeared(self):
        def publish_elsewhere(operation, target):
            self.boot(operation, target)
            if operation == "0":
                self.path.symlink_to(self.original)
        with self.assertRaises(FileExistsError):
            self.run_trial(publish_elsewhere)
        self.assertTrue(self.path.is_symlink())
        self.assertEqual(self.original.read_bytes(), b"original")

    def test_no_export_for_lab(self):
        for params in [dict(count=1), dict(prepare=False), dict(extra=lambda: None), dict(query=lambda: None)]:
            with self.assertRaises(ValueError):
                self.run_trial(self.boot, **params)
        self.assertFalse(os.path.lexists(self.path))


if __name__ == "__main__":
    unittest.main()
