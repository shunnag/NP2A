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


# The COM reports words, not a machine identification. Share these
# predictions with the core tests and keep the elapsed time out of them.
EGC_RESULT = "EGC first=C35A rows=694B2ACFBD4413F8 ctrl=2D5A3CA7"
CHARGER = "CHG gate=06 TDW=C35AB1B10303F0F0 RMW=425AC35A431AC2DA"
FIFO = "FIFO CSRR=0101 EAD=7EC000 masks=00083CC3"
LOGIC = "WDAT R/X/C/S=BDDB99998118BDDB DRAW line=FF1F00FC"
STREAM = "WDAT burst=FFFFFFFF00009999 RDAT=9966A55A"
MASKS = {"7220": "FFFFFF1F00FC", "72020": "3CC33C0300C0"}


def dda_result(clock):
    next_word = "7F29" if clock == "5" else "7ED9"
    return f"DDA dots=030000F00008 next={next_word}00100020 restart=FFFF0000"


def display_failures(lines, report):
    """A stopped test has no sample. Keep its diagnostic in DOS order."""
    gate = "09A0/EGC check failed, no charger transfer. gate="
    no_ff2 = "/C /B /E need planar PC-9821, compatible EGC mode and 09A0h."
    seen = False
    for line in lines:
        if line.startswith("09A0/EGC"):
            if not re.fullmatch(re.escape(gate) + "0[0-9A-F]", line):
                raise ValueError("invalid 09A0/EGC check")
            # 00 can also mean the initial flip-flop checks failed.
            # Do not infer four reads or any VRAM results here.
            report.append(line)
        elif line in (no_ff2, "GDC protocol timeout", " VRAM restore failed"):
            report.append(line.lstrip())
        elif line.startswith(("/C /B /E need", "GDC protocol", " VRAM restore")):
            raise ValueError("invalid display diagnostic")
        else:
            continue
        seen = True
    if seen and lines[-1] != "N98:FAIL":
        raise ValueError("expected N98:FAIL after a display failure")
    return seen


def egc_diagnostics(lines, report):
    """Retain a failure even when all three blue-plane samples match."""
    rows = [s for s in lines if s.startswith("EGC ")]
    if not rows:
        return
    suffix = " VRAM restore failed"
    if not rows[0].startswith("EGC first=") or len(rows) > 2:
        raise ValueError("invalid /E rows")
    restored = not rows[-1].endswith(suffix)
    if not restored:
        index = lines.index(rows[-1])
        lines[index] = rows[-1] = rows[-1][:-len(suffix)]
        report.append("EGC VRAM restoration mismatch")
    if len(rows) == 2:
        match = re.fullmatch(r"EGC word=([0-3][0-9A-F]) got=([0-9A-F]{4}) want=([0-9A-F]{4})", rows[1])
        if not match or match[2] == match[3]:
            raise ValueError("invalid /E first mismatch")
        plane, word = divmod(int(match[1], 16), 16)
        report.append(f"EGC plane={plane} word={word} got={match[2]} DOS expected={match[3]}")
    if (not restored or len(rows) == 2) and lines[-1] != "N98:FAIL":
        raise ValueError("expected N98:FAIL after an /E failure")


def display_words(lines, clock, note):
    """Read complete display records. The fields following '=' are hex."""
    def fields(prefix, model, labels):
        hits = [s for s in lines if s.startswith(prefix)]
        if not hits:
            return False
        parts = re.split(r"(?<==)([0-9A-F]+)", model)
        want = parts[1::2]
        pattern = "".join(re.escape(s) if i % 2 == 0 else rf"([0-9A-F]{{{len(s)}}})"
                          for i, s in enumerate(parts))
        match = re.fullmatch(pattern, hits[0])
        if len(hits) != 1 or not match or len(want) != len(labels):
            raise ValueError(f"invalid or repeated {prefix} record")
        for label, value, ref in zip(labels, match.groups(), want):
            note(label, value, ref, value)
        return True

    egc = fields("EGC first", EGC_RESULT, ("EGC first", "EGC rows", "EGC ctrl"))
    charge = fields("CHG ", CHARGER, ("CHG gate", "CHG TDW", "CHG RMW"))
    dda = fields("DDA ", dda_result(clock), ("DDA dots", "DDA next", "DDA restart"))
    common = [s for s in lines if s.startswith(("WDAT ", "FIFO "))]
    if common:
        if (len(common) != 4 or not common[1].startswith("FIFO ") or not common[2].startswith("WDAT R/") or
                not re.fullmatch(r"WDAT 16384 masked t=([0-9A-F]{6}|N/A)", common[0]) or
                not fields("FIFO ", FIFO, ("FIFO CSRR", "FIFO EAD", "FIFO masks")) or
                not fields("WDAT R/", LOGIC, ("WDAT R/X/C/S", "DRAW line")) or
                not fields("WDAT burst", STREAM, ("WDAT burst", "RDAT"))):
            raise ValueError("expected all four /G rows")
    masks = [s for s in lines if s.startswith("WMASK ")]
    if not common and (masks or ((dda or charge) and "GDC protocol timeout" not in lines)):
        raise ValueError("missing /G rows")
    if masks:
        match = re.fullmatch(r"WMASK word\+line=([0-9A-F]{12})", masks[0])
        if len(masks) != 1 or not match:
            raise ValueError("invalid or repeated WMASK record")
        value = match[1]
        chip = next((name for name, bits in MASKS.items() if bits == value), None)
        detail = f"{value} matches NP2A uPD{chip} setting" if chip else value
        note("WMASK", value, tuple(MASKS.values()), detail)
    return egc, bool(common or masks or dda or charge)


