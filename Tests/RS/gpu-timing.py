"""Host timestamps only, including every stall between two presented frames."""
# Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
import gzip
import json
from pathlib import Path
import runpy
import subprocess
import sys
from tempfile import TemporaryDirectory

script = Path(__file__).resolve().parents[2] / "Scripts/report-rs-gpu"
report = runpy.run_path(str(script))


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

# A single two-phase draw may also replace depth and sample all six
# stages. The counters overlap and cannot individually exceed draws.
shaders = [record(i, i*10) + f" pixel_shaders={i*3} two_phase={i} shader_depth={i*2} six_samplers={i}"
           for i in (1, 2)]
ps = parse(shaders)
assert ps["pixel_shaders"] == 3 and ps["shader_depth"] == 2 and ps["two_phase"] == ps["six_samplers"] == 1
assert "pixel_shaders" not in parse(events)
for wrong in ("", " six_samplers=8", " pixel_shaders=6 two_phase=2 shader_depth=4",
              " pixel_shaders=94 two_phase=2 shader_depth=4 six_samplers=2",
              " pixel_shaders=6 two_phase=5 shader_depth=4 six_samplers=2",
              " pixel_shaders=6 two_phase=2 shader_depth=6 six_samplers=2",
              " pixel_shaders=6 two_phase=2 shader_depth=4 six_samplers=0"):
    try:
        parse([shaders[0], record(2, 20) + wrong])
    except ValueError:
        pass
    else:
        raise AssertionError(wrong)

# A frozen display can have excellent timings between the first and
# last swaps that actually happened. Require the full requested period.
window = report["core_range"]
flips = list(report["load_trace"]([
    record(i, i * 2_000_000) + f" core_frames={core} outside_ns=0"
    for i, core in enumerate((100, 103, 103, 120, 122, 122, 127), 1)]))
assert window(flips, 103, 122) == flips[1:6]
assert window(flips, 104, 119) == flips[2:4]
assert window(flips, 100, 127) == flips
cadence = report["summary"](window(flips, 101, 121))
assert cadence["core_first"] == 100 and cadence["core_last"] == 122
assert cadence["max_core_gap"] == 17 and cadence["max_core_gap_at"] == 120
for sample, lo, hi in ((flips, 100, 128), (flips, 99, 122), (flips, 103, 103),
                       (flips, 117, 114), ([], 1, 2), ([{}], 1, 2)):
    try:
        window(sample, lo, hi)
    except ValueError:
        pass
    else:
        raise AssertionError("unbounded core interval accepted")
assert s["longest_late_run"] == 2 and s["worst_delta"]["draws"] == 90
assert s["worst_delta"]["copy_ns"] == 1_000_000 and s["p50_ms"] == 16.666667
assert abs(s["over_budget_ms"] - (1_016_666_667 - 2e9/60) / 1e6) < 1e-9
# A short fast interval separates two late streaks. Equal worst
# intervals must identify the first occurrence and its own counters.
times = [0, 20, 40, 41, 61, 63, 65, 67, 69]
s = parse([record(i+1, t*1_000_000) + f" runs={i*i}" for i, t in enumerate(times)])
assert s["average_fps"] > 60 and s["late_60"] == 3 and s["longest_late_run"] == 2
assert s["worst_at"] == 2 and s["worst_delta"]["runs"] == 1 and s["over_budget_ms"] == 10
assert s["p50_ms"] == 2 and s["p95_ms"] == 20
start = events[1] + " commands=2 measured=1 encoding_ns=200000 waiting_ns=2000000 gpu_ns=1400000"
stop = events[2] + " commands=4 measured=3 encoding_ns=450000 waiting_ns=6000000 gpu_ns=4400000"
s = parse([start, stop])
assert s["commands"] == s["measured"] == 2
assert s["encoding_ms_per_frame"] == .25 and s["waiting_ms_per_frame"] == 4
assert s["gpu_ms_per_frame"] == 3 and s["worst_delta"]["gpu_ns"] == 3000000
assert "gpu_ms_per_frame" not in parse([start, stop.replace("measured=3", "measured=2")])
assert "gpu_ms_per_frame" not in parse([start, start.replace("frame=1 ns=1", "frame=2 ns=2")
                                       .replace("ends=2 draws=90", "ends=3 draws=91")])
assert "flush_ms_per_frame" not in parse(events)
# Preparation is observed on the owner thread. Multiple lookups can
# fail before a single CPU draw. A span can straddle a selected range.
def mapping(i, pending, since, ready):
    return (record(i, i*1_000_000) + f" pending_maps={pending} first_pending_ns={since} first_map_ns={ready}")


cold = [mapping(1, 2, 400_000, 0), mapping(2, 6, 400_000, 1_700_000),
        mapping(3, 6, 400_000, 1_700_000)]
s = parse(cold)
assert s["pending_maps"] == 4 and s["worst_delta"]["pending_maps"] == 4
assert s["metal_startup"] == dict(first_pending_ns=400_000, first_map_ns=1_700_000, span_ms=1.3)
assert parse(cold[1:])["pending_maps"] == 0
assert parse(cold[1:])["metal_startup"] == s["metal_startup"]
for ready in (0, 700_000):
    s = parse([mapping(j, 0, 0, ready) for j in (1, 2)])
    assert s["pending_maps"] == 0 and s["metal_startup"]["span_ms"] is None
assert parse([cold[0], mapping(2, 3, 400_000, 0)])["metal_startup"]["first_map_ns"] is None
assert "metal_startup" not in parse(events)

calls = [line + f" core_frames={j} outside_ns={ns}" for line, j, ns in
         zip(events[1:], (1, 1, 3), (0, 0, 15_000_000))]
