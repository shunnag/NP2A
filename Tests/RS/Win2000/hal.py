#!/usr/bin/env python3
"""Match an installed PC-98 HAL and kernel against an original Windows 2000 disc.
Read a powered-off HDI with WINNT on the first NTFS partition. Neither input is mounted.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

TARGETS = {
    "mps-mp": ("HAL98MP.DLL", "NTKRNLMP.EX_"),
    "mps-up": ("HAL98APC.DLL", "NTOSKRNL.EX_"),
    "timer": ("HAL98TMR.DLL", "NTOSKRNL.EX_"),
    "10mhz": ("HAL98UP.DLL", "NTOSKRNL.EX_"),
}


def volume(hdi, target):
    """PC-98 partitions record zero-based sector, head and cylinder, inclusive end."""
    with hdi.open("rb") as src:
        header = src.read(32)
        if len(header) != 32:
            raise SystemExit("Truncated HDI header")
        offset, size, block, sectors, heads, cylinders = struct.unpack_from("<6I", header, 8)
        if (block != 512 or not sectors or not heads or not cylinders or offset < 32 or
                size != block * sectors * heads * cylinders or offset + size > hdi.stat().st_size):
            raise SystemExit("Expected an HDI with 512-byte sectors")
        src.seek(offset + block)
        entry = src.read(32)

        def position(index):
            sector, head, cylinder = struct.unpack_from("<BBH", entry, index)
            if sector >= sectors or head >= heads or cylinder >= cylinders:
                raise SystemExit("Partition outside HDI geometry")
            return (cylinder * heads + head) * sectors + sector

        first = position(8)
        count = position(12) + 1 - first
        if first < 2 or count < 16:
            raise SystemExit("Invalid first partition")
        src.seek(offset + first * block)
        boot = src.read(block)
        if (boot[3:11] != b"NTFS    " or struct.unpack_from("<H", boot, 11)[0] != block or
                struct.unpack_from("<Q", boot, 40)[0] + 1 != count):
            raise SystemExit("Expected a first NTFS partition occupying the recorded extent")
        with target.open("xb") as dst:
            # The PC-98 VBR has EB 52 00. The 7-Zip NTFS reader expects
            # EB xx 90. Change only its disposable input, never the HDI.
            if boot[:3] == b"\xeb\x52\x00":
                boot = b"\xeb\x52\x90" + boot[3:]
            dst.write(boot)
            remaining = (count - 1) * block
            while remaining:
                chunk = src.read(min(remaining, 4 << 20))
                if not chunk:
                    raise SystemExit("Truncated partition")
                dst.write(chunk)
                remaining -= len(chunk)


def compare(hdi, iso, work):
    seven = shutil.which("7zz") or shutil.which("7z")
    if not seven:
        raise SystemExit("Install 7-Zip (7zz or 7z)")

    def read(fmt, filename, *members):
        with subprocess.Popen([seven, "x", "-t" + fmt, "-so", "-ssc-", filename, *members],
                              stdout=subprocess.PIPE, stdin=subprocess.DEVNULL) as p:
            data = p.stdout.read(8 << 20)
            if len(data) == 8 << 20:
                p.kill()
            if p.wait() or not 0 < len(data) < 8 << 20:
                raise SystemExit("Cannot read " + (members[0] if members else "compressed kernel"))
            return data

    part = work / "disk.ntfs"
    volume(hdi, part)
    matches = set(TARGETS)
    for index, dest in enumerate(("hal.dll", "ntoskrnl.exe")):
        installed = read("ntfs", part, "WINNT/SYSTEM32/" + dest)
        sources = sorted({names[index] for names in TARGETS.values()})
        found = []
        for name in sources:
            raw = read("iso", iso, "NEC98/" + name)
            if name.endswith("_"):
                cab = work / (name + ".cab")
                cab.write_bytes(raw)
                raw = read("cab", cab)
            if raw == installed:
                found.append(name)
        if not found:
            raise SystemExit(f"{dest} differs from all disc candidates. Check the edition and service pack.")
        print(f"{dest} ({len(installed)} bytes) matches {', '.join(found)}")
        matches = {key for key in matches if TARGETS[key][index] in found}
    if len(matches) != 1:
        raise SystemExit("The two files do not identify a single setup target")
    return matches.pop()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--iso", type=Path, required=True)
    parser.add_argument("--hdi", type=Path, required=True)
    parser.add_argument("--expect", choices=TARGETS)
    args = parser.parse_args()
    os.umask(0o077)
    with tempfile.TemporaryDirectory(prefix="np2a-rs-hal-") as work:
        target = compare(args.hdi.expanduser().resolve(), args.iso.expanduser().resolve(), Path(work))
    print("Installed target", target)
    if args.expect and target != args.expect:
        raise SystemExit("Expected " + args.expect)


if __name__ == "__main__":
    main()
