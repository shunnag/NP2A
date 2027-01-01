#!/usr/bin/env python3
"""Exercise NP21/W's SSE transfers, shuffles and MMX/SSE2 packed shifts.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
from pathlib import Path
import runpy
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
revision = runpy.run_path(str(HERE / "test-win-objects.py"))["revision"]
CORE = runpy.run_path(str(HERE.parents[1] / "Scripts/test-core-sse"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--np2kai", action="store_true", help="also compare this checkout's generated source")
    args = parser.parse_args()
    beta = revision(args.archive)
    with tempfile.TemporaryDirectory(prefix="np21w-sse-") as folder:
        tmp = Path(folder).resolve()
        with zipfile.ZipFile(args.archive) as z:
            for path in CORE["HANDLERS"].keys() | CORE["SHIFTS"].keys():
                target = tmp / path
                target.parent.mkdir(parents=True)
                target.write_bytes(z.read("np21w-src-rev108-scanlines-v2/" + path))
        before = CORE["handlers"](tmp, "before_")
        shifts = CORE["handlers"](tmp, "before_", CORE["SHIFTS"])
        for name in ("sse-alias", "movss", "packed-shift"):
            patch = HERE / f"rev108b7-{name}.patch"
            subprocess.run(["git", "apply", "--whitespace=nowarn", patch], cwd=tmp, check=True)
        print(f"NP21/W rev108 beta {beta}", flush=True)
        CORE["check"](tmp, before, CORE["handlers"](tmp))
        CORE["check"](tmp, shifts, CORE["handlers"](tmp, selected=CORE["SHIFTS"]), "packed-shift.c")
        if args.np2kai:
            print("NP2kai", flush=True)
            CORE["main"]()


if __name__ == "__main__":
    main()
