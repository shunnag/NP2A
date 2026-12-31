#!/usr/bin/env python3
"""Compare original and patched Cirrus word/dword writes without booting a guest.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import os
from pathlib import Path
import runpy
from statistics import median
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
STATE = runpy.run_path(str(HERE / "test-state.py"))


def writers(path, encoding):
    text = path.read_text(encoding=encoding)
    return STATE["between"](text, "void cirrus_linear_writeb(",
                            "static CPUReadMemoryFunc *cirrus_linear_read[3]")


def compare(tmp, before, after, timing):
    (tmp / "before.inc").write_text(before.replace("cirrus_linear_write", "original_write"))
    (tmp / "after.inc").write_text(after)
    binary = tmp / "packed"
    cmd = [os.environ.get("CC", "cc"), "-std=c11", "-Wall", "-Wextra", "-Werror",
           "-Wno-unused-parameter", "-I", tmp, HERE / "test-packed.c", "-o", binary]
    for flags in ([], ["-DTARGET_WORDS_BIGENDIAN"]):
        subprocess.run([*cmd, "-O2", "-fsanitize=address,undefined",
                        "-fno-sanitize-recover=all", *flags], check=True)
        subprocess.run([binary], check=True)
    if timing:
        subprocess.run([*cmd, "-O3", "-DTIMING"], check=True)
        lines = subprocess.check_output([binary], text=True).splitlines()
        for width in (2, 4):
            for offset in (0, 1):
                rows = [line.split() for line in lines if line.startswith(f"{width} {offset} ")]
                if len(rows) != 10:
                    raise SystemExit("Missing timing sample")
                a, b = [median(float(r[i]) for r in rows) for i in (2, 3)]
                print(f"{width * 8} bits +{offset} median {a:.3f} -> {b:.3f} ms ({a / b:.2f}x)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("zip", type=Path)
    parser.add_argument("--np2kai", action="store_true", help="also check this checkout's generated source")
    parser.add_argument("--timing", action="store_true", help="time the little-endian writers separately")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="np21w-packed-") as folder:
        tmp = Path(folder).resolve()
        beta = STATE["extract"](args.zip, tmp)
        rel = Path("wab/cirrus_vga.c")
        before = writers(tmp / rel, "cp932")
        patch = HERE / "rev108b7-cirrus-packed.patch"
        subprocess.run(["git", "apply", "--whitespace=nowarn", patch], cwd=tmp, check=True)
        print(f"NP21/W rev108 beta {beta}", flush=True)
        compare(tmp, before, writers(tmp / rel, "cp932"), args.timing)
        if args.np2kai:
            print("NP2kai", flush=True)
            root = HERE.parents[1]
            compare(tmp, writers(root / "Vendor/NP2kai" / rel, "utf-8"),
                    writers(root / "Sources/NP2Core/patched" / rel, "utf-8"), args.timing)


if __name__ == "__main__":
    main()
