#!/usr/bin/env python3
"""Compare NP21/W beta 8's geometric rectangles against Windows 2000 DIBs.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import os
from pathlib import Path
import runpy
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
OBJECTS = runpy.run_path(str(HERE / "test-win-objects.py"))


def extract(root, archive, patched):
    OBJECTS["stage"](archive, root, patched, patches=["rev108b8-npdisp-geometric.patch"])
    src = root / "wab/npdisp2k"
    header = (src / "npdisp_w2k.h").read_text()
    output = (src / "npdisp_w2k_output.cpp").read_text()

    def part(start, end):
        i = output.index(start)
        return output[i:output.index(end, i)]

    def record(name):
        suffix = "} NPDISP_W2K_" + name + ";"
        i = header.index(suffix) + len(suffix)
        return header[header.rindex("typedef struct {", 0, i):i]

    # Keep the actual geometry, clip and span walkers. The sink checks
    # that no stroke and fill ever touch the same destination pixel.
    return "\n".join([
        *(s for s in header.splitlines() if s.startswith("#define NPDISP_W2K_OUTPUT_")),
        *(s for s in output.splitlines() if s.startswith("#define NPDISP_W2K_R2_COPYPEN")),
        record("RECT"), record("RECTFX"), record("HOSTCALL_OUTPUT_REQUEST"),
        part("static int npdisp_w2k_outputIntersect(", "static int npdisp_w2k_outputClipTranslated("),
        part("static void npdisp_w2k_outputSpan(", "static void npdisp_w2k_outputVertical("),
        part("static bool npdisp_w2k_outputGeometricRect(", "static void npdisp_w2k_outputStrokePaths("),
    ])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive", type=Path)
    args = p.parse_args()
    if OBJECTS["revision"](args.archive) != 8:
        p.error("the geometric rectangle bit was added in rev108 beta 8")
    with tempfile.TemporaryDirectory(prefix="np21w-output-") as tmp:
        root = Path(tmp).resolve()
        for index, name in enumerate(("original", "patched")):
            (root / (name + ".inc")).write_text(extract(root / name, args.archive, index))
        exe = root / "test"
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-I", root,
                        HERE / "test-geometric.cpp", "-o", exe], check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    main()
