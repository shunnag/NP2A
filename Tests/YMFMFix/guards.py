#!/usr/bin/env python3
"""Check the negative controls in Docs/{ja,en}/ymfm-experiments.md.

Run via Scripts/test-ymfm --guards after refreshing upstream. The ordinary
binaries must agree first. Each new binary gets exactly one deliberate fault.
An unexpected failure (including a build error) fails the experiment.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
from pathlib import Path
import re
import subprocess
import sys

from variants import compile_copy

# Label, file, original, replacement, expected occurrences, failed REQUIRE.
# Keep the diagnostic independent of line numbers. The stereo shortcut
# occurs in the single-frame and block paths, so change both together.
GUARDS = (
    ("phase", "np2_fm.h", "op->m_phase += op->m_cache.phase_step * ticks;",
     "op->m_phase += (op->m_cache.phase_step * ticks) & ~1023u;", 1,
     "check_operator_tables(chip.m_fm)"),
    ("envelope", "np2_fm.h", " + wait * divider);", " + wait * divider + 1);", 1,
     "check_operator_tables(chip.m_fm)"),
    ("sustain", "np2_fm.h", "(level >> Reg::EG_SUSTAIN_SHIFT) == target",
     "(level >> Reg::EG_SUSTAIN_SHIFT) >= target", 1, "check_sustain(chip.m_fm, sl)"),
    ("eg-width", "np2_fm.h", "Reg::EG_COUNTER_BITS + 2", "Reg::EG_COUNTER_BITS + 4", 1,
     "save(a.get()) == save(b.get())"),
    ("stereo", "np2_rate.h", "matching >= filter.taps", "matching > 0", 2,
     "l == expected[index].data[0] && r == expected[index].data[1]"),
    ("period", "np2_ymfm.cpp", "ticks + std::min(count, period - 1);", "ticks + count;", 1,
     "save(d.get()) == save(single.get())"),
    ("dc", "np2_ymfm.cpp", "(alpha & 1) ? ac * alpha / 2 : ac * (alpha / 2);",
     "ac * (alpha / 2);", 1, "pcm[2 * i] == expected && pcm[2 * i + 1] == expected"),
    ("dac", "np2_ymfm.cpp", "int16_t(this->m_dac_data << 7) >> 7;",
     "(int16_t(this->m_dac_data << 7) >> 7) & ~1;", 1,
     "pcm[2 * i + c] == convolve(filter, signal[c], at) * 3 / 2"),
    ("prepare", "np2_fm.h", "interval = 4096;", "interval = 4097;", 1,
     "state == save(b.get())"),
    ("csm", "np2_ymfm.cpp", "engine.*P::dirty = dirty;",
     "engine.*P::dirty = Engine::ALL_CHANNELS;", 1, "state == save(d)"),
    ("rhythm", "np2_fm.h", "if (fm.regs().rhythm_enable()) return false;",
     "/* allow reordering */", 1, "x[t].data[c] == y[t].data[c]"),
    ("resume", "np2_ymfm.cpp", "if (!state.saving()) resting = false;",
     "/* keep stale silence */", 1, "out == render(step.get(), count, mix, 1)"),
)


def main(directory, adapter, compiler, flags):
    for name, file, original, broken, count, expected in GUARDS:
        compile_copy(directory, adapter, name, compiler, flags, (file, original, broken), count)
        result = subprocess.run([directory / name, directory / "check.bin"],
                                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
        # A crash, a different assertion or a silent byte mismatch is not
        # evidence that the specific local check still catches this fault.
        assertion = re.search(r"check\.cpp:\d+: (.+)$", result.stderr.rstrip())
        if result.returncode != 1 or not assertion or assertion[1] != expected:
            sys.exit(f"{name}: expected assertion {expected!r}, got status "
                     f"{result.returncode}\n{result.stderr}")
        print(f"{name} detected by {expected}", flush=True)
    print(f"All {len(GUARDS)} deliberate faults detected")


if __name__ == "__main__":
    main(Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3], sys.argv[4:])
