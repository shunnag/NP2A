"""Read the observational parts of one N98 DOS log without running the core.
Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
"""
import re


TRANSFER_NAMES = ("base", "RAM", "toB", "BtoB", "fill", "TDW", "RMW", "EGC")


def transfers(rows, extended):
    """Read N98 10+ totals. The COM emits either all counts or all N/A."""
    if len(rows) != 2:
        raise ValueError("expected two /V rows")
    tick = r" (?:[0-9A-F]{6}|N/A)"
    first = re.fullmatch(r"VR 32K words base RAM toB BtoB fill=((?:" + tick + r"){5})", rows[0])
    second = re.fullmatch(r"VR check=([0-9A-F]{2}) restore=(0[01])(?: TDW RMW EGC=((?:" + tick + r"){3}))?", rows[1])
    if not first or not second or bool(second[3]) != extended:
        raise ValueError("invalid /V rows or missing /E results")
    fields = (first[1] + (second[3] or "")).split()
    mask, restore = int(second[1], 16), int(second[2])
    if mask >= 1 << len(fields):
        raise ValueError("unexpected /V check bits")
    if "N/A" in fields:
        if set(fields) != {"N/A"}:
            raise ValueError("mixed /V counts and N/A")
        return mask, restore, None
    times = dict(zip(TRANSFER_NAMES, (int(v, 16) for v in fields)))
    if not times["RAM"]:
        raise ValueError("expected /V RAM time or N/A")
    return mask, restore, times


def transfer_report(rows, extended, version):
    mask, restore, times = transfers(rows, extended)
    failed = [name for i, name in enumerate(TRANSFER_NAMES) if mask & (1 << i)]
    report = [f"VR check={mask:02X} restore={restore:02X}"]
    if failed:
        report.append("  transfer mismatch: " + ", ".join(failed))
    if restore:
        report.append("  VRAM restoration mismatch")
    if times is None:
        report.append("  ARTIC N/A")
        if version == "10":
            report.append("  N98 10 can hide a valid count. Repeat with N98 11.")
    else:
        report.append("  32768 words per transfer. Raw times include overhead.")
        for name, ticks in times.items():
            row = f"  {name:<4} {ticks:8d} ticks  {ticks / 307.2:10.3f} ms"
            if name != "base" and not (mask or restore):
                row += f"  time/RAM={ticks / times['RAM']:.3f}"
            report.append(row)
    return bool(mask or restore), report


# Derive a step from the data independently of the address returned by
# CSRR. Leave unfamiliar patterns undecoded rather than guessing a pitch.
def steps(kind, words, ead):
    data = [words[i:i+4] for i in range(0, len(words), 4)]
    taps = (20, 40, 80)
    if kind == "RDAT":
        marks = dict(zip(("4242", "2424", "1818"), taps))
        observed = marks.get(data[1]) if data[0] == "8181" else None
    else:
        on = "FFFF" if kind == "WDAT" else "0080"
        observed = None
        for i, step in enumerate(taps):
            if data == [on] + [on if i == j else "0000" for j in range(3)]:
                observed = step
    address = {0x7f40 + 2*n: n for n in taps}.get(int(ead, 16))
    return observed or "?", address or "?"


def paired_bus(bus_results):
    """Append the 84-pixel prediction to each original 68-pixel trial."""
    paired = []
    for line in bus_results:
        first = line.split("=")[1][:4]
        paired.append(line + "/" + first + "FFFF"*4 + "00F0FFFF")
    return paired


def bus_advance(five, six):
    """Conditional residue, not an absolute count or a timing measurement."""
    if five[:4] != six[:4]:
        return None
    pos = []
    for period, data in ((5, five), (6, six)):
        words = [data[i:i+4] for i in range(4, len(data), 4)]
        if len(words) != period or words.count("00F0") != 1 or words.count("FFFF") != period - 1:
            return None
        pos.append(words.index("00F0") + 1)
    return next(n for n in range(30) if (n + pos[0]) % 5 == 0 and (n + pos[1]) % 6 == 0)


def bus_trace(line, label, paired):
    word = r"[0-9A-F]{24}" + (r"/[0-9A-F]{28}" if paired else "")
    if not re.fullmatch(re.escape(label) + "=" + word + rf"( p0[123]={word}){{0,3}}", line):
        raise ValueError(f"invalid {label} row")
    # N98 prints a secondary plane only when it differs from blue.
    fields = line.split("=", 1)[1].split()
    traces = {"p00": fields[0]}
    prior = "p00"
    for field in fields[1:]:
        plane, data = field.split("=")
        if plane <= prior or data == fields[0]:
            raise ValueError(f"invalid {label} plane {plane}")
        traces[plane] = data
        prior = plane
    return traces


