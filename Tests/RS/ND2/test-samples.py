#!/usr/bin/env python3
"""Reject incomplete or self-contradictory GDI and wheel measurements.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
from pathlib import Path
import runpy
import shutil
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch


CHECK = runpy.run_path(str(Path(__file__).resolve().parents[3] / "Scripts/check-rs-win2000-samples"))


class Measurements(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        for name in ("windows2000-nd2-gdi.tsv", "windows2000-nd2-movsd.tsv", "windows2000-nd2.md",
                     "windows2000-rs2d.tsv", "windows2000-rs2d.md",
                     "windows2000-scroll.tsv", "windows2000-entry.tsv", "windows2000-wheel.md"):
            shutil.copyfile(CHECK["DOCS"] / name, self.root / name)
        redirect = patch.dict(CHECK["check_drawing"].__globals__, DOCS=self.root)
        redirect.start()
        self.addCleanup(redirect.stop)

    def change(self, filename, edits):
        path = self.root / ("windows2000-" + filename)
        original = path.read_text(encoding="utf-8")
        for before, after in edits:
            with self.subTest(before=before, after=after):
                self.assertIn(before, original)
                path.write_text(original.replace(before, after, 1), encoding="utf-8")
                with self.assertRaises(ValueError):
                    self.check()
        path.write_text(original, encoding="utf-8")

    def check(self):
        series = list(CHECK["check_drawing"]())
        self.assertEqual(len(series), 7)
        for *_, pair in series:
            self.assertEqual(list(map(len, pair)), [6, 6])
        CHECK["check_scroll"]()

    def test_reports(self):
        self.check()
        self.change("nd2.md", [("38.38 ms", "38.37 ms")])
        self.change("wheel.md", [("2 / 3 → 1 / 2", "2 / 3 → 1 / 1")])

    def test_gdi(self):
        self.change("nd2-gdi.tsv", [
            ("237237", "237236"), ("cb9ac722", "cb9ac723"), ("36400000", "0"),
            ("9379690", "4294967296"), ("\t203\n", "\t192\n"),
            ("RSTEXT\t1\tRS\t2", "RSTEXT\t1\tRS\t1"), ("RSFX\t1\tRS", "RSFX\t1\tWindows"),
        ])
        path = self.root / "windows2000-nd2-gdi.tsv"
        path.write_bytes(path.read_bytes().rsplit(b"\n", 2)[0])
        with self.assertRaises(ValueError):
            self.check()

    def test_movsd(self):
        self.change("nd2-movsd.tsv", [
            ("RSCOPY\t2\tBus", "RSCOPY\t2\tRS"), ("f28c22ad", "00000000"),
            ("271128", "271129"), ("RSCOPY\t4", "RSCOPY\t3"),
        ])

    def test_regions(self):
        self.change("rs2d.tsv", [
            ("RSCOPY\t2\tWindows", "RSCOPY\t2\tRS"), ("cbb2d7e6", "f28c22ad"),
            ("f28c22ad", "00000000"), ("RSCOPY-Mixed\t3", "RSCOPY-Mixed\t4"),
        ])

    def test_wheel(self):
        self.change("entry.tsv", [
            ("before\tXe10", "after\tXe10"), ("-120", "120"), ("NPDISP\t1", "NPDISP\t0"),
            ("-120\t3", "-120\t0"), ("0\t0\t0\t0\t1\n", "1\t-120\t3\t0\t1\n"),
        ])
        self.change("scroll.tsv", [
            ("2x94,3x2", "2x93,3x2"), ("2x94,3x2", "2x94,2x2"),
            ("2x94,3x2", "3x2,2x94"), ("2x94,3x2", "2x94,13x2"),
            ("2x94,3x2", "5x96"), ("2x51,3x45", "2x52,3x44"),
            ("1x45,2x50,3x1", "1x45,2x44,3x7"), ("\t17\n", "\t16\n"),
        ])


if __name__ == "__main__":
    unittest.main()
