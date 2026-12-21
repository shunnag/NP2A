# NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""Compute x87 answers using integers only. Run this module to also check QEMU TCG."""
import math
from pathlib import Path
import runpy
import struct
import tempfile

HERE = Path(__file__).resolve().parent


def answers():
    rows = bytearray()
    for pc, p in ((0, 24), (2, 53), (3, 64)):
        # At p bits, sqrt(2) is measured in units of 2^(1-p),
        # and the magnitude of -1/3 in units of 2^(-1-p).
        n = 2 << (2 * (p - 1))
        root = math.isqrt(n)
        quotient, remainder = divmod(1 << (p + 1), 3)
        for rc in range(4):  # nearest/even, down, up, truncate
            cw = 0x7f | pc << 8 | rc << 10
            a = root + (rc == 2 or (rc == 0 and (2 * root + 1)**2 < 4 * n))
            b = quotient + (rc == 1 or (rc == 0 and 2 * remainder > 3))
            row = struct.pack("<HQHQHhh", cw, a << (64 - p), 0x3fff, b << (64 - p), 0xbffd,
                              3 if rc == 2 else 2, -3 if rc == 1 else -2)
            rows.extend(row)
    return bytes(rows)


def sector(assemble, tcg=False):
    image = bytearray(assemble(HERE / "x87-round.S", ["-DTCG"] if tcg else []))
    table = answers()
    if len(table) > 512:
        raise ValueError("x87 answers exceed boot sector")
    image[512:512 + len(table)] = table
    return bytes(image)


if __name__ == "__main__":
    assemble = runpy.run_path(str(HERE.parents[1] / "Scripts/benchmark-core"))["assemble"]
    run_tcg = runpy.run_path(str(HERE / "tcg.py"))["run_tcg"]
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "x87.rom"
        rom = bytearray(sector(assemble, True)[:65536])
        rom[0xfff0:0xfff5] = bytes.fromhex("ea 00 00 00 f0")
        path.write_bytes(rom)
        _, words = run_tcg(path, 1)
        if words != ["52539821"]:
            raise SystemExit(f"QEMU x87 failed at checkpoint {words[0]}")
    print("QEMU TCG x87: sqrt(2), -1/3, +/-2.5 in all 12 PC/RC modes OK")
