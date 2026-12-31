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
            nd2 = options.get("npdisp", False)
            self.assertIn("USE_CLGD=" + str(not nd2).lower(), ini)
            self.assertEqual("rs_nd2=true" in ini, nd2)
            self.assertEqual("NP2A_TEST_ND2" in kw["env"], nd2)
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

    def test_existing_npdisp_mode(self):
        self.trial(npdisp=True, pci=True)
        self.assertEqual(self.events, ["--prepare", "--installed"])

    def pointers(self, fail=False):
        run = subprocess.run

        def boot(command, **kw):
            if command[0] != "mock-guest":
                return run(command, **kw)
            _, directory, enabled, hdi, option = command
            self.assertEqual(option, "--pointer")
            self.assertEqual(kw["cwd"], directory)
            self.assertEqual(kw["env"]["NP2A_RS_NPDISP_POINTER"], enabled)
            self.assertEqual(hdi.read_bytes(), b"NPMOUSE")
            self.assertFalse(hdi.samefile(self.original))
            hdi.write_bytes(b"test only")
            self.events.append(enabled)
            data = b"x" if fail and len(self.events) == 3 else b"y"
            (directory / "samples.rgb").write_bytes(data * 3 * 480 * 256 * 3)

        with patch.object(subprocess, "run", boot), redirect_stdout(StringIO()):
            TEST["run_pointer"]("mock-guest", self.root, self.original)

    def test_pointer_order_and_isolation(self):
        self.pointers()
        self.assertEqual(self.events, ["1", "0", "0", "1"])
        self.assertEqual(list(self.root.iterdir()), [self.original])

    def test_pointer_mismatch(self):
        with self.assertRaisesRegex(SystemExit, "regions differ"):
            self.pointers(fail=True)
        self.assertEqual(self.events, ["1", "0", "0"])
        self.assertEqual(self.original.read_bytes(), b"NPMOUSE")

    def scrolls(self, *, npdisp=True, fail=False):
        run = subprocess.run

        def boot(command, **kw):
            if command[0] != "mock-guest":
                return run(command, **kw)
            _, directory, fd, image, mode = command
            self.assertEqual(mode, "--scroll")
            self.assertEqual(TEST["MOUSE"]["MEDIA"]["read_disk"](fd.read_bytes()),
                             {"RSWCHECK.EXE": b"edit control"})
            self.assertFalse(image.samefile(self.original))
            self.assertEqual(image.read_bytes(), b"NPMOUSE")
            image.write_bytes(b"writes by the guest")
            self.assertNotIn("NP2A_RS_UNRELATED", kw["env"])
            self.assertEqual("NP2A_TEST_ND2" in kw["env"], npdisp)
            self.events.append(kw["env"].get("NP2A_RS_NPDISP_TEXT"))
            data = bytearray(17 * 224 * 144 * 3)
            if fail and len(self.events) == 3:
                data[-1] += 1
            (directory / "scroll.bgr").write_bytes(data)

        def probe(tmp, llvm, *, trial, scroll):
            self.assertTrue(trial and scroll)
            return {"RSWCHECK.EXE": b"edit control", "RSWON.EXE": b"never install"}

        with patch.dict(os.environ, NP2A_RS_UNRELATED="ignore"), patch.dict(TEST["MOUSE"], build=probe), \
             patch.object(subprocess, "run", boot), redirect_stdout(StringIO()):
            TEST["run_scroll"]("mock-guest", self.root, None, self.original, npdisp=npdisp, pci=False)

    def test_scroll_isolation_and_order(self):
        self.scrolls()
        self.assertEqual(self.events, ["1", "0", "0", "1"])
        self.assertFalse(any(self.root.glob("scroll-*")))
        self.assertEqual(self.original.read_bytes(), b"NPMOUSE")

    def test_scroll_xe10(self):
        self.scrolls(npdisp=False)
        self.assertEqual(self.events, [None])

    def test_scroll_one_channel_differs(self):
        with self.assertRaisesRegex(SystemExit, "settled pixels"):
            self.scrolls(fail=True)
        self.assertEqual(self.events, ["1", "0", "0"])
        self.assertFalse(any(self.root.glob("scroll-*")))
        self.assertEqual(self.original.read_bytes(), b"NPMOUSE")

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
