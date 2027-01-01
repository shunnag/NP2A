#!/usr/bin/env python3
"""Check the native V30 flag boundary in the NP2 x64 C interpreter.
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
PATCH = "rev108b8-v30-flags.patch"
SOURCES = (*NP2["SOURCES"], "i286c/i286c.c")


def handlers(root):
    main, nec, interrupts = ((root / name).read_text() for name in SOURCES)
    macros = (root / "i286c/i286c.mcr").read_text()
    # Verify that all three tables reach the functions under test.
    common = {0x9c: "_pushf", 0x9d: "_popf", 0x9e: "_sahf", 0x9f: "_lahf", 0xcf: "_iret"}
    NP2["check_tables"](main, nec, common, [(0x9c, "v30_pushf"), (0x9d, "v30_popf")])
    parts = [macros[macros.index("#define I286_FLAGS8"):macros.index("#define\tSTRING_DIR")]]
    if "#define REAL_V30FLAG" in nec:
        start = nec.index("#define REAL_V30FLAG")
        parts.append(nec[start:nec.index("\n\n", start)])
    function = NP2["function"]
    parts.extend(function(main, "I286FN " + op + "(") for op in common.values())
    parts.extend(function(nec, "I286FN v30_" + op + "(") for op in ("pushf", "popf"))
    parts.extend(function(interrupts, "void CPUCALL i286c_" + op + "(") for op in ("intnum", "interrupt"))
    return "\n\n".join(parts)


def check(root, patched):
    source = (HERE / "test-v30-flags.c").read_text()
    test = root / "v30-test.c"
    test.write_text(source.replace("/* HANDLERS */", handlers(root)))
    exe = root / "v30-test"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-DPATCHED=" + str(int(patched)), test, "-o", exe], check=True)
    subprocess.run([exe], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--bin", type=Path, help="also compile the three NP2 x64 sources with LLVM-MinGW")
    args = parser.parse_args()
    if TOOLS["revision"](args.archive) != 8:
        parser.error("This patch depends on the rev108 beta 8 flag helpers")
    with tempfile.TemporaryDirectory(prefix="np2-v30-") as tmp:
        before, after = Path(tmp) / "before", Path(tmp) / "after"
        for tree, patched in [(before, False), (after, True)]:
            TOOLS["stage"](args.archive, tree, patched, [PATCH])
            check(tree, patched)
        if args.bin:
            NP2["compare_objects"](before, after, args.bin.resolve(), SOURCES)


if __name__ == "__main__":
    main()