s = parse(calls)
assert s["core_frames"] == 2 and s["outside_ms_per_frame"] == 7.5
assert s["late_60"] == s["late_across_core_frames"] == 1 and s["worst_at"] == 3
assert s["worst_delta"]["outside_ns"] == 15_000_000 and s["worst_ms"] == 16.666667
s = parse([calls[1], events[3] + " core_frames=1 outside_ns=0"])
assert s["late_60"] == 1 and not s["late_across_core_frames"]
assert "thread_ms_per_frame" not in s
threaded = [line + f" thread_ns={ns}" for line, ns in zip(calls, (100, 2_000_100, 3_000_100))]
s = parse(threaded)
assert s["thread_ms_per_frame"] == 1.5 and s["worst_delta"]["thread_ns"] == 1_000_000
assert s["late_60"] == 1 and s["worst_ms"] == 16.666667
# Same-call flips and consecutive calls have no full period between them.
# A synchronous trace write is charged to the next presentation.
assert "trace_ms_per_frame" not in s and "read_ms_per_frame" not in s
file_times = [line + f" seek_ns={i*1000} read_ns={i*2000} write_ns={i*4000} trace_ns={i*8000}"
              for i, line in enumerate(threaded)]
io = parse(file_times)
assert io["seek_ms_per_frame"] == .001 and io["read_ms_per_frame"] == .002
assert io["write_ms_per_frame"] == .004 and io["trace_ms_per_frame"] == .008
assert io["worst_delta"]["trace_ns"] == 8000 and io["worst_delta"]["read_ns"] == 2000
assert io["worst_ms"] == s["worst_ms"] and io["elapsed_s"] == s["elapsed_s"]
for bad in (file_times[2].replace("read_ns=4000", "read_ns=3"),
            file_times[2].replace("seek_ns=2000", "seek_ns=16666660"),
            file_times[2].replace(" trace_ns=16000", ""), threaded[2]):
    try:
        parse([*file_times[:2], bad])
    except ValueError:
        pass
    else:
        raise AssertionError("accepted broken file/trace counters")


# Give the pacer every possible adjustment. A synthetic guest-clock gap
# never changes any host measurement or the reported number of late frames.
def timed(i, core, elapsed, empty):
    return (record(i, i * 8_000_000) + f" core_frames={core} outside_ns=0"
            f" guest_ns={elapsed} between_guest_ns={empty}")


paced = [timed(1, 5, 60_000_000, 30_000_000), timed(2, 5, 60_000_000, 30_000_000),
         timed(3, 6, 84_000_000, 30_000_000), timed(4, 16, 244_000_000, 174_000_000)]
s = parse(paced)
assert s["worst_ms"] == 8 and s["average_fps"] == 125 and not s["late_60"]
assert abs(s["guest_ms_per_frame"] - 184/3) < 1e-9
assert s["normal_pacing_floor_ms"] == 36.799991 and s["normal_pacing_floor_at"] == 4
assert s["normal_pacing_floor_late_60"] == 1
assert s["worst_delta"]["between_guest_ns"] == 0
assert "normal_pacing_floor_ms" not in parse(calls)


# All four combinations of CPU time and pacing floor. A fifth interval
# is on time on the host despite the synthetic guest clock jump.
def clocks(i, ns, thread, guest):
    return (record(i, ns) + f" core_frames={i*2} outside_ns=0 thread_ns={thread}"
            f" guest_ns={guest} between_guest_ns={guest}")


split = [clocks(21, 0, 0, 0), clocks(22, 16_666_667, 16_666_666, 0),
         clocks(23, 36_666_667, 33_333_333, 0), clocks(24, 76_666_667, 33_333_333, 144_000_000),
         clocks(25, 126_666_667, 53_333_333, 288_000_000),
         clocks(26, 143_333_333, 53_333_333, 432_000_000)]
split_data = list(report["load_trace"](split))
diagnose = report["add_late_breakdown"]
sample = report["summary"](split_data)
assert "late_breakdown" not in sample and sample["normal_pacing_floor_late_60"] == 3
diagnose(sample, split_data)
bands = sample["late_breakdown"]
assert sum(v["intervals"] for v in bands.values()) == sample["late_60"] == 4
assert abs(sum(v["over_budget_ms"] for v in bands.values()) - sample["over_budget_ms"]) < 1e-9
for key, duration in [("neither", 16_666_667), ("thread_only", 20_000_000),
                      ("pacing_only", 40_000_000), ("both", 50_000_000)]:
    assert bands[key]["intervals"] == 1
    assert abs(bands[key]["over_budget_ms"] - (duration - 1e9/60) / 1e6) < 1e-9
assert not report["meets_deadline"](sample)

# Crossing the pacing threshold by one ns moves the same host delay to
# another group. It does not change the duration, count or deadline test.
for dt, key in [(122_807_018, "neither"), (122_807_019, "pacing_only")]:
    rows = list(report["load_trace"]([clocks(1, 0, 0, 0), clocks(2, 20_000_000, 0, dt)]))
    sample = report["summary"](rows)
    diagnose(sample, rows)
    assert sample["late_breakdown"][key] == {"intervals": 1, "over_budget_ms": 10/3}
    assert not report["meets_deadline"](sample)

