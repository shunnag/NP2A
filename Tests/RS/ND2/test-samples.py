#!/usr/bin/env python3
"""Reject incomplete or self-contradictory graphics, wheel and CPU measurements.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import json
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

    def test_boost_work_is_variable_only_in_boost_mode(self):
        # Keep the frame range and order but permit a different number of
        # presentations as the controller adjusts guest instruction costs.
        rows = [self.rows[0] + "\tboost_saved\tboost_limited\truns\titerations\tipis"]
        for line in self.rows[1:]:
            parts = line.split("\t")
            if parts[2] == "layout":
                parts[2] = "production"
                parts[5] = str(int(parts[5]) + 1)
            rows.append("\t".join(parts) + "\t13\t1\t9\t11\t0")
        self.path.write_text("\n".join(rows) + "\n", encoding="utf-8")
        data, pairs = CHECK["boost_samples"](self.path)
        self.assertEqual(pairs, (64, 0, 0))
        self.assertEqual(data["base", "high"]["frames"], 118 * 8)
        self.assertEqual(data["base", "high"]["presentations"], 9 * 8)
        self.assertEqual(data["production", "high"]["presentations"], 10 * 8)
        self.assertEqual(data["base", "high"]["boost_saved"], 13 * 8)
        self.assertEqual(data["production", "high"]["boost_limited"], 8)
        self.assertEqual(data["base", "high"]["wall_ns"],
                         sum(int(r.split("\t")[9]) for r in rows if "\tbase\thigh\t" in r))
        # Compare matching passes even when production runs first.
        changed = rows.copy()
        for i, value in ((2, "10"), (26, "11")):
            fields = changed[i].split("\t")
            self.assertEqual(fields[2:4], ["base", "high"])
            fields[5] = value
            changed[i] = "\t".join(fields)
        self.path.write_text("\n".join(changed) + "\n", encoding="utf-8")
        self.assertEqual(CHECK["boost_samples"](self.path)[1], (62, 1, 1))
        for field, bad in [(4, "193"), (5, "-1"), (10, "-1"), (11, "193"),
                           (12, "0"), (13, "0"), (14, str(2**64))]:
            changed = rows.copy()
            parts = rows[1].split("\t")
            parts[field] = bad
            changed[1] = "\t".join(parts)
            self.path.write_text("\n".join(changed) + "\n", encoding="utf-8")
            with self.subTest(field=field), self.assertRaises(ValueError):
                CHECK["boost_samples"](self.path)
        self.path.write_text("\n".join(r.replace("\t13\t1\t9\t11\t0", "\t0\t0\t9\t11\t0")
                                       if "\tbase\t" in r else r for r in rows), encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "no boosted work for base"):
            CHECK["boost_samples"](self.path)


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
        self.assertAlmostEqual(totals["game_over_ms"] / 1000, 101.303, places=3)
        self.assertAlmostEqual(totals["capture_s"], 821.418, places=3)
        self.assertAlmostEqual(totals["elapsed_s"], 593.640, places=3)
        self.assertAlmostEqual(totals["loading_ms"] / 1000, 215.924, places=3)
        self.assertAlmostEqual(totals["switch_ms"] / 1000, 11.854, places=3)
        self.assertEqual(totals["normal_pacing_floor_late_60"], 107)
        self.assertEqual(totals["worst_test"], "Car Chase High")
        self.assertAlmostEqual(totals["worst_ms"], 6536.887, places=3)

    def test_impossible_interval_totals(self):
        columns = self.rows[0].split("\t")
        # Every interval in Car Chase High is late. Its total duration
        # already fixes the excess. A plausible extra millisecond is wrong.
        # The two percentile changes still have the right ordering and
        # late counts, but entail impossible total durations.
        for index, name, value in ((2, "over_budget_ms", "31192.279333333332"),
                                   (8, "p50_ms", "1"), (2, "p95_ms", "5000")):
            rows = self.rows.copy()
            fields = rows[index].split("\t")
            fields[columns.index(name)] = value
            rows[index] = "\t".join(fields)
            with self.subTest(name=name), self.assertRaises(ValueError):
                self.totals(rows)

    def test_one_nanosecond_around_deadline(self):
        columns = self.rows[0].split("\t")
        first = dict(zip(columns, self.rows[1].split("\t")))
        n = int(first["intervals"])
        other_late = 4870 - int(first["late_60"])
        for ns in (16_666_666, 16_666_667):
            late = n if ns * 60 > 1_000_000_000 else 0
            first.update(elapsed_s=ns * n / 1e9, average_fps=1e9 / ns,
                         p50_ms=ns / 1e6, p95_ms=ns / 1e6, worst_ms=ns / 1e6,
                         late_60=late, over_budget_ms=late * (ns * 60 - 1_000_000_000) / 60_000_000)
            rows = self.rows.copy()
            rows[1] = "\t".join(str(first[k]) for k in columns)
            with self.subTest(ns=ns):
                self.assertEqual(self.totals(rows)["late_60"], other_late + late)

    def test_table_from_reports(self):
        # Reconstruct just the numeric inputs. No Windows trace or disk
        # is needed to check the join and the output column selection.
        host = self.totals(self.rows)
        host.update(full_suite=True, selected_2001=list(range(1, 18)),
                    mode_change_after_last=True, tests=[])
        guest = dict(score=3906, results=[])
        for line in self.rows[1:]:
            row = dict(zip(CHECK["GPU_COLUMNS"], line.split("\t")))
            name, value, unit = (row.pop(k) for k in ("name", "guest_value", "guest_unit"))
            guest["results"].append([name, value if unit == "fps" else f"{value} {unit}"])
            test = {key: json.loads(x) if x else None for key, x in row.items()}
            delivery = {key: test.pop(key) for key in CHECK["GPU_DELIVERY"]}
            delivery.update(surface="detached", shown=0)
            host["tests"].append(dict(test, name=name, delivery=delivery, extra="not exported"))

        root = self.path.parent
        data, screen, table = root / "host.json", root / "guest.json", root / "new.tsv"

        def write():
            data.write_text(json.dumps(host), encoding="utf-8")
            screen.write_text(json.dumps(guest), encoding="utf-8")
            return CHECK["write_gpu_table"](data, screen, table)

        for obj, key, bad in ((host, "full_suite", False), (host, "mode_change_after_last", False),
                              (host, "late_60", 1), (host, "capture_s", 1), (guest, "score", True),
                              (guest, "results", guest["results"][:-1]),
                              (guest["results"][0], 0, "Nature"),
                              (guest["results"][0], 1, "1 MTexels/s"),
                              (guest["results"][0], 1, "24.7\tprivate"),
                              (host["tests"][1], "thread_ms_per_frame", None),
                              (host["tests"][-1]["delivery"], "surface", "attached")):
            with self.subTest(key=key):
                old = obj[key]
                obj[key] = bad
                with self.assertRaises(ValueError):
                    write()
                self.assertFalse(table.exists())
                obj[key] = old
        self.assertEqual(write(), 3906)
        with self.assertRaises(FileExistsError):
            write()
        self.assertEqual(table.read_bytes(), self.path.read_bytes())

        table = root / "cpu.tsv"
        last = host["tests"][-1]
        del last["gpu_ms_per_frame"]
        last.update(commands=0, measured=0, direct=100, metal=0)
        for key, bad in (("commands", 1), ("measured", 1), ("metal", 1), ("direct", 0),
                         ("commands", False), ("direct", True)):
            with self.subTest(key=key, bad=bad):
                old = last[key]
                last[key] = bad
                with self.assertRaises(ValueError):
                    write()
                self.assertFalse(table.exists())
                last[key] = old
        self.assertEqual(write(), 3906)
        row = dict(zip(CHECK["GPU_COLUMNS"], table.read_text().splitlines()[-1].split("\t")))
        self.assertEqual(row["gpu_ms_per_frame"], "0.0")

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