def compare(text, dgd_results, bus_results):
    """Return (DOS failed or observations differ, printable report).

    Only /H and /B use NP2A predictions. /V reports its own checks and timings.
    """
    lines = text.rstrip("\r\n\x1a").splitlines()
    marks = [s for s in lines if s.startswith("N98:")]
    banner = r"N98:BEGIN  PC-98 DOS ([89]|1[012])  hex ARTIC ticks \(307200 Hz\)"
    begin = re.fullmatch(banner, lines[0]) if lines else None
    if not begin or len(marks) != 2 or lines[-1] not in ("N98:OK", "N98:FAIL"):
        raise ValueError("expected one complete redirected N98 log (versions 8 through 12)")
    version = begin[1]
    sync = [s for s in lines if s.startswith("SYNC ")]
    timing = r"SYNC 54D\.2=(00|04) changes=[0-9A-F]{4} high=[0-9A-F]{4} t=([0-9A-F]{6}|N/A)"
    if len(sync) != 1 or not re.fullmatch(timing, sync[0]):
        raise ValueError("missing or invalid SYNC line")
    clock = "5" if sync[0].startswith("SYNC 54D.2=04 ") else "2.5"
    report = [f"N98 {version}  {lines[-1]}  54D.2 clock {clock} MHz"]
    changed = samples = 0

    def note(label, actual, expected, detail):
        nonlocal changed, samples
        samples += 1
        diff = actual != expected
        changed += diff
        report.append(f"{label}  {detail}  {'DIFF' if diff else 'same'}")
        if diff:
            report.append(f"  log   {actual}")
            report.append(f"  NP2A  {expected}")

    dgd = [s for s in lines if s.startswith("DGD")]
    bus = [s for s in lines if s.startswith("BUS")]
    vr = [s for s in lines if s.startswith("VR ")]
    if not dgd and not bus and not vr:
        raise ValueError("no /H, /B or /V observations")
    vr_failed = False
    if vr:
        if int(version) < 10:
            raise ValueError("expected N98 10 or later for /V")
        extended = any(s.startswith("EGC first=") for s in lines)
        vr_failed, rows = transfer_report(vr, extended, version)
        report.extend(rows)
    if dgd:
        expected = dgd_results(clock)
        if version == "8" or len(dgd) != len(expected):
            raise ValueError("expected all four /H pairs from N98 9 or later")
        for line, model in zip(dgd, expected):
            label, values = model.split("=")
            kind = label.split()[1]
            prefix, _, raw = line.partition("=")
            if prefix != label or len(raw.split()) != 2:
                raise ValueError(f"expected two samples for {label}")
            length = 8 if kind == "RDAT" else 16
            fmt = rf"([0-9A-F]{{{length}}})@([0-9A-F]{{6}})([0-9A-F]{{4}})\+([0-9A-F]{{4}})"
            for bit, (value, want) in enumerate(zip(raw.split(), values.split())):
                m = re.fullmatch(fmt, value)
                if not m:
                    raise ValueError(f"invalid {label} sample {bit}")
                step, addr = steps(kind, m[1], m[2])
                note(f"{label} {bit}", value, want,
                     f"data-step={step} EAD-step={addr} mask={m[3]} extra={int(m[4], 16)}")
    if bus:
        paired = int(version) >= 12
        expected = paired_bus(bus_results) if paired else bus_results
        if len(bus) != len(expected):
            raise ValueError("expected all six /B rows")
        if paired:
            report.append("Advance mod 30 assumes the same whole-word count in both trials.")
        for line, model in zip(bus, expected):
            label, value = model.split("=")
            for plane, raw in bus_trace(line, label, paired).items():
                for period, (data, want) in enumerate(zip(raw.split("/"), value.split("/")), 5):
                    positions = [str(i) for i in range(1, period+1) if data[i*4:i*4+4] == "00F0"]
                    name = f"{label} {plane}" + (f" period={period}" if paired else "")
                    note(name, data, want, f"first={data[:4]} 00F0={','.join(positions) or '-'}")
                if paired:
                    n = bus_advance(*raw.split("/"))
                    report.append(f"  {label} {plane} advance={n if n is not None else '?'}")
    if samples:
        report.append(f"{changed} of {samples} observations differ from NP2A")
    return vr_failed or changed != 0 or lines[-1] != "N98:OK", "\n".join(report)