xfer = [events[1] + " flush_ns=100000", events[2] + " flush_ns=850000"]
s = parse(xfer)
assert s["copy_ms_per_frame"] == 1 and s["flush_ms_per_frame"] == .75
assert s["transfer_ms_per_frame"] == .25 and s["worst_delta"]["flush_ns"] == 750000
for bad in ([paced[0], calls[1]], [calls[0], paced[1]],
            [paced[0], timed(2, 5, 61_000_000, 30_000_000)],
            [paced[0], timed(2, 6, 61_000_000, 31_000_000)],
            [paced[0], timed(2, 8, 61_000_000, 32_000_000)],
            [paced[0], timed(2, 8, 61_000_000, 29_000_000)],
            [paced[0], timed(2, 8, 59_000_000, 31_000_000)],
            [events[1] + " thread_ns=0", events[2] + " thread_ns=1"],
            [threaded[0], calls[1]], [calls[0], threaded[1]],
            [threaded[0], calls[1] + " thread_ns=99"],
            [calls[0], events[2]], [events[1], calls[1]], [calls[0], events[2] + " outside_ns=2"],
            [calls[0], calls[1].replace("core_frames=1", "core_frames=0")],
            [calls[0], calls[1].replace("outside_ns=0", "outside_ns=16666667")],
            [calls[0].replace("outside_ns=0", "outside_ns=1"), calls[1]],
            [xfer[0], events[2]], [events[1], xfer[1]],
            [xfer[0], events[2] + " flush_ns=0"],
            [xfer[0], events[2] + " flush_ns=1100001"],
            [events[1] + " flush_ns=1000001", xfer[1]],
            [cold[0], events[2]], [events[1], cold[1]],
            [cold[0], cold[1].replace(" first_map_ns=1700000", "")],
            [cold[0], mapping(2, 1, 400_000, 0)], [cold[0], mapping(2, 2, 420_000, 0)],
            [cold[0], mapping(2, 2, 400_000, 2_000_001)], [cold[1], mapping(3, 6, 400_000, 0)],
            [mapping(1, 0, 0, 0), mapping(2, 0, 500_000, 0)], [mapping(1, 1, 0, 0), cold[1]],
            [cold[1], mapping(3, 6, 400_000, 2_300_000)], [cold[0], mapping(2, 3, 400_000, 90_000)],
            [start, stop.replace("measured=3", "measured=4")],
            [start, stop.replace("measured=3", "measured=1")],
            [start, events[2]], [events[1], events[2] + " commands=2"],
            [start, stop.replace("waiting_ns=6000000", "waiting_ns=1000000")],
            [events[1] + " scalar=2", events[2] + " scalar=1"],
            [events[1] + " decoded=5", events[2]], [], events[:2], [events[1].replace("width=1024 ", ""), events[2]],
            [events[1], events[2].replace("draws=180", "draws=90")],
            [events[1], events[2].replace("metal=60", "metal=29")],
            [events[1].replace("flip=1", "flip=2"), events[2]], events + [events[2]], events + [record(4, 3)],
            events + [record(5, 50_000_000)], events + [events[3] + " ns=4"]):
    try:
        parse(bad)
    except ValueError:
        continue
    raise AssertionError("accepted invalid trace")


def run_2001():
    rows = []
    ends = stamp = 0
    for i in range(17):
        for step, delta in enumerate([2 if i in (0, 16) else 5 if i == 15 else 6, 1, 2, 1, 1]):
            ends += delta
            # Include a slow frame in the middle and long stage loads.
            stamp += 10**9 if step == 1 else 40_000_000 if (i, step) == (9, 3) else 10_000_000
            n = len(rows) + 1
            line = record(n, stamp).replace(f"ends={2*n} ", f"ends={ends} ")
            rows.append(line + f" indexed={n*8} object_draws={n} points={n*4} batches={n}")
    return rows


fixture = run_2001()
modes = {}
data = list(report["load_trace"](report["observe_modes"](
    fixture + ["RS-GPU mode_after=85 refused=0"], modes)))
for tail in ("mode_after=86 refused=0", "mode_after=85 refused=-1", "mode_after=84 refused=0"):
    try:
        list(report["observe_modes"](fixture + ["RS-GPU " + tail], {}))
    except ValueError:
        continue
    raise AssertionError("invalid display boundary")
suite = report["suite_2001"]
result = suite(data, modes)
assert result["mode_change_after_last"] and result["intervals"] == 34
assert result["full_suite"] and result["selected_2001"] == list(range(1, 18))
# The long loading screens must be absent from the per-test and combined counts.
tracked = [dict(row, thread_ns=0, core_frames=i, guest_ns=0, between_guest_ns=0, outside_ns=0)
           for i, row in enumerate(data)]
diagnostic = suite(tracked, modes)
diagnose(diagnostic, tracked)
assert sum(t["late_breakdown"]["neither"]["intervals"] for t in diagnostic["tests"]) == 1
assert diagnostic["late_breakdown"]["neither"]["intervals"] == diagnostic["late_60"] == 1
assert diagnostic["late_breakdown"]["neither"]["over_budget_ms"] == diagnostic["over_budget_ms"]
assert diagnostic["late_breakdown"] == diagnostic["tests"][9]["late_breakdown"]
select = report["selected_2001"]
piece = suite(data[:15], {15: 0}, select("12,14,15"))
assert not piece["full_suite"] and piece["selected_2001"] == [12, 14, 15]
assert [s["name"] for s in piece["tests"]] == ["Environment Bump Mapping", "Vertex Shader", "Pixel Shader"]
assert piece["mode_change_after_last"] and piece["intervals"] == 6
assert suite(data[:5], {5: 0}, select("2"))["tests"][0]["name"] == "Car Chase High"
points = data[:5] + [dict(r, ends=r["ends"] - 4) for r in data[5:10]]
assert suite(points, {10: 0}, select("2,17"))["tests"][-1]["name"] == "Point Sprites"
# Build 330 can also enter Point Sprites directly from High Polygon.
subset = [dict(r, draws=8*r["frame"]) for r in data[:15]]
piece = suite(subset, {}, select("10,11,17"))
assert piece["tests"][-1]["name"] == "Point Sprites" and piece["intervals"] == 6
wrong = [dict(r) for r in subset]
wrong[-2]["draws"] += 1  # Same total, two invalid intervals.
for bad, chosen in ((wrong, select("10,11,17")), (subset, select("10,16,17")),
                    ([dict(r, draws=8*r["frame"], ends=r["ends"] + 4*(i >= 80))
                      for i, r in enumerate(data)], None)):
    try:
        suite(bad, {}, chosen)
    except ValueError:
        continue
    raise AssertionError("accepted ambiguous Point Sprites transition")
