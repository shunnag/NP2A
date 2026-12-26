#!/usr/bin/env python3
"""RS3D clone and rollback checks. Use dummy media and no Windows installation.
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

V2 = runpy.run_path(str(Path(__file__).resolve().parents[3] / "Scripts/test-rs-voodoo2"))
PCI = V2["PCI"]


class Clones(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.root = Path(directory.name)
        self.source = self.root / "before.hdi"
        self.source.write_bytes(b"first")
        self.output = self.root / "with RS3D.hdi"
        self.confirmed = []
        self.failure = None

    def trial(self, cards=2, prepare=False):
        original_run = subprocess.run

        def media(tmp, llvm, *, extra):
            self.assertIs(extra.func, V2["dx_files"])
            self.assertTrue(extra.keywords["rs3d"])
            files = {name: b"data" for name in (("RS3D.INF", "RS3D.SYS") if tmp.name == "install"
                                                else ("RSDEMO.EXE", "RSDX7.EXE", "RSTEX.EXE"))}
            if self.failure == "extra" and tmp.name == "reopen":
                files["RS3D.SYS"] = b"unexpected"
            files["RSPCI.EXE"] = b"guest"
            fd = tmp / "guest.hdm"
            fd.write_bytes(PCI["MEDIA"]["floppy"](files))
            return fd

        def run(cmd, **options):
            if cmd[0] != "fake":
                return original_run(cmd, **options)
            self.assertTrue(options["check"])
            mode, target = cmd[2], cmd[-1]
            self.confirmed.append(mode)
            self.assertFalse(self.source.samefile(target))
            self.assertEqual(target.stat().st_mode & 0o777, 0o600)
            if self.failure == mode:
                raise subprocess.CalledProcessError(1, cmd)
            if mode.startswith("ri"):
                self.assertEqual(target.read_bytes(), b"migrated" if prepare else b"first")
                target.write_bytes(b"stopped")
                return
            self.assertEqual(target.read_bytes(), b"stopped")
            target.write_bytes(b"running")
            if self.failure == "source":
                self.source.write_bytes(b"changed")
            if self.failure == "candidate":
                (self.root / "install/system.hdi").write_bytes(b"late write")
            if self.failure == "link":
                self.output.symlink_to(self.source)

        def migrate(binary, tmp, llvm, source, *, output):
            self.assertEqual(source, self.source)
            output.write_bytes(b"migrated")

        with patch.dict(PCI, build_guest=media, windows=migrate), patch.object(subprocess, "run", run), \
                redirect_stdout(StringIO()):
            V2["prepare_rs3d"]("fake", self.root, None, self.source, cards, prepare, self.output)

    def test_restart_and_reopen(self):
        self.trial()
        self.assertEqual(self.confirmed, ["ri2", "rv2"])
        self.assertEqual(self.output.read_bytes(), b"stopped")
        self.assertEqual(self.output.stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.source.read_bytes(), b"first")

    def test_pci_first(self):
        self.trial(1, True)
        self.assertEqual(self.confirmed, ["ri1", "rv1"])
        self.assertEqual(self.output.read_bytes(), b"stopped")
        self.assertEqual(self.source.read_bytes(), b"first")

    def abort(self, reason, error):
        self.failure = reason
        with self.assertRaises(error):
            self.trial()
        self.assertFalse(os.path.lexists(self.output))

    def test_install_failed(self):
        self.abort("ri2", subprocess.CalledProcessError)
        self.assertEqual(self.confirmed, ["ri2"])

    def test_reopen_failed(self):
        self.abort("rv2", subprocess.CalledProcessError)

    def test_modified_source(self):
        self.abort("source", SystemExit)

    def test_candidate_in_use(self):
        self.abort("candidate", SystemExit)

    def test_driver_on_verification_disk(self):
        self.abort("extra", SystemExit)

    def test_link_race(self):
        self.failure = "link"
        with self.assertRaises(FileExistsError):
            self.trial()
        self.assertTrue(self.output.is_symlink())
        self.assertEqual(self.source.read_bytes(), b"first")

    def test_existing_output(self):
        self.output.write_bytes(b"important")
        with self.assertRaises(ValueError):
            self.trial()
        self.assertFalse(self.confirmed)
        self.assertEqual(self.output.read_bytes(), b"important")


if __name__ == "__main__":
    unittest.main()
