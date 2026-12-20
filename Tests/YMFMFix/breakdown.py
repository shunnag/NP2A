#!/usr/bin/env python3
"""Time the four verified binaries built by Scripts/test-ymfm --breakdown.

All times are milliseconds per synthesised second. Each binary occupies
each position twice, once in the first half and once in the second.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import csv
import math
from pathlib import Path
import statistics
import subprocess
import sys

BINARIES = ("reference", "reference-neon", "optimized-scalar", "native")
RATES = (11025, 22050, 44100, 48000, 88200, 96000)
SECONDS = 8
ORDER = (0, 1, 2, 3, 3, 2, 1, 0)


def collect(directory, binaries, order, rate, seconds):
    """Run every build in the given order. Check every timed scene, too."""
    results = {}
    expected = {}
    for index in order:
        program = directory / binaries[index]
        report = subprocess.check_output(
            [program, "--time", str(seconds), str(rate)], text=True)
        observed = {}
        for line in report.splitlines():
            hz, scene, milliseconds, peak, clips = line.split()
            key = (int(hz), scene)
            elapsed = float(milliseconds)
            if key in observed or int(clips) or not math.isfinite(elapsed) or elapsed <= 0:
                sys.exit(f"{program.name} invalid timing at {rate} Hz: {line}")
            observed[key] = int(peak)
            results.setdefault(key, [[] for _ in binaries])[index].append(elapsed)
        if not expected:
            expected = observed
        if not observed or expected != observed:
            sys.exit(f"{program.name} at {rate} Hz: cases or signal peaks differ")
    return results, expected


def measure(directory, rate, show_samples):
    # Balance both order and immediate predecessor across each four runs.
    sequence = [(shift + offset) % 4 for shift in ORDER for offset in (0, 1, 3, 2)]
    results, expected = collect(directory, BINARIES, sequence, rate, SECONDS)
    for (hz, scene), trials in results.items():
        a, b, c, d = map(statistics.median, trials)
        row = [hz, scene, len(trials[0]), *(f"{t:.6f}" for t in (a, b, c, d)),
               *(f"{ratio:.3f}" for ratio in (a / b, a / c, c / d, a / d)),
               expected[hz, scene], 0]
        if show_samples:
            row.extend(f"{elapsed:.6f}" for times in trials for elapsed in times)
        yield row


def main(directory, show_samples):
    output = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    header = ["Hz", "case", "trials", "reference_scalar_ms", "reference_neon_ms",
              "optimized_scalar_ms", "optimized_neon_ms", "neon_reference_speedup",
              "scalar_speedup", "neon_optimized_speedup", "total_speedup", "peak", "clips"]
    if show_samples:
        header.extend(f"{field}_{i + 1}" for field in header[3:7] for i in range(len(ORDER)))
    output.writerow(header)
    for rate in RATES:
        output.writerows(measure(directory, rate, show_samples))
        sys.stdout.flush()
        print(f"{rate} Hz verified and measured", file=sys.stderr)


if __name__ == "__main__":
    main(Path(sys.argv[1]), sys.argv[2] == "1")
