"""Align the checksums from Scripts/test-rs-display. This only reads CSV files.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import csv
from pathlib import Path
import re


def address(s):
    if not re.fullmatch(r"[0-9a-fA-F]{1,4}:[0-9a-fA-F]{1,8}", s):
        raise argparse.ArgumentTypeError("expected hexadecimal CS:IP")
    return tuple(int(x, 16) for x in s.split(":"))


def rows(base, name):
    with (base.parent / (base.name + "-" + name + ".csv")).open() as stream:
        yield from csv.DictReader(stream, strict=True)


def planes(row, page=""):
    if page not in ("", "0", "1"):
        raise ValueError("unexpected display page")
    data = "".join(row[p + page] for p in "brge")
    if not re.fullmatch("[0-9a-f]{32}", data):
        raise ValueError("malformed plane CRCs")
    return bytes.fromhex(data)


def samples(base):
    screens, final, render = [], [], {}
    for i, row in enumerate(rows(base, "frames")):
        if i != int(row["frame"]) or not re.fullmatch("[0-9a-f]{8}", row["screen"]):
            raise ValueError(f"bad frame at {i}")
        screens.append(row["screen"])
        final.append(planes(row, row["display"]))
    for row in rows(base, "render"):
        i = int(row["frame"])
        if not 0 <= i < len(final) or i in render:
            raise ValueError(f"unexpected render at {i}")
        render[i] = planes(row)
    return screens, final, render


def matches(ref, candidate, start, stop):
    # A fixed delimiter ensures find() cannot match part of a checksum.
    target = ref[0][start:stop]
    key = "|" + "|".join(target) + "|"
    screen = "|" + "|".join(candidate[0]) + "|"
    pos = screen.find(key)
    if pos < 0:
        return f"no complete match, {len(set(target).intersection(candidate[0]))} distinct screen CRCs in common"
    if screen.find(key, pos + 1) >= 0:
        return "multiple matching intervals, choose a longer or more varied window"
    shift = pos // 9 - start
    frames = range(start, stop)
    end = sum(ref[1][i] == candidate[1][i + shift] for i in frames)
    if any(i not in ref[2] or i + shift not in candidate[2] for i in frames):
        raise ValueError("missing render samples in the matching interval")
    draw = sum(ref[2][i] == candidate[2][i + shift] for i in frames)
    return f"offset {shift:+d}, screens {len(frames)}, four planes at draw {draw}, at frame end {end}"


def report_events(base, args, mult):
    change = select = irq = preceding = None
    for i, row in enumerate(rows(base, "events")):
        what = row["event"]
        pc = int(row["cs"], 16), int(row["ip"], 16)
        if what == "int-0a":
            preceding = i, row
        if not select and what == "out-a6" and pc == args.switch_pc and (int(row["value"]) & 1) == args.page:
            select, irq = row, preceding
        if not change and what in ("changed-e0", "changed-e1") and pc == args.write_pc:
            change = i, row
        if select and change:
            break
    if not select or not change or not irq:
        raise ValueError("missing watched change, page selection or previous IRQ2 in trace window")
    i, marker = change
    j, interrupt = irq
    frame = int(marker["frame"])
    page = marker["event"][-1]
    # The clock wraps at 2^32. Only time nearby, ordered events.
    gap = "n/a"
    if abs(frame - int(interrupt["frame"])) <= 8:
        sign = 1 if i > j else -1
        cycles = sign * ((sign * (int(marker["clock"]) - int(interrupt["clock"]))) & 0xffffffff)
        gap = f"{cycles / (2457.6 * mult):+.3f} ms"
    return (f"frame {frame} E+{int(marker['value']):04x} changed on page {page}, "
            f"display {marker['display']}, access {marker['access']}, "
            f"A6h={args.page} frame {select['frame']}, IRQ2 frame {interrupt['frame']}, change - IRQ2 {gap}")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("directory", type=Path)
    p.add_argument("cases", nargs="+", help="first case is the reference, e.g. x40-v6 x80-v4")
    p.add_argument("--window", required=True, help="reference frame range, begin:end, excluding end")
    p.add_argument("--write-pc", type=address, help="first watched change at this CS:IP boundary")
    p.add_argument("--switch-pc", type=address, help="first write to A6h at this CS:IP selecting --page")
    p.add_argument("--page", type=int, choices=(0, 1), default=0)
    args = p.parse_args()
    if (args.write_pc is None) != (args.switch_pc is None):
        p.error("pass both addresses or neither")
    if not re.fullmatch("[0-9]+:[0-9]+", args.window):
        p.error("expected begin:end")
    start, stop = map(int, args.window.split(":"))
    ref = None
    for case in args.cases:
        tag = re.fullmatch("x([1-9][0-9]*)-v[0-9]+", case)
        if not tag or int(tag[1]) > 0xffffffff // 2457600:
            p.error("expected a case like x40-v6")
        base = args.directory / case
        try:
            data = samples(base)
            if ref is None:
                ref = data
                if not 0 <= start < stop <= len(ref[0]):
                    p.error("choose a nonempty window within the reference")
                print(f"Reference [{start},{stop}), {len(set(ref[0][start:stop]))} distinct screen CRCs")
            print(case, matches(ref, data, start, stop))
            if args.write_pc is not None:
                print(" ", report_events(base, args, int(tag[1])))
        except (ValueError, TypeError, OSError, csv.Error, KeyError) as error:
            p.error(f"{case}: {error}")


if __name__ == "__main__":
    main()
