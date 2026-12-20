#!/usr/bin/env python3
"""Measure the 86 board's first FM and SSG notes in the sound-check.S disk.

Input is the complete WAV from a deterministic 1,040-frame headless run,
with both volumes at 64. See Docs/ja/sound.md or Docs/en/sound.md.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
from array import array
import csv
import math
from pathlib import Path
import sys
import wave

# Entry 15 in sound-check.S. A4 here is the nearest register setting
# for each part, not exactly 440 Hz or even identical across both parts.
FM_HZ = 0x410 * (1 << (4 - 1)) * (7_987_200 / 144) / (1 << 20)
SSG_HZ = 7_987_200 / (64 * 284)
FRAMES = 1040


def tone(samples, rate):
    # Interpolate rising crossings and fit a line to all of them. The
    # slope is the period in samples. A fixed threshold also works for
    # the unipolar SSG output.
    edges = [i + (100 - a) / (b - a) for i, (a, b) in
             enumerate(zip(samples, samples[1:])) if a <= 100 < b]
    if not 28 <= len(edges) <= 34:
        raise ValueError(f"expected about 31 periods of A4, got {len(edges)} crossings")
    centre = (len(edges) - 1) / 2
    slope = (sum((i - centre) * t for i, t in enumerate(edges)) /
             sum((i - centre) ** 2 for i in range(len(edges))))
    rms = math.sqrt(sum(x * x for x in samples) / len(samples))
    return rate / slope, rms


def cents(frequency, target):
    value = round(1200 * math.log2(frequency / target), 2)
    return f"{value + 0.0:.2f}"  # Print both signs of zero as 0.00.


def measure(path):
    with wave.open(str(path), "rb") as wav:
        rate, length = wav.getframerate(), wav.getnframes()
        if wav.getnchannels() != 2 or wav.getsampwidth() != 2 or not 18.3 < length / rate < 18.6:
            raise ValueError("expected a full 1,040-frame run in 16-bit stereo")
        pcm = array("h", wav.readframes(length))
    if len(pcm) != 2 * length:
        raise ValueError("truncated WAV")
    if sys.byteorder != "little":
        pcm.byteswap()
    # Ignore the quieter startup beep. The guest waits eight retraces
    # per note and plays the first SSG note eight notes after the FM one.
    left = pcm[::2]
    start = next((i for i, sample in enumerate(left) if abs(sample) > 2300), None)
    if start is None:
        raise ValueError("missing FM tone")

    def note(index):
        offset = start + round(index * 8 * length / FRAMES)
        a = offset + round(0.040 * rate)
        b = offset + round(0.110 * rate)
        return tone(left[a:b], rate)

    fm, fm_rms = note(0)
    ssg, ssg_rms = note(8)
    return (path.name, rate, start, f"{fm:.3f}", cents(fm, FM_HZ),
            f"{ssg:.3f}", cents(ssg, SSG_HZ),
            f"{fm_rms:.2f}", f"{ssg_rms:.2f}", f"{100 * ssg_rms / (math.sqrt(2) * fm_rms):.2f}",
            pcm.count(-32768) + pcm.count(32767))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav", type=Path, nargs="+")
    args = parser.parse_args()
    output = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    output.writerow(("file", "Hz", "start_frame", "FM_Hz", "FM_cents", "SSG_Hz", "SSG_cents",
                     "FM_RMS", "SSG_RMS", "SSG_percent", "clips"))
    for path in args.wav:
        try:
            output.writerow(measure(path))
        except (OSError, EOFError, ValueError, wave.Error) as e:
            sys.exit(f"{path}: {e}")


if __name__ == "__main__":
    main()