for bad in ("", "1,", "02", "a", "0", "18", "2,1", "1,1", ",".join(map(str, range(1, 18)))):
    try:
        select(bad)
    except report["argparse"].ArgumentTypeError:
        continue
    raise AssertionError("accepted ambiguous selection")
for bad, chosen in ((data[:15], None), (data, select("2")), (data[:15], select("12,14,17"))):
    try:
        suite(bad, {len(bad): 0}, chosen)
    except ValueError:
        continue
    raise AssertionError("accepted unverified suite boundaries")
assert result["late_60"] == 1 and result["worst_at"] == 49 and result["worst_ms"] == 40
assert result["longest_late_run"] == 1 and result["replays"] == 0
assert abs(result["over_budget_ms"] - 70/3) < 1e-9
assert result["tests"][9]["worst_delta"]["indexed"] == 8
assert result["tests"][0]["switch_ms"] is None
for i, scene in enumerate(result["tests"]):
    assert scene["loading_ms"] == 1010 and scene["opening_ms"] == 10
    assert scene["loading_worst_ms"] == 1000 and scene["loading_worst_at"] == 5*i+2
    if i:
        assert scene["switch_ms"] == 10
capture = sum((scene["switch_ms"] or 0) + scene["loading_ms"] + 1000*scene["elapsed_s"]
              for scene in result["tests"])
assert abs(result["capture_s"] * 1000 - capture) < 1e-8
# The first animation frame can itself take the longest time to load.
slow = [dict(row) for row in data]
slow[1]["ns"] = slow[0]["ns"] + 1
opening = suite(slow, modes)["tests"][0]
assert opening["loading_worst_at"] == 3 and opening["loading_worst_ms"] == opening["opening_ms"]
assert opening["late_60"] == 0 and opening["intervals"] == 2
assert result["tests"][0]["first"] == 3 and result["tests"][-1]["last"] == 85
assert result["tests"][0]["metal_triangles"] == 52 and result["tests"][0]["points"] == 8
assert not suite(data, {})["mode_change_after_last"] and suite(data, {85: 1})["refused"]
meets = report["meets_deadline"]
assert not meets(result) and meets(parse(events[:3]))
fast = [dict(row, ns=10_000_000 * row["frame"]) for row in data]
assert meets(suite(fast, modes)) and not meets(suite(fast, {}))
assert not meets(suite(fast, {85: 1}))
# Even a recovered Metal failure in the loading screen must be reported.
assert not meets(suite([dict(row, replays=1) for row in fast], modes))
assert not meets(parse(events[:2] + [events[2].replace("replays=0", "replays=1")]))
for bad, boundaries in ((data[:-5], {}), (data[:-2], {}), (data, {8: 0}),
                        ([dict(d, ends=d["ends"] + (d["frame"] >= 25)) for d in data], {}),
                        ([dict(d, bpp=16) for d in data], {})):
    try:
        suite(bad, boundaries)
    except ValueError:
        continue
    raise AssertionError("ambiguous or partial 2001 run")
for change in ("points=3", "points=59", "points=0", ""):
    try:
        parse([fixture[0], fixture[1].replace("points=8", change)])
    except ValueError:
        continue
    raise AssertionError("invalid point counters")
# These are stills. The many loading frames cannot count towards frame rate.
quality = report["quality_2001"]
stills = []
ends = 0
for i in range(16):
    ends += 2 if i % 4 in (0, 3) else 1
    stills.append(dict(data[i], ends=ends, flip=1))
changes = {4: 0, 8: 0, 12: 0, 16: 0}
images = quality(stills, changes)
assert [x["frame"] for x in images["images"]] == list(changes)
assert [x["draws"] for x in images["images"]] == [90] * 4
assert images["check_pixels"] and "late_60" not in images and "average_fps" not in images
assert images["boundaries"] == "display_modes"
assert quality(stills, {}) == dict(images, boundaries="scene_ends")
plain = [{key: val for key, val in row.items() if key not in ("core_frames", "outside_ns")} for row in stills]
assert all("core_frame" not in image and "next_flip_core_frame" not in image
           for image in quality(plain, {})["images"])