def check(dgd_results, bus_results):
    """Run with the N98 build, including CI hosts with no DOS image."""
    start = "N98:BEGIN  PC-98 DOS 9  hex ARTIC ticks (307200 Hz)"
    sync = "SYNC 54D.2=00 changes=6060 high=0317 t=00AA23"
    log = "\r\n".join([start, sync, *dgd_results("2.5"), *bus_results, "N98:OK", ""])

    def read(data):
        return compare(data, dgd_results, bus_results)

    changed, text = read(log + "\x1a")
    if changed or text.count("data-step=40 EAD-step=40") != 8 or text.count("00F0=4") != 6:
        raise ValueError("N98 log comparison lost a sample")
    if read(log.replace("DOS 9 ", "DOS 10 "))[0]:
        raise ValueError("N98 10 lost a sample")
    altered = log.replace("81812424", "81814242", 1)
    altered = altered.replace(bus_results[0], bus_results[0] + " p02=" + "0000"*6)
    changed, text = read(altered)
    if not changed or "data-step=20 EAD-step=40" not in text or "BUS CPU p02" not in text or text.count("DIFF") != 2:
        raise ValueError("N98 log comparison missed a difference")
    # Inject every phase, including zero. A five-word wrap alone
    # aliases 0 and 5. Numbering is one-based from the first CPU write.
    def pattern(n, period):
        return "09A0" + "".join("00F0" if (n+i) % period == 0 else "FFFF" for i in range(1, period+1))

    head = start.replace("DOS 9 ", "DOS 12 ")
    pairs = paired_bus(bus_results)
    both = "\n".join([head, sync, *pairs, "N98:OK"])
    for n in range(30):
        paired = both.replace(pairs[0], "BUS CPU=" + pattern(n, 5) + "/" + pattern(n, 6))
        changed, text = read(paired)
        if changed != (n != 1) or f"  BUS CPU p00 advance={n}" not in text.splitlines():
            raise ValueError(f"paired bus tests missed phase {n}")
    # Only one of the two periods need differ from blue.
    extra_planes = "".join(f" p0{i}=" + pattern(n, 5) + "/" + pattern(n, 6)
                           for i, n in ((1, 6), (2, 7)))
    varied = both.replace(pairs[0], pairs[0] + extra_planes + " p03=" + "0000"*6 + "/" + "0000"*7)
    changed, text = read(varied)
    for plane, want in enumerate(("1", "6", "7", "?")):
        if not changed or f"  BUS CPU p0{plane} advance={want}" not in text.splitlines():
            raise ValueError(f"wrong paired result for plane {plane}")
    for other in ("0000" + pattern(1, 6)[4:], "09A0"+"FFFF"*6, "09A0"+"00F0"*6,
                  "09A0"+"FFFF"*4+"00F0ABCD"):
        changed, text = read(both.replace(pairs[0], bus_results[0] + "/" + other))
        if not changed or "  BUS CPU p00 advance=?" not in text.splitlines():
            raise ValueError("assigned an advance to ambiguous data")
    head = start.replace("DOS 9 ", "DOS 11 ")
    base = "VR 32K words base RAM toB BtoB fill= 000000 000100 000200 000300 000400"
    checks = "VR check=00 restore=00"
    extra = " TDW RMW EGC= 000500 000600 000700"
    vr = "\r\n".join([head, base, checks, sync, "N98:OK"])
    all_rows = log.replace(start, head).replace(sync, "\r\n".join(["EGC first=C35A rows=694B2ACFBD4413F8 ctrl=2D5A3CA7", base, checks + extra, sync]))
    changed, text = read(all_rows)
    if changed or "time/RAM=7.000" not in text or "0 of 14 observations" not in text:
        raise ValueError("lost a mixed /H /B /V /E observation")
    if read(vr)[0] or "256 ticks" not in read(vr)[1]:
        raise ValueError("missing /V time")
    no_timer = vr.replace("DOS 11 ", "DOS 10 ").replace(base, base.partition("=")[0] + "=" + " N/A"*5)
    changed, text = read(no_timer)
    if changed or "ARTIC N/A" not in text or "time/RAM" in text or "Repeat" not in text:
        raise ValueError("expected missing timer on N98 10")
    for i, name in enumerate(TRANSFER_NAMES):
        bad = all_rows.replace("check=00", f"check={1 << i:02X}").replace("N98:OK", "N98:FAIL")
        changed, text = read(bad)
        if not changed or "transfer mismatch: " + name not in text or "time/RAM" in text:
            raise ValueError("missing /V mismatch")
    if not read(vr.replace("restore=00", "restore=01"))[0]:
        raise ValueError("missed /V restoration failure")
    for invalid in (log.replace("DOS 9 ", "DOS 8 "), log.replace("DOS 9 ", "DOS 12 "),
                    both.replace("DOS 12 ", "DOS 11 "), both.replace("DOS 12 ", "DOS 13 "),
                    both.replace(pairs[1], pairs[0]), both.replace(pairs[2], pairs[2][:-1]),
                    both.replace(pairs[5], ""), both.replace(pairs[4], pairs[4] + " p01=" + pairs[4].split("=")[1]),
                    log + log, log.replace("N98:OK", ""), log.replace(bus_results[4], ""),
                    log.replace("DGD RDAT", "DGD WDAT"), log.replace("007F90", "007F9"),
                    vr.replace("DOS 11 ", "DOS 9 "), vr.replace(checks, ""),
                    vr.replace("000100", "000000"), vr.replace("000100", "N/A"),
                    vr.replace("check=00", "check=20"), vr.replace("restore=00", "restore=02"),
                    vr.replace(checks, checks + extra), all_rows.replace(extra, ""),
                    vr.replace(base, base + "\n" + base), vr.replace("000400", "00400")):
        try:
            read(invalid)
        except ValueError:
            continue
        raise ValueError("accepted an incomplete or ambiguous N98 log")
