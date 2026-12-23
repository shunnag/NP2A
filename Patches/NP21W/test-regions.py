#!/usr/bin/env python3
"""Compare NP21/W's original and compact screen snapshots on visible rectangles.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import hashlib
import os
from pathlib import Path
import runpy
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ARCHIVE = runpy.run_path(str(HERE / "test-win-objects.py"))["ARCHIVE"]
PATCH = HERE / "rev108b7-npdisp-regions.patch"


def prepare(tmp, archive, *, row=False):
    """Keep the original dispatcher, ROP, pixel and clip implementations."""
    if hashlib.sha256(archive.read_bytes()).hexdigest() != ARCHIVE:
        raise SystemExit("Expected the original NP21/W rev108 beta 7 source archive")
    relative = "wab/npdisp2k/"
    with zipfile.ZipFile(archive) as z:
        def read(name):
            item, = [p for p in z.namelist() if p.endswith("/" + relative + name)]
            return z.read(item).decode("ascii")

        header = read("npdisp_w2k.h")
        internal = read("npdisp_w2k_internal.h")
        before = read("npdisp_w2k_blt.cpp")

    def struct(name):
        suffix = "} " + name + ";"
        end = header.index(suffix) + len(suffix)
        return header[header.rindex("typedef struct {", 0, end):end]

    prefixes = tuple("#define NPDISP_W2K_" + s for s in
                     ("HOSTCALL_", "BITBLT_", "CLIP_", "MAX_CLIP_RECTS"))
    constants = [line for line in (header + "\n" + internal).splitlines() if line.startswith(prefixes)]
    (tmp / "records.inc").write_text("\n".join([*constants, struct("NPDISP_W2K_RECT"),
                                                struct("NPDISP_W2K_HOSTCALL_BITBLT_REQUEST")]) + "\n")
    src = tmp / relative / "npdisp_w2k_blt.cpp"
    src.parent.mkdir(parents=True)
    src.write_text(before)
    if row:
        subprocess.run(["git", "apply", HERE / "rev108b7-npdisp-row.patch"], cwd=tmp, check=True)
        before = src.read_text()
    subprocess.run(["git", "apply", PATCH], cwd=tmp, check=True)
    if before == src.read_text() or "else if (useSnapshot)" not in src.read_text():
        raise SystemExit("Snapshot patch did not modify the staged dispatcher")
    for name, body in (("old", before), ("compact", src.read_text())):
        (tmp / f"{name}.inc").write_text(body[body.index("typedef struct {"):body.rindex("#endif")])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive", type=Path)
    p.add_argument("--sanitize", action="store_true")
    p.add_argument("--timing", action="store_true", help="also time fixed sparse and dense rectangles")
    args = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="np21w-regions-") as folder:
        for row in (False, True):
            tmp = Path(folder) / ("combined" if row else "original")
            tmp.mkdir()
            prepare(tmp, args.archive, row=row)
            print("With single-rectangle patch" if row else "Original", flush=True)
            flags = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"] if args.sanitize else []
            subprocess.run([os.getenv("CXX", "c++"), "-std=c++11", "-O2", "-Wall", "-Wextra", "-Werror",
                            *flags, "-I", tmp, HERE / "test-regions.cpp", "-o", tmp / "check"], check=True)
            subprocess.run([tmp / "check", *(["--timing"] if args.timing else [])], cwd=tmp, check=True)


if __name__ == "__main__":
    main()