def compare(text, dgd_results, bus_results):
    """Return (DOS failed or observations differ, printable report).

    Compare display data with NP2A. /V reports its own checks and timings.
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
        choices = expected if isinstance(expected, tuple) else (expected,)
        diff = actual not in choices
        changed += diff
        report.append(f"{label}  {detail}  {'DIFF' if diff else 'same'}")
        if diff:
            report.append(f"  log   {actual}")
            report.append("  NP2A  " + " or ".join(choices))

    dgd = [s for s in lines if s.startswith("DGD")]
    bus = [s for s in lines if s.startswith("BUS")]
    vr = [s for s in lines if s.startswith("VR ")]
    failed = display_failures(lines, report)
    egc_diagnostics(lines, report)
    egc, graphics = display_words(lines, clock, note)
    if not any((dgd, bus, vr, egc, graphics, failed)):
        raise ValueError("no display words, /H, /B or /V observations")
    vr_failed = False
    if vr:
        if int(version) < 10:
            raise ValueError("expected N98 10 or later for /V")
        vr_failed, rows = transfer_report(vr, egc, version)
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
    if changed or "time/RAM=7.000" not in text or "0 of 17 observations" not in text:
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
    # /E also runs on its own. Compare all three fields independently
    # even when N98 reports OK; use a different bit in each group.
    solo = "\n".join([start.replace("DOS 9 ", "DOS 8 "), sync, EGC_RESULT, "N98:OK"])
    if read(solo)[0]:
        raise ValueError("lost a standalone /E row")
    graphics = [CHARGER, dda_result("2.5"), "WMASK word+line=" + MASKS["7220"],
                "WDAT 16384 masked t=000E47", FIFO, LOGIC, STREAM]
    block = "\n".join([start, sync, *graphics, "N98:OK"])
    fast = block.replace("54D.2=00", "54D.2=04").replace("7ED9", "7F29")
    if read(block)[0] or read(fast.replace("000E47", "N/A"))[0]:
        raise ValueError("lost a /G /C /X /L record or compared its elapsed time")
    if read(fast.replace("FFFFFF1F00FC", "3CC33C0300C0"))[0]:
        raise ValueError("lost the uPD72020 mask")
    for data, labels in [(solo, ["EGC first", "EGC rows", "EGC ctrl"]),
                         (block, ["CHG gate", "CHG TDW", "CHG RMW", "DDA dots", "DDA next",
                                  "DDA restart", "WMASK", "FIFO CSRR", "FIFO EAD", "FIFO masks",
                                  "WDAT R/X/C/S", "DRAW line", "WDAT burst", "RDAT"])]:
        offset = data.index(sync) + len(sync)
        words = list(re.finditer(r"(?<==)(?<! t=)[0-9A-F]+", data[offset:]))
        if len(words) != len(labels):
            raise ValueError("invalid display fixture")
        for m, label in zip(words, labels):
            end = offset + m.end()
            altered = data[:end-1] + format(int(data[end-1], 16) ^ 1, "X") + data[end:]
            changed, text = read(altered)
            if not changed or text.count("DIFF") != 1 or not any(
                    s.startswith(label + " ") and s.endswith("DIFF") for s in text.splitlines()):
                raise ValueError("missed a difference in " + label)
    failure = solo.replace("N98:OK", "N98:FAIL")
    suffix = " VRAM restore failed"
    mismatch = "\nEGC word=3F got=0000 want=821A"
    for err in (suffix, mismatch, mismatch + suffix):
        failed, text = read(failure.replace(EGC_RESULT, EGC_RESULT + err))
        if (not failed or ("EGC VRAM restoration mismatch" in text) != (suffix in err) or
                ("EGC plane=3 word=15 got=0000 DOS expected=821A" in text) != (mismatch in err)):
            raise ValueError("lost the EGC failure record")
    stopped = "09A0/EGC check failed, no charger transfer. gate=0C"
    timeout = "GDC protocol timeout"
    abort = "\n".join([head, stopped, sync, timeout, stopped, *graphics[3:], "N98:FAIL"])
    failed, text = read(abort)
    if (not failed or text.count(stopped) != 2 or timeout not in text or
            "0 of 7 observations" not in text or "CHG TDW" in text):
        raise ValueError("lost an aborted charger transfer or GDC timeout")
    for why in [stopped[:-1] + "0", timeout, suffix,
                "/C /B /E need planar PC-9821, compatible EGC mode and 09A0h."]:
        failed, text = read(failure.replace(EGC_RESULT, why))
        if not failed or why.strip() not in text or "observations" in text:
            raise ValueError("lost a standalone display failure")
    for invalid in (abort.replace("N98:FAIL", "N98:OK"), abort.replace("0C", "1F"),
                    abort.replace("gate=0C", "gate="), abort.replace(timeout, timeout[:-1]),
                    solo.replace(EGC_RESULT, EGC_RESULT + suffix),
                    failure.replace(EGC_RESULT, EGC_RESULT + mismatch.replace("3F", "40")),
                    failure.replace(EGC_RESULT, EGC_RESULT + mismatch.replace("0000", "821A")),
                    solo.replace("C35A", "C35"), solo.replace(" ctrl=", " end="),
                    block.replace(FIFO, ""), block.replace(LOGIC, STREAM),
                    block.replace(STREAM, STREAM + "\n" + STREAM),
                    block.replace("3CC3", "3CC-"), block.replace("7ED9", "7ED"),
                    block.replace("FFFFFF1F00FC", "FFFFFF1F00FC0"),
                    log.replace("DOS 9 ", "DOS 8 "), log.replace("DOS 9 ", "DOS 12 "),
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
