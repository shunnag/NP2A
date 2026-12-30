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


def madd(bits, direction, spill=False):
    """Positive x <- x * 1025/1024 + 1. Round after each guest instruction."""
    def rounded(value, places):
        discard = value.bit_length() - places
        if discard <= 0:
            return value
        unit = 1 << discard
        whole, rest = divmod(value, unit)
        if direction == 0:
            whole += rest * 2 > unit or (rest * 2 == unit and whole & 1)
        elif direction == 2:
            whole += rest != 0
        return whole * unit

    # Fixed point, with space below the 64-bit significand for all
    # ten multiplier bits. Every nonzero intermediate is >= 1.
    x = 0
    for _ in range(400):
        if x % 1024:
            raise ArithmeticError("inexact intermediate")
        product = rounded(x * 1025 // 1024, bits)
        x = rounded(product + (1 << 80), bits)
        if spill:
            x = rounded(x, 53)
    x = rounded(x, 53)
    exponent = x.bit_length() - 1 - 80
    significand = x >> (80 + exponent - 52)
    return ((exponent + 1023) << 52) | (significand - (1 << 52))


def madd_table():
    """Control word and register/spill answers for the Windows and standalone guests."""
    return b"".join(struct.pack("<IQQ", 0x7f | pc << 8 | rc << 10,
                                madd(bits, rc), madd(bits, rc, spill=True))
                    for pc, bits in ((0, 24), (2, 53), (3, 64)) for rc in range(4))


def madd_code(assemble_text):
    """Relocation-free .text of the shared i386 arithmetic routine."""
    return assemble_text(HERE / "Work/win32-x87.S", ["-DLAB_X87"])


def sector(assemble, flags=()):
    image = bytearray(assemble(HERE / "x87-round.S", flags))
    table = answers()
    if len(table) > 512:
        raise ValueError("x87 answers exceed boot sector")
    image[512:512 + len(table)] = table
    return bytes(image)


def check_tcg(path, bench, run_tcg):
    # The first KiB is copied into RAM at reset. Keep the extra kernel
    # and its 12 answers in the remaining ROM, mapped at F0000h.
    start, data = 0x400, 0x500
    flags = ["-DTCG", f"-DPAIR_CODE={start}", f"-DPAIR_ANSWERS={data}"]
    rom = bytearray(sector(bench["assemble"], flags)[:65536])
    code, table = madd_code(bench["assemble_text"]), madd_table()
    if start + len(code) > data or len(table) != 12 * 20:
        raise ValueError("Review x87 pair ROM layout")
    rom[start:start + len(code)] = code
    rom[data:data + len(table)] = table
    rom[0xfff0:0xfff5] = bytes.fromhex("ea 00 00 00 f0")

    def check(expected):
        path.write_bytes(rom)
        _, words = run_tcg(path, 1)
        if words != [expected]:
            raise SystemExit(f"QEMU x87: expected {expected}, got {words[0]}")

    check("52539821")
    # Flip one low bit at a time to catch skipped checks or modes.
    for mode in range(12):
        for error, field in ((1, 4), (2, 12)):
            index = data + mode * 20 + field
            rom[index] ^= 1
            check(f"bad1{mode:02x}{error:02x}")
            rom[index] ^= 1


if __name__ == "__main__":
    bench = runpy.run_path(str(HERE.parents[1] / "Scripts/benchmark-core"))
    run_tcg = runpy.run_path(str(HERE / "tcg.py"))["run_tcg"]
    with tempfile.TemporaryDirectory() as tmp:
        check_tcg(Path(tmp) / "x87.rom", bench, run_tcg)
    print("QEMU TCG x87: sqrt(2), -1/3, +/-2.5, register/RAM multiply-add in 12 PC/RC modes, 24 negative controls OK")
