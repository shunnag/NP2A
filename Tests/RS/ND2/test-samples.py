#!/usr/bin/env python3
"""Reject incomplete or self-contradictory graphics, wheel and CPU measurements.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
from pathlib import Path
import runpy
import shutil
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch


CHECK = runpy.run_path(str(Path(__file__).resolve().parents[3] / "Scripts/check-rs-win2000-samples"))


class LinkSamples(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "samples.tsv"
        source = CHECK["DOCS"] / "measurements/user-layout17.tsv"
        self.rows = source.read_text(encoding="utf-8").splitlines()

    def read(self, rows):
        self.path.write_text("\n".join(rows) + "\n", encoding="utf-8")
        return CHECK["link_samples"](self.path, ["base", "layout"], 8)

    def test_ratios(self):
        rows = self.read(self.rows)
        self.assertEqual(len(rows), 16)
        self.assertEqual([round(100 * x, 2) for x in CHECK["link_changes"](rows, "layout")],
                         [-0.37, -0.85, -0.85, -0.87, -0.89, -0.82])

    def test_paired_cpu_times(self):
        samples = self.read(self.rows)
        self.assertEqual(CHECK["link_faster"](samples, "base"), (0, 64, 0))
        for scene in CHECK["LINK_SCENES"]:
            # One win, one loss, identical mean. Wall times go the other way.
            samples["base", scene] = [(1, 1, 4, 8), (1, 1, 10, 12)]
            samples["layout", scene] = [(1, 1, 5, 5), (1, 1, 9, 15)]
        self.assertEqual(CHECK["link_faster"](samples, "layout"), (8, 16, 0))
        samples["layout", "high"][0] = (1, 1, 3, 10)
        self.assertEqual(CHECK["link_faster"](samples, "layout"), (9, 16, 1))
        samples["layout", "high"].pop()
        with self.assertRaisesRegex(ValueError, "unpaired"):
            CHECK["link_faster"](samples, "layout")

    def test_changed_work(self):
        for field, value in enumerate(("2", "2", "layout", "high", "191", "1", "0", "-1", "0", "1")):
            rows = self.rows.copy()
            first = rows[1].split("\t")
            first[field] = value
            rows[1] = "\t".join(first)
            with self.subTest(field=field), self.assertRaises(ValueError):
                self.read(rows)

    def test_order_and_completeness(self):
        for rows in (self.rows[:-1], self.rows + self.rows[-1:], self.rows[:9] + self.rows[1:]):
            with self.subTest(length=len(rows)), self.assertRaises(ValueError):
                self.read(rows)
        # All rows and positions present, both builds in the same order on both passes.
        rows = self.rows.copy()
        for i in range(17, 33):
            fields = rows[i].split("\t")
            fields[2] = "base" if i < 25 else "layout"
            rows[i] = "\t".join(fields)
        with self.assertRaisesRegex(ValueError, "reverse"):
            self.read(rows)


class GPUSamples(unittest.TestCase):
    def setUp(self):
        tmp = TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "gpu.tsv"
        source = CHECK["DOCS"] / "measurements/suite17.tsv"
        self.rows = source.read_text(encoding="utf-8").splitlines()

    def totals(self, rows):
        self.path.write_text("\n".join(rows) + "\n", encoding="utf-8")
        return CHECK["gpu_totals"](self.path)

    def test_delivery_and_deadlines(self):
        totals = self.totals(self.rows)
        self.assertEqual((totals["intervals"], totals["late_60"], totals["all_60"],
                          totals["average_60"]), (72113, 4870, 7, 11))
        self.assertEqual((totals["rendered"], totals["submitted"], totals["completed"],
                          totals["not_submitted"]), (72130, 48076, 48076, 24054))
        self.assertAlmostEqual(totals["over_budget_ms"] / 1000, 105.135, places=3)

    def test_ranges_rates_and_delivery(self):
        columns = self.rows[0].split("\t")
        for name, value in (("name", "Nature"), ("guest_unit", "MSprites/s"), ("switch_ms", "1"),
                            ("intervals", "1"), ("loading_first", "2"), ("average_fps", "60"),
                            ("late_60", "1"), ("over_budget_ms", "0"), ("p95_ms", "1"),
                            ("gpu_ms_per_frame", "nan"), ("pending", "1"), ("not_submitted", "1")):
            first = self.rows[1].split("\t")
            first[columns.index(name)] = value
            with self.subTest(name=name), self.assertRaises(ValueError):
                self.totals([self.rows[0], "\t".join(first), *self.rows[2:]])
        for rows in (self.rows[:-1], self.rows + self.rows[-1:], self.rows[:1] + self.rows[2:]):
            with self.assertRaises(ValueError):
                self.totals(rows)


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
