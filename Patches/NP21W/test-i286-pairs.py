#!/usr/bin/env python3
"""Check signed limits, segment wrap and restart addresses on NP2 x64.
Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
"""
import argparse
from pathlib import Path
import runpy
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
NP2 = runpy.run_path(str(HERE / "test-i286-lock.py"))
TOOLS = NP2["TOOLS"]
PATCH = "rev108b7-i286-pairs.patch"
SOURCES = ("i286c/i286c_mn.c",)


def handlers(root, patched):
    main, nec = ((root / name).read_text() for name in NP2["SOURCES"])
    common = {0x62: "_bound", 0xc4: "_les_r16_ea", 0xc5: "_lds_r16_ea"}
    NP2["check_tables"](main, nec, common, [])
    names = ["I286FN " + name + "(" for name in common.values()]
    if patched:
        names[:0] = ["static int i286_operand_pair(", "static int i286_far_load("]
    return "\n\n".join(NP2["function"](main, name) for name in names)


def check(root, patched):
    source = (HERE / "test-i286-pairs.c").read_text()
    test = root / "pairs-test.c"
    test.write_text(source.replace("/* HANDLERS */", handlers(root, patched)))
    exe = root / "pairs-test"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-DPATCHED=" + str(int(patched)), test, "-o", exe], check=True)
    subprocess.run([exe], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--bin", type=Path, help="also compile the NP2 x64 interpreter with LLVM-MinGW")
    args = parser.parse_args()
    TOOLS["revision"](args.archive)
    with tempfile.TemporaryDirectory(prefix="np2-pairs-") as tmp:
        before, after = Path(tmp) / "before", Path(tmp) / "after"
        for tree, patched in [(before, False), (after, True)]:
            TOOLS["stage"](args.archive, tree, patched, [PATCH])
            check(tree, patched)
        if args.bin:
            NP2["compare_objects"](before, after, args.bin.resolve(), SOURCES)


if __name__ == "__main__":
    main()
