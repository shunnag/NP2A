#!/usr/bin/env python3
"""Compare the single-rectangle patch to NP21/W's own screen snapshot.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
SOURCE = "wab/npdisp2k/npdisp_w2k_blt.cpp"
SHA256 = {"4aa6a82f50374edc5f34cbfbeb5393e1e26b4210b6166a59343262cafa1fec95",
          "631f73f46d8f2c14eb48a11200fd6fd07f84a7763426b24df55c250dfd82422d"}


def section(source, start, end):
    first = source.index("static " + start)
    return source[first:source.index("static " + end, first)]


def check(directory, args):
    target = directory / SOURCE
    target.parent.mkdir(parents=True)
    with zipfile.ZipFile(args.archive) as archive:
        entry, = (n for n in archive.namelist() if n.endswith("/" + SOURCE))
        data = archive.read(entry)
        if hashlib.sha256(data).hexdigest() not in SHA256:
            raise SystemExit("Review NP21/W's BitBlt implementation before testing another revision")
        target.write_bytes(data)
    for flags in (["--check"], []):
        subprocess.run(["git", "apply", *flags, HERE / "rev108b7-npdisp-row.patch"], cwd=directory, check=True)
    # Only substitute the host window, Win32 typedefs and device dimensions.
    # Both paths use NP21/W's own ROP decoder and per-depth pixel functions.
    old = data.decode("latin1")
    new = target.read_bytes().decode("latin1")
    functions = (
        section(old, "int npdisp_w2k_bltRopInfo", "int npdisp_w2k_bltIntersect"),
        section(old, "UINT32 npdisp_w2k_bltEvalRop", "UINT32 npdisp_w2k_bltReadPixel"),
        section(old, "void npdisp_w2k_bltCopyScreenRect", "UINT64 npdisp_w2k_bltWorkPixels"),
        section(new, "void npdisp_w2k_bltScreenRect", "int npdisp_w2k_bltSnapshotScreen"),
    )
    (directory / "blit.inc").write_text("\n".join(functions))
    flags = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"] if args.sanitize else []
    subprocess.run([os.getenv("CXX", "c++"), "-std=c++11", "-O2", "-Wall", "-Wextra", "-Werror",
                    *flags, "-I", directory, HERE / "test-npdisp.cpp", "-o", directory / "check"],
                   cwd=directory, check=True)
    subprocess.run([directory / "check"], cwd=directory, check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path, help="official rev108 beta 7 or 8 source ZIP")
    parser.add_argument("--sanitize", action="store_true")
    with tempfile.TemporaryDirectory(prefix="np21w-nd2-") as work:
        check(Path(work).resolve(), parser.parse_args())
