#!/usr/bin/env python3
"""Revisit the five controlled trials in Docs/{ja,en}/ymfm-experiments.md.

Only temporary source copies change. No benchmark switches in production.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import csv
from pathlib import Path
import random
import shutil
from statistics import median
import subprocess
import sys

from breakdown import collect

VARIANTS = {
    "edges-only": ("np2_ymfm.cpp", "if (density <= 64)", "(void)density; if (true)"),
    "wide-only": ("np2_rate.h", "if (filter.narrow32)", "if (false)"),
    "no-jump": ("np2_ymfm.cpp", "while (shifts >= jump_size)", "while (false)"),
    "block-64": ("np2_fm.h", "span = 128;", "span = 64;"),
    "block-256": ("np2_fm.h", "span = 128;", "span = 256;"),
}
TRIALS = 7
SECONDS = 16


def compile_copy(directory, adapter, name, compiler, flags, change, occurrences=1):
    """Build one isolated test with a known number of substitutions."""
    source = directory / (name + "-src")
    source.mkdir()
    for pattern in ("*.cpp", "*.h"):
        for path in adapter.glob(pattern):
            shutil.copyfile(path, source / path.name)
    filename, before, after = change
    target = source / filename
    contents = target.read_text()
    if contents.count(before) != occurrences:
        sys.exit(f"{name}: review the experiment for {filename}")
    target.write_text(contents.replace(before, after))
    tests = Path(__file__).resolve().parent
    # The test translation units must include the variant's headers, too.
    subprocess.run([compiler, "-I", source, *flags, tests / "check.cpp",
                    source / "np2_ymfm.cpp", source / "np2_ymfm_aux.cpp",
                    source / "np2_opl.cpp", tests / "tables.cpp",
                    "-o", directory / name], check=True)


def build(directory, adapter, name, compiler, flags):
    compile_copy(directory, adapter, name, compiler, flags, VARIANTS[name])
    subprocess.run([directory / name, directory / "check.bin"], check=True,
                   stdout=subprocess.DEVNULL)
    subprocess.run(["cmp", directory / "reference.bin", directory / "check.bin"],
                   check=True, stdout=sys.stderr)
    print(f"{name} PCM and state match the scalar reference", file=sys.stderr)


def main(directory, show_samples, adapter, compiler, flags):
    for name in VARIANTS:
        build(directory, adapter, name, compiler, flags)
    binaries = ("native", *VARIANTS)
    random_order = random.Random(149)
    output = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    header = ["experiment", "Hz", "case", "trials", "seconds", "baseline", "candidate",
              "baseline_ms_per_second", "candidate_ms_per_second", "speedup", "clock"]
    if show_samples:
        header += ["peak", "clips"]
        header.extend(f"{field}_{i + 1}" for field in header[7:9] for i in range(TRIALS))
    output.writerow(header)
    for rate in (11025, 44100, 96000):
        order = []
        for _ in range(TRIALS):
            trial = list(range(len(binaries)))
            random_order.shuffle(trial)
            order.extend(trial)
        results, peaks = collect(directory, binaries, order, rate, SECONDS)
        for (hz, scene), times in results.items():
            baseline = median(times[0])
            for name, samples in zip(binaries[1:], times[1:]):
                candidate = median(samples)
                row = ["controlled", hz, scene, TRIALS, SECONDS, "current", name,
                       f"{baseline:.6f}", f"{candidate:.6f}", f"{baseline / candidate:.3f}", "wall"]
                if show_samples:
                    row += [peaks[hz, scene], 0]
                    row.extend(f"{ms:.6f}" for ms in times[0] + samples)
                output.writerow(row)
        sys.stdout.flush()
        print(f"{rate} Hz verified and measured", file=sys.stderr)


if __name__ == "__main__":
    main(Path(sys.argv[1]), sys.argv[2] == "1", Path(sys.argv[3]), sys.argv[4], sys.argv[5:])
