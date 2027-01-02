"""Keep both GDC comparisons distinct in the RS timing report."""
# Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
from pathlib import Path
import runpy

read = runpy.run_path(str(Path(__file__).resolve().parents[2] / "Scripts/report-rs"))["read_release"]
version = "0.86.104.260905.24"
raw = "Building v" + version
legacy = raw + " (RS minus 0229)"
fixed = raw + " + 0229"
enabled = "Checking NP2A_RS=1 against v" + version + " + 0229"
row = "pc9821 alu OK 1200 15.00 5.00 3.000x | 10/4 20/6"
ok = "OK 166 cases with the release driver, including both state directions"


def parse(*lines):
    return read(("\n".join(lines) + "\n").encode("ascii"))


def reject(*lines):
    try:
        parse(*lines)
    except SystemExit:
        return
    raise AssertionError("unexpectedly accepted log " + repr(lines))


plain, title = parse(raw, row, ok)
assert title == version
paired, title = parse(legacy, ok, fixed, enabled, row, ok)
assert title == version + " + 0229"
assert paired == plain == {"alu / 1200 F": {"release": [10, 20], "auto": [4, 6]}}
reject(legacy, row, ok)
reject(fixed, enabled, row, ok)
reject(legacy, fixed, enabled, row, ok)
reject(legacy, ok, fixed, enabled, row)
reject(legacy, ok, fixed, enabled, row, ok.replace("166", "165"))
reject(legacy, ok, fixed.replace(".24", ".25"), enabled, row, ok)
reject(legacy, row, ok, fixed, enabled, row, ok)
reject(legacy, ok, fixed, row, enabled, ok)
reject(legacy, ok, fixed, row, ok)
reject(legacy, ok, fixed, enabled, row, ok, raw, row, ok)
print("Release report: original and paired GDC runs, labels, sample ownership and completion OK")
