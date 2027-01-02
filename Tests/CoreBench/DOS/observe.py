"""Read the observational parts of one N98 DOS log without running the core.
Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
"""
import re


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


def compare(text, dgd_results, bus_results):
    """Return (DOS failed or observations differ, printable report).

    Only /H and /B are compared. N98:OK is independent of both groups.
    """
    lines = text.rstrip("\r\n\x1a").splitlines()
    marks = [s for s in lines if s.startswith("N98:")]
    banner = r"N98:BEGIN  PC-98 DOS ([89]|10)  hex ARTIC ticks \(307200 Hz\)"
    begin = re.fullmatch(banner, lines[0]) if lines else None
    if not begin or len(marks) != 2 or lines[-1] not in ("N98:OK", "N98:FAIL"):
        raise ValueError("expected one complete redirected N98 8, 9 or 10 log")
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
    if not dgd and not bus:
        raise ValueError("no /H or /B observations")
    if dgd:
        expected = dgd_results(clock)
        if version == "8" or len(dgd) != len(expected):
            raise ValueError("expected all four /H pairs from N98 9 or 10")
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
        if len(bus) != len(bus_results):
            raise ValueError("expected all six /B rows")
        for line, model in zip(bus, bus_results):
            label, value = model.split("=")
            if not re.fullmatch(re.escape(label) + r"=[0-9A-F]{24}( p0[123]=[0-9A-F]{24}){0,3}", line):
                raise ValueError(f"invalid {label} row")
            # N98 prints a secondary plane only when it differs from blue.
            fields = line.split("=", 1)[1].split()
            prior = "p00"
            traces = [(prior, fields[0])]
            for field in fields[1:]:
                plane, data = field.split("=")
                if plane <= prior or data == fields[0]:
                    raise ValueError(f"invalid {label} plane {plane}")
                traces.append((plane, data))
                prior = plane
            for plane, data in traces:
                positions = [str(i) for i in range(1, 6) if data[i*4:i*4+4] == "00F0"]
                note(f"{label} {plane}", data, value,
                     f"first={data[:4]} 00F0={','.join(positions) or '-'}")
    report.append(f"{changed} of {samples} observations differ from NP2A")
    return changed != 0 or lines[-1] != "N98:OK", "\n".join(report)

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
    for invalid in (log.replace("DOS 9 ", "DOS 8 "), log.replace("DOS 9 ", "DOS 11 "),
                    log + log, log.replace("N98:OK", ""), log.replace(bus_results[4], ""),
                    log.replace("DGD RDAT", "DGD WDAT"), log.replace("007F90", "007F9")):
        try:
            read(invalid)
        except ValueError:
            continue
        raise ValueError("accepted an incomplete or ambiguous N98 log")
