#!/usr/bin/env python3
"""Run the original NP21/W ellipse dispatcher with and without host ellipses.
Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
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
    OBJECTS["stage"](archive, root, patched, patches=["rev108b7-npdisp-ellipse.patch"])
    src = root / "wab/npdisp2k"
    header = (src / "npdisp_w2k.h").read_text()
    output = (src / "npdisp_w2k_output.cpp").read_text()

    def record(name):
        end = "} NPDISP_W2K_" + name + ";"
        i = header.index(end) + len(end)
        return header[header.rindex("typedef struct {", 0, i):i]

    # Use the real clip walker, solid row stores and ellipse dispatch.
    # The test supplies already decoded brush and clipping records.
    def routine(suffix):
        name = "npdisp_w2k_output" + suffix + "("
        start = output.rindex("\nstatic ", 0, output.index(name)) + 1
        return output[start:output.index("\n}", start)+2]

    span = output.index("static void npdisp_w2k_outputSpan(")
    first = output.index("#ifndef NPDISP_W2K_ENABLE_HOST_ELLIPSE" if patched else
                         "static UINT64 npdisp_w2k_outputSolidSpanFast(")
    last = output.index("\n}", output.index("static bool npdisp_w2k_outputEllipse(")) + 2
    if patched:
        last = output.index("#endif", last) + len("#endif")
    branch = output.index("if ((request.pathFlags & NPDISP_W2K_OUTPUT_PATH_ELLIPSE)")
    rect = output.index("else if (request.pathFlags & NPDISP_W2K_OUTPUT_PATH_RECT)", branch)
    return "\n".join([
        *(s for s in header.splitlines() if s.startswith(("#define NPDISP_W2K_OUTPUT_",
                                                          "#define NPDISP_W2K_HOSTCALL_"))),
        *(s for s in output.splitlines() if s.startswith("#define NPDISP_W2K_R2_")),
        *(routine(name) for name in ("PixelMask", "EvalRop2", "ReadPixel", "WritePixel", "SpanRaw")),
        record("RECT"), record("RECTFX"), record("HOSTCALL_OUTPUT_REQUEST"),
        "[[maybe_unused]] " + output[span:output.index("\n}", span)+2], output[first:last],
        "static UINT32 dispatch(const NPDISP_W2K_HOSTCALL_OUTPUT_REQUEST &request,",
        "    const std::vector<NPDISP_W2K_RECT> &clipRects,",
        "    const NPDISP_W2K_OUTPUT_BRUSH &strokeBrush, const NPDISP_W2K_OUTPUT_BRUSH &fillBrush,",
        "    NPDISP_W2K_OUTPUT_DIRTY &dirty) {",
        "    (void)clipRects; (void)strokeBrush; (void)fillBrush; (void)dirty;",
        output[branch:rect],
        "    return NPDISP_W2K_HOSTCALL_OK;", "}",
    ])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive", type=Path)
    p.add_argument("--sanitize", action="store_true")
    args = p.parse_args()
    OBJECTS["revision"](args.archive)
    with tempfile.TemporaryDirectory(prefix="np21w-ellipse-") as td:
        tmp = Path(td)
        for key in ("original", "patched"):
            code = extract(tmp / key, args.archive, key == "patched")
            (tmp / (key + ".inc")).write_text(code, encoding="utf-8")
        exe = tmp / "ellipse"
        flags = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"] if args.sanitize else []
        subprocess.run([os.environ.get("CXX", "clang++"), "-std=c++17", "-O2", "-Wall", "-Wextra",
                        "-Werror", *flags, "-I", tmp, HERE / "test-ellipse.cpp", "-o", exe], check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    main()
