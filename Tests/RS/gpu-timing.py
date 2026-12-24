"""Host timestamps only, including every stall between two presented frames."""
# Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
from pathlib import Path
import runpy

report = runpy.run_path(str(Path(__file__).resolve().parents[2] / "Scripts/report-rs-gpu"))


def record(i, time):
    return (f"RS-GPU frame={i} ns={time} width=1024 height=768 bpp=32 flip={i%2} "
            f"ends={i*2} draws={i*90} refused=0 metal={i*30} direct=0 replays=0 "
            f"submit_ns={i*7000000} copy_ns={i*1000000}")


def parse(lines):
    return report["summary"](list(report["load_trace"](lines)))


events = ["ordinary log", record(1, 1), record(2, 16_666_667), record(3, 33_333_334)]
s = parse(events[:3])
assert not s["late_60"] and s["intervals"] == 1 and s["ends"] == 2
s = parse(events)
assert s["late_60"] == 1 and s["worst_at"] == 3 and s["flips"] == 1
assert s["submit_ms_per_frame"] == 7 and s["copy_ms_per_frame"] == 1
s = parse(events + [record(4, 1_033_333_334)])
assert s["worst_fps"] == 1 and s["late_60"] == 2 and s["p99_ms"] == 1000
for bad in ([], events[:2], [events[1].replace("width=1024 ", ""), events[2]],
            [events[1], events[2].replace("draws=180", "draws=90")],
            [events[1], events[2].replace("metal=60", "metal=29")],
            [events[1].replace("flip=1", "flip=2"), events[2]], events + [events[2]], events + [record(4, 3)],
            events + [record(5, 50_000_000)], events + [events[3] + " ns=4"]):
    try:
        parse(bad)
    except ValueError:
        continue
    raise AssertionError("accepted invalid trace")
print("RS-GPU timing: presentation intervals, gap and counter checks passed")