clocked = [dict(row, core_frames=100 + i // 3, outside_ns=0) for i, row in enumerate(stills)]
for history in (changes, {}):
    slots = quality(clocked, history)["images"]
    assert [image["core_frame"] for image in slots] == [101, 102, 103, 105]
    assert [image.get("next_flip_core_frame") for image in slots] == [101, 102, 104, None]
assert quality(stills, {**changes, 12: 2})["refused"] == 2
assert quality(stills[:-1] + [dict(stills[-1], replays=1)], changes)["replays"] == 1
for rows, boundaries in [(stills[:-1], changes), (stills[1:], changes),
                         (stills[:-1], {}), (stills[1:], {}), (stills[1:]+stills[:1], {}),
                         (stills[:8], {}), (stills + [dict(stills[-1], frame=17, ends=25)], {}),
                         (stills[:7] + [dict(stills[7], frame=9)] + stills[8:], {}),
                         (stills[:5] + [dict(stills[5], ends=10)] + stills[6:], {}),
                         (stills[:3] + [dict(stills[3], width=800)] + stills[4:], {}),
                         (stills, {**changes, 13: 0}), (stills, {4: 0, 8: 0, 12: 0}),
                         (stills, {4: 0, 9: 0, 12: 0, 16: 0}), (data, modes),
                         ([dict(row, bpp=16) for row in stills], changes),
                         (stills[:-1] + [dict(stills[-1], flip=0)], changes)]:
    try:
        quality(rows, boundaries)
    except ValueError:
        continue
    raise AssertionError("ambiguous or incomplete image tests")


def deliveries(lines):
    journal = {}
    frames = list(report["load_trace"](report["observe_delivery"](lines, journal)))
    return report["delivery"](1, len(frames), journal)


a, b, c = [record(i, i * 10_000_000).replace("flip=0", "flip=1") for i in range(1, 4)]
q1, q2, q3 = [f"RS-Metal queue={i} ns={i*10_000_000+1} window=1" for i in range(1, 4)]
d1, d2, d3 = [f"RS-Metal complete={i} ns={i*10_000_000+2}" for i in range(1, 4)]
s1, s2, s3 = [f"RS-Metal presented={i} ns={i*10_000_000+3}" for i in range(1, 4)]
# The callbacks may arrive on different threads, so match by source, not log order.
panel = [a, q1, b, q2, d1, d2, s2, c, q3, d3, s1, s3]
assert deliveries(panel)["all_shown_at_60"]
assert deliveries(panel)["display_average_fps"] == 100
assert deliveries(panel)["display_p95_ms"] == 10
assert deliveries(panel)["queue_to_complete_p95_ms"] == 0.000001
assert deliveries(panel)["display_pending"] == 0
assert deliveries(panel[:-1])["display_pending"] == 1
assert not deliveries(panel[:-1])["all_shown_at_60"]
late = deliveries(panel[:-1] + ["RS-Metal presented=3 ns=36666670"])
assert not late["all_shown_at_60"] and late["display_late_60"] == 1
assert deliveries([a, b, c])["surface"] == "none"
headless = deliveries([a, q1[:-1]+"0", b, d1, c, q3[:-1]+"0", d3])
assert headless["surface"] == "detached" and headless["completed"] == 2
assert headless["not_submitted"] == 1 and not headless["all_shown_at_60"]
assert headless["display_intervals"] == 0 and headless["display_late_60"] is None
assert headless["display_pending"] is None and headless["display_worst_at"] is None
skipped = deliveries([a, q1, s1, b, q2, "RS-Metal complete=2 ns=0",
                      "RS-Metal presented=2 ns=0", c, q3, d3, s3])
assert skipped["shown"] == 2 and skipped["skipped"] == skipped["failed"] == skipped["pending"] == 1
assert skipped["display_late_60"] == 1 and not skipped["all_shown_at_60"]
assert (skipped["display_worst_from"], skipped["display_worst_at"]) == (1, 3)
assert skipped["display_pending"] == 0 and skipped["display_worst_ms"] == 20
# AppKit's bounding-box visibility is only a sample at submission.
# A covered window may emerge before display, and zero is still a
# skipped draw on a visible one. No state means an older trace.
assert "queue_visibility" not in skipped and "queue_visibility" not in headless
seen = q1 + " visible=1"
covered = q2 + " visible=0"
traced = deliveries([a, seen, b, covered, c, q3 + " visible=1", d2, s2, d1, d3, "RS-Metal presented=1 ns=0"])
assert traced["queue_visibility"] == dict(
    visible=dict(submitted=2, skipped=1, pending=1),
    occluded=dict(submitted=1, skipped=0, pending=0))
assert traced["skipped"] == traced["display_pending"] == traced["shown"] == 1
assert not traced["all_shown_at_60"]
# A delayed panel must start before the first measured flip. A mixed
# trace cannot report one display rate, even with a later --core-range.
for lines, reason in (
        ([a, q1[:-1]+"0", b, q2], "--presentation-start before the first RS-GPU flip"),
        ([a, q1, b, q2, s2, "RS-Metal presented=1 ns=20000003"],
         "count=1, first at frames 1 to 2 (delta=0 ns)"),
        ([a, q1, b, q2, "RS-Metal presented=2 ns=0", c, q3,
          "RS-Metal presented=3 ns=2", "RS-Metal presented=1 ns=11"],
         "count=1, first at frames 1 to 3 (delta=-9 ns)"),
        ([a, q1, b, q2, c, q3, "RS-Metal presented=3 ns=4",
          "RS-Metal presented=1 ns=9", "RS-Metal presented=2 ns=7"],
         "count=2, first at frames 1 to 2 (delta=-2 ns)"),
        ([a, q1, b, q2[:-1]+"0"], "surface changed at submission 2"),
        ([a, seen, b, q2], "partial window visibility"),
        ([a, q1, b, covered], "partial window visibility"),
        ([a, q1[:-1]+"0 visible=0"], "visibility requires a window"),
        ([a, q2], "submission 2 has no earlier flip"),
        ([a, q1, q1], "duplicate or unordered Metal submission 1"),
        ([a, q1.split(" window=")[0]], "missing Metal surface at submission 1")):
    try:
        deliveries(lines)
    except ValueError as error:
        assert reason in str(error)
    else:
        raise AssertionError(reason)
for bad in ([a, q1 + " visible=2"], [a, seen + " visible=0"], [a, seen + " path=private"],
            [a, seen, s1 + " visible=1"], [a, seen, d1 + " window=1 visible=0"],
            [a, s1], [a, q1, d1, d1], [a, q1[:-1]+"0", s1],
            [a, q1, "RS-Metal complete=1 ns=1"], [a, q1+" path=private"], [record(2, 1), q2]):
    try:
        deliveries(bad)
    except ValueError:
        pass
    else:
        raise AssertionError(bad)


# A whole dark scene flows through a switch and the next loading screen.
# A first black flip can also arrive just after the scene starts.
spans = {"first_ns": 1, "intervals": [
    dict(start_ns=15_000_000, end_ns=65_000_000, first_render=0),
    dict(start_ns=90_500_000, end_ns=92_000_000, first_render=8),
    dict(start_ns=93_000_000, end_ns=94_000_000, first_render=0),
    dict(start_ns=97_000_000, end_ns=None, first_render=0)]}
test_ranges = [dict(loading_first=i, first=i+1, last=i+2) for i in (1, 4, 7)]
stamps = dict(enumerate((10_000_000 * i for i in (1, 2, 3, 4, 6, 7, 8, 9, 10)), 1))
phases = report["black_phases"](spans, stamps, test_ranges, "intervals")
assert phases == dict(switch=10, loading=25, opening=6.5, middle=1, closing=3, entire=10)
assert sum(phases.values()) == report["black_pages"](spans, stamps[1], stamps[9])["total_ms"]

# Even a complete sequence of events needs a valid archive trailer.
with TemporaryDirectory() as tmp:
    plain = Path(tmp) / "events.log"
    packed = Path(tmp) / "events.log.gz"
    def page(i, ns, black):
        return f"RS-Frame seq={i} ns={ns} width=640 height=400 flip=0 render=0 black={black}"

    # A desktop redraw and a later draw of flip 2 both recover. Match
    # by publication ID, even with a filtered report or reordered callbacks.
    def live(i):
        return (f"RS-Frame seq={i+1} ns={i*10_000_000+1} width=1024 height=768 "
                f"flip=1 render={i} black=0")
    trace = [page(1, 200, 0), a, live(1), q1, d1, b, live(2), q2, d2, "RS-Metal presented=2 ns=0",
             c, live(3), q3, s1, s3, d3]
    plain.write_text("\n".join(trace)+"\n", encoding="ascii")
    history = {}
    assert list(report["observe_pages"](plain.read_text().splitlines(True), history))
    desktop = dict(source=1, render=0, first=1, shown=2, ns=100)
    after = dict(source=3, render=2, first=4, shown=5, ns=20_000_333)
    window = dict(draws=6, recovered_sources=[desktop, after])
    companion = Path(tmp) / "window.json"
    companion.write_text(json.dumps(dict(history, window=window)))
    view = [sys.executable, str(script), "--window-log", str(companion), str(plain)]
    joined = json.loads(subprocess.check_output(view))
    assert joined["delivery"]["shown"] == 2 and not joined["delivery"]["all_shown_at_60"]
    assert joined["window_coverage"] == dict(first_shown=2, recovered=1, skipped=0, pending=0,
                                             not_submitted=0, shown=3, unconfirmed=0)
    assert subprocess.run([*view, "--require-display-60"], stdout=subprocess.DEVNULL).returncode == 1
    subset = json.loads(subprocess.check_output([*view, "--first", "2", "--black-pages"]))
    assert subset["window_coverage"]["shown"] == 2 and subset["black_pages"]["intervals"] == 0
    # The first draw spans 20 ms, but the retry delivers one more distinct
    # source in that interval. Desktop retries have no GPU frame number.
    assert joined["delivery"]["display_average_fps"] == 50
    assert joined["window_timing"] == dict(
        shown=3, display_intervals=2, display_late_60=0, display_average_fps=100,
        display_p95_ms=10.00033, display_worst_ms=10.00033, display_worst_from=1, display_worst_at=2)
    part = subset["window_timing"]
    assert part["shown"] == 2 and part["display_intervals"] == 1
    assert part["display_worst_from"] == 2 and part["display_worst_at"] == 3
    assert part["display_worst_ms"] == 9.99967
    # Use the same endpoints for the first submissions and the retried display.
    longest = joined["window_longest_interval"]
    assert longest == dict(
        first=1, last=2, unconfirmed=0, first_recovered=False, last_recovered=True,
        display_ms=10.00033, core_frames=None, render_span_ms=10, render_max_ms=10,
        published=2, publication_max_ms=10, submitted=2, completed=2,
        queue_span_ms=10, completion_max_ms=0.000001)
    assert subset["window_longest_interval"] == dict(
        longest, first=2, last=3, first_recovered=True, last_recovered=False, display_ms=9.99967)
    # A recovered image retains the occlusion sample from its first
    # submission. Only the submissions inside the interval count.
    sampled = Path(tmp) / "sampled.log"
    states = {q1: seen, q2: covered, q3: q3 + " visible=1"}
    sampled.write_text("\n".join(states.get(row, row) for row in trace) + "\n", encoding="ascii")
    observed = json.loads(subprocess.check_output([*view[:-1], str(sampled)]))
    assert observed["window_longest_interval"] == dict(longest, queue_visibility=dict(
        visible=dict(submitted=1, skipped=0, pending=0),
        occluded=dict(submitted=1, skipped=1, pending=0)))
    assert observed["delivery"]["queue_visibility"]["visible"]["submitted"] == 2
    assert observed["window_coverage"] == joined["window_coverage"]
    assert observed["window_timing"] == joined["window_timing"]
    for journal, recoveries, n in [({}, {}, 0), ({2: {"presented": 0}}, {2: 4}, 1)]:
        t = report["display_timing"](range(1, 4), journal, recoveries)
        assert t["shown"] == n and t["display_intervals"] == 0
        assert report["longest_window_interval"](t, [], journal, {}, recoveries) is None
        assert all(v is None for k, v in t.items() if k not in ("shown", "display_intervals"))
    assert report["window_coverage"](1, 4, {1: {"presented": 99}, 2: {"presented": 0}, 3: {}}, {}) == dict(
        first_shown=1, shown=1, recovered=0, skipped=1, pending=1, not_submitted=1, unconfirmed=3)
    # Recovery closes the gap. Without it a skipped source lasts only
    # until the very next publication, even when that is a desktop page.
    assert joined["window_gaps"] == dict(runs=0, longest_run=None, black=0, nonblack=0, no_source=0,
                                          no_successor=0, next_before_queue=0, longest_source=None)
    companion.write_text(json.dumps(dict(history, window=dict(draws=6, recovered_sources=[desktop]))))
    first_only = json.loads(subprocess.check_output(view))
    missed = first_only["window_gaps"]
    assert first_only["window_longest_interval"] == dict(
        longest, last=3, unconfirmed=1, last_recovered=False, display_ms=20,
        render_span_ms=20, published=3, submitted=3, completed=3, queue_span_ms=20)
    # Two visible endpoints, one incomplete callback, one failed completion,
    # and a render without a publication or first submission in between.
    sparse = report["longest_window_interval"](
        first_only["window_timing"],
        [dict(frame=i, ns=i*i, core_frames=10*i) for i in range(1, 4)],
        {1: dict(queue=3, complete=0), 3: dict(queue=20)},
        {1: dict(start=2), 3: dict(start=18)}, {})
    assert sparse == dict(
        longest, last=3, unconfirmed=1, last_recovered=False, display_ms=20, core_frames=20,
        render_span_ms=0.000008, render_max_ms=0.000005, publication_max_ms=None,
        completed=0, queue_span_ms=0.000017, completion_max_ms=None)
    assert first_only["window_timing"] == {k: first_only["delivery"][k] for k in joined["window_timing"]}
    assert missed == dict(runs=1, longest_run=dict(first=2, last=2, frames=1), black=0, nonblack=1,
                          no_source=0, no_successor=0, next_before_queue=0,
                          longest_source=dict(frame=2, ns=10_000_000))
    pages = {}
    records = [a, live(1).replace("seq=2", "seq=1"), page(2, 10_000_040, 1),
               page(3, 10_000_050, 1), b, live(2).replace("seq=3", "seq=4").replace("black=0", "black=1"),
               c, live(3).replace("seq=4", "seq=5")]
    timing = report["observe_pages"]((line+"\n" for line in records), {}, publications=pages)
    assert list(timing) == [a+"\n", b+"\n", c+"\n"]
    missing = []
    journal = {1: dict(queue=10_000_041, presented=0), 2: dict(queue=20_000_001),
               4: dict(queue=34_000_000, presented=100)}
    counts = report["window_coverage"](1, 5, journal, {}, missing=missing)
    assert missing == [1, 2, 3, 5] and counts["unconfirmed"] == 4
    assert pages[1]["end"] == 10_000_040
    assert report["window_gaps"](missing, pages, journal) == dict(
        runs=2, longest_run=dict(first=1, last=3, frames=3), black=1, nonblack=2, no_source=1,
        no_successor=1, next_before_queue=1, longest_source=dict(frame=2, ns=10_000_000))
    invalid = [None, history, dict(history, pages=3, window=window), dict(history, window=dict(draws=6))]
    for bad in (None, dict(after, shown=7), dict(after, ns=30_000_003), dict(after, source=2),
                dict(after, render=True), dict(after, first=2), dict(after, source=2, render=1)):
        invalid.append(dict(history, window=dict(draws=6, recovered_sources=[desktop, bad])))
    for value in invalid:
        companion.write_text(json.dumps(value))
        err = subprocess.run(view, capture_output=True)
        assert err.returncode == 2 and b"Traceback" not in err.stderr and not err.stdout

    # Black starts before the first flip, spans part of the first test,
    # recurs between two flips and returns just before recording stops.
    lines = [page(1, 1000, 1), *fixture[:3], page(2, 1_022_000_000, 0),
             page(3, 1_023_000_000, 1), page(4, 1_026_000_000, 0), *fixture[3:-1],
             page(5, data[-1]["ns"]-500, 1), fixture[-1], "RS-GPU mode_after=85 refused=0"]
    plain.write_text("\n".join(lines)+"\n", encoding="utf-8")
    cmd = [sys.executable, str(script), "--black-pages", str(plain)]
    combined = json.loads(subprocess.check_output([*cmd, "--suite-2001"]))
    assert combined["black_pages"] == dict(intervals=3, total_ms=1015.0005, longest_ms=1012,
                                           longest_start_ns=10_000_000, longest_end_ns=1_022_000_000)
    dark = [test["black_pages"] for test in combined["tests"]]
    assert combined["black_pages_by_phase_ms"] == dict(switch=0, loading=1010, opening=2,
                                                        middle=3, closing=0.0005, entire=0)
    assert dark[0] == dict(intervals=2, total_ms=5, longest_ms=3,
                           longest_start_ns=1_023_000_000, longest_end_ns=1_026_000_000)
    assert dark[1] == dict(intervals=0, total_ms=0, longest_ms=0, longest_start_ns=None, longest_end_ns=None)
    assert dark[-1]["longest_ms"] == 0.0005
    part = json.loads(subprocess.check_output([*cmd, "--first", "3", "--last", "4"]))
    assert part["black_pages"] == dark[0]
    assert "black_pages_by_phase_ms" not in part
    assert "interior_black_pages" not in part and "interior_black_pages" not in combined
    # The second page changes only the outer row. The whole-frame
    # history must remain identical while the interior run continues.
    extra = [line + (" interior=0" if "seq=4 " in line else " interior=1")
             if line.startswith("RS-Frame ") else line for line in lines]
    plain.write_text("\n".join(extra)+"\n", encoding="utf-8")
    both = json.loads(subprocess.check_output([*cmd, "--suite-2001"]))
    assert both["black_pages"] == combined["black_pages"]
    assert both["black_pages_by_phase_ms"] == combined["black_pages_by_phase_ms"]
    assert both["interior_black_pages_by_phase_ms"] == dict(switch=0, loading=1010, opening=6,
                                                              middle=0, closing=0.0005, entire=0)
    assert [test["black_pages"] for test in both["tests"]] == dark
    assert both["interior_black_pages"] == dict(intervals=2, total_ms=1016.0005, longest_ms=1016,
                                                 longest_start_ns=10_000_000, longest_end_ns=1_026_000_000)
    inset = json.loads(subprocess.check_output([*cmd, "--first", "3", "--last", "4"]))
    assert inset["interior_black_pages"] == both["tests"][0]["interior_black_pages"]
    assert inset["interior_black_pages"]["longest_ms"] == 6
    invalid_flags = [extra[0].replace("interior=1", bad) for bad in
                     ("interior=0", "interior=2", "interior=11", "interior=1 value")]
    for invalid in (fixture, lines[1:], [page(1, 10_000_001, 1), *fixture],
                    [*lines, page(7, data[-1]["ns"], 0)], [*lines, "RS-Frame invalid"],
                    [extra[0], *lines[1:]], [lines[0], *extra[1:]],
                    [extra[0].replace("width=640", "width=2").replace("black=1", "black=0"), *extra[1:]],
                    *([bad, *extra[1:]] for bad in invalid_flags)):
        plain.write_text("\n".join(invalid)+"\n", encoding="utf-8")
        problem = subprocess.run(cmd, capture_output=True)
        assert problem.returncode == 2 and not problem.stdout

    cli = [sys.executable, str(script), "--require-display-60"]
    timing = [sys.executable, str(script), "--late-breakdown", "--require-60"]
    plain.write_text("\n".join(record(i, i*1_000_000) + f" core_frames={core} outside_ns=0"
                               for i, core in enumerate((100, 103, 120, 122), 1)), encoding="utf-8")
    measure = [sys.executable, str(script), str(plain), "--core-range", "101"]
    interval = json.loads(subprocess.check_output([*measure, "119"]))
    assert interval["max_core_gap"] == 17 and (interval["first"], interval["last"]) == (1, 3)
    assert interval.pop("requested_core_range") == [101, 119]
    assert (interval["core_first"], interval["core_last"]) == (100, 120)
    exact = json.loads(subprocess.check_output([*measure[:-1], "100", "120"]))
    assert exact.pop("requested_core_range") == [100, 120] and exact == interval
    frames = json.loads(subprocess.check_output([*measure[:-2], "--first", "1", "--last", "3"]))
    assert frames == interval
    for extra in (["130"], ["119", "--first", "1"], ["119", "--suite-2001"]):
        rejected = subprocess.run([*measure, *extra], capture_output=True)
        assert rejected.returncode == 2 and not rejected.stdout
    plain.write_text("\n".join(split) + "\n", encoding="utf-8")
    part = subprocess.run([*timing, "--first", "23", "--last", "25", plain], capture_output=True)
    assert part.returncode == 1
    group = json.loads(part.stdout)["late_breakdown"]
    assert group["pacing_only"] == bands["pacing_only"] and group["both"] == bands["both"]
    assert group["thread_only"]["intervals"] == group["neither"]["intervals"] == 0
    packed.write_bytes(gzip.compress(plain.read_bytes(), mtime=0))
    early = subprocess.run([*timing, "--first", "25", packed], capture_output=True)
    assert early.returncode == 0
    assert all(v == {"intervals": 0, "over_budget_ms": 0}
               for v in json.loads(early.stdout)["late_breakdown"].values())
    bad = subprocess.run([*timing[:-1], "--quality-2001", packed], capture_output=True)
    assert bad.returncode == 2 and not bad.stdout and b"still images" in bad.stderr
    for old in (threaded, paced):
        plain.write_text("\n".join(old) + "\n", encoding="utf-8")
        bad = subprocess.run([*timing, plain], capture_output=True)
        assert bad.returncode == 2 and not bad.stdout and b"thread and guest clocks" in bad.stderr
    for lines, expected in ((panel, 0), (panel[:-1], 1)):
        plain.write_text("\n".join(lines) + "\n", encoding="utf-8")
        packed.write_bytes(gzip.compress(plain.read_bytes(), mtime=0))
        a = subprocess.run([*cli, plain], capture_output=True)
        b = subprocess.run([*cli, packed], capture_output=True)
        assert a.returncode == b.returncode == expected and a.stdout == b.stdout and a.stdout
    packed.write_bytes(packed.read_bytes()[:-4])
    bad = subprocess.run([*cli, packed], capture_output=True)
    assert bad.returncode == 2 and not bad.stdout and b"Traceback" not in bad.stderr

print("RS-GPU timing: presentation intervals, Metal delivery, 17 tests, 4 stills, archives and counter checks passed")
