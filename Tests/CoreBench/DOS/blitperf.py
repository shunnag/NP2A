"""ReC98 blitperf. Use the author's original EXEs on private FreeDOS(98) copies.

Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
"""
import hashlib
import io
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zipfile


# https://rec98.nmlgc.net/blog/2025-09-10#xfade-res-2025-09-10
ARCHIVE = "a2cd95e17d940e16fbbd1d9a254d0bd721b848b80938f29ffb7402b6e10405bb"
XF = "xfade386"
WIDE = "wide386"
COLUMNS = {
    XF: ("EGC (optimized)", "EGC (ZUN)", "GRCG + CPU", "CPU only"),
    WIDE: ("Displaced", "Marching", "MOVS", "REP MOVS"),
}
# Base clock, multiplier, sprites per step. The smallest case has to
# take more than one retrace, or the benchmark rejects the entire run.
CLOCKS = [(1996800, 8, {XF: 8, WIDE: 512}), (2457600, 27, {XF: 16, WIDE: 2048})]


def load(path):
    # Keep all members in memory and never install code from another ZIP.
    if not path.is_file() or path.stat().st_size != 129056:
        raise ValueError("expected the September 2025 ReC98 benchmarks ZIP")
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != ARCHIVE:
        raise ValueError("unexpected ReC98 archive hash")
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        return {key: z.read(key + ".exe") for key in COLUMNS}


def stripes(reverse):
    """640x400, 4 bpp. Each row alternates palette entries 5 and 10.

    Pi bitstream description: https://mooncore.eu/bunny/txt/pi-pic.htm
    Start with two delta codes (11, 11 or 6, 5), then copy 16 rows at
    a time. Alternate the one- and two-row predictors so that a repeated
    location code never switches the decoder back to literals.
    """
    header = b"PiNP2A test\x1a\0\0\0\0\x04N98A\0\0" + struct.pack(">HH", 640, 400)
    palette = bytes(c * 17 for c in range(16) for _ in range(3))
    seed = "0101001001" if reverse else "011011011011"
    length = bin(320 * 16)[2:]
    repeat = "1" * (len(length) - 1) + "0" + length[1:]
    bits = seed + "".join(("10" if i % 2 else "01") + repeat for i in range(25))
    bits += "0" * (-len(bits) % 8)
    return header + palette + int(bits, 2).to_bytes(len(bits) // 8, "big") + bytes(16)


def counts(screen, key, sprites):
    """Read complete rows of elapsed vertical retraces, not slowdown counts."""
    lines = screen.splitlines()
    title = f"Sprite count: {sprites}"
    if (lines.count(title) != 1 or lines.count("N98:DONE") != 1 or
            "N98:BAD" in screen or "Sprite count is too low" in screen):
        raise ValueError("missing or unsuccessful blitperf result")
    rows = lines[lines.index(title) + 1:lines.index("N98:DONE")]
    if len(rows) != 21 or [x.strip() for x in rows[0].split("|")] != ["W", *COLUMNS[key]]:
        raise ValueError("incomplete blitperf table")
    steps = 48 if key == XF else 40
    result = {}
    for width, line in zip(range(32, 641, 32), rows[1:]):
        cells = [s.strip() for s in line.split("|")]
        if len(cells) != 5 or cells[0] != str(width):
            raise ValueError(f"expected width {width} and all four methods")
        ticks = []
        for cell in cells[1:]:
            match = re.fullmatch(r"([0-9]{1,2})/ *([0-9]{1,2}) +([0-9]{1,4})", cell)
            if not match:
                raise ValueError(f"invalid blitperf cell {cell!r}")
            slow, done, elapsed = map(int, match.groups())
            if slow > steps or done != steps or elapsed <= steps:
                raise ValueError(f"incomplete timing at width {width}")
            ticks.append(elapsed)
        result[width] = ticks
    return result


def check():
    """Exercise both layouts even when the external test disks are absent."""
    for key, sprites, steps in ((XF, 8, 48), (WIDE, 512, 40)):
        title = f"Sprite count: {sprites}"
        heading = "W   | " + " | ".join(COLUMNS[key])
        rows = [f"{w:3d}" + "".join(f" | {steps:2}/{steps:2}   {w*2+i:4}" for i in range(4))
                for w in range(32, 641, 32)]
        screen = "\n".join([title, heading, *rows, "N98:DONE"])
        if counts(screen, key, sprites)[320] != [640, 641, 642, 643]:
            raise ValueError("expected elapsed retraces for the four methods")
        for old, new in ((title, title + "0"), (heading, heading + " | ?"),
                         (rows[0], rows[1]), (rows[19], ""), (f"/{steps}", "/ 1"),
                         (f"{steps}/", "99/"), ("  64", "  10"),
                         ("N98:DONE", ""), ("N98:DONE", "N98:BAD\nN98:DONE")):
            try:
                counts(screen.replace(old, new, 1), key, sprites)
            except ValueError:
                continue
            raise ValueError(f"accepted corrupt {key} table after replacing {old!r}")


def run(exe, source, programs, clone, install, digest):
    for name, body in programs.items():
        print(f"{name}.exe: {len(body)} bytes, SHA-256 {hashlib.sha256(body).hexdigest()}", flush=True)
    for base, multiplier, loads in CLOCKS:
        for key, sprites in loads.items():
            with tempfile.TemporaryDirectory(prefix="pc98-blit-") as folder:
                disk = clone(Path(folder), source, "fd")
                pictures = (stripes(False), stripes(True)) if key == XF else ()
                install(disk, False, programs[key], f"/s {sprites}", name=key.upper().encode("ascii"),
                        pictures=pictures)
                disk.chmod(0o400)
                before = digest(disk)
                proc = subprocess.run([exe, "ia32", folder, disk, "fd", "72020", "2.5", str(multiplier),
                                       str(base), "blitperf"], stdout=subprocess.PIPE, text=True,
                                      errors="replace", timeout=1200)
                if digest(disk) != before:
                    raise SystemExit("blitperf changed its read-only test disk")
            try:
                if proc.returncode:
                    raise ValueError(f"host returned {proc.returncode}")
                rows = counts(proc.stdout, key, sprites)
            except ValueError as e:
                raise SystemExit(f"{key} {base} x {multiplier}: {e}\n{proc.stdout}") from e
            for line in proc.stdout.splitlines():
                if line.startswith(("CLOCK ", "HOST ")):
                    print(line)
            # WIDE uses 40-row sprites. The published unit is 128 sprites
            # (nominally 5,120 rows), including the benchmark's clipping.
            units = 48 * sprites if key == XF else 40 * sprites // 128
            print(f"{key} /s {sprites}, vertical retraces / {units}: " + " | ".join(COLUMNS[key]))
            for width, ticks in rows.items():
                print(f"{width:3d} " + " ".join(f"{v:4d}" for v in ticks) + "  " +
                      " ".join(f"{v/units:.4f}" for v in ticks))
            print(f"{key}: 20 widths x 4 methods complete", flush=True)
