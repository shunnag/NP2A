#!/usr/bin/env python3
"""Run the NP21/W PIT deadline and timestamp code before and after the proposal.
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
SYSTEM = "i386c/ia32/instructions/system_inst.c"


def between(text, start, end):
    first = text.index(start)
    return text[first:text.index(end, first + len(start))]


def check(tmp, fixed):
    # Use the actual credit/debit statements and the complete event and
    # RDTSC functions. Stub only board I/O and the outer dispatch loop.
    dispatch = (tmp / "pccore.c").read_text(encoding="latin1")
    system = (tmp / SYSTEM).read_text(encoding="latin1")
    events = (tmp / "nevent.c").read_text(encoding="latin1")
    loop = dispatch.split("void pccore_exec(BOOL draw) {", 1)[1]
    start = loop.index("while(pcstat.screendispflag)")
    init = between(loop[start:], "#if defined(USE_TSC)", "\n#endif")
    reset = between(loop, "CPU_SHUT();", "\n\t\t}")
    finish = between(loop, "CPU_MSR_TSC = CPU_MSR_TSC -", "\n#endif")
    helpers = (between(dispatch, "static UINT64 tsc_credit;", "\n#endif") if fixed else
               between(loop, "static UINT32 baseclk", ";") + ";")
    (tmp / "dispatch.inc").write_bytes(("\n".join([
        helpers, "static void enter(void) {", init, "#endif", "}",
        "static void reset(void) {", reset, "}",
        "static void leave(void) {", finish, "}",
        between(events, "void nevent_set(", "\n}") + "\n}",
        between(system, "void\nRDTSC(void)", "\n}") + "\n}",
    ]) + "\n").encode("latin1"))
    test = tmp / ("after" if fixed else "before")
    subprocess.run([os.getenv("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-I", tmp, "-DFIXED=" + str(int(fixed)), "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", HERE / "test-pit-tsc.c", "-o", test], check=True)
    for constant in ("0", "1"):
        subprocess.run([test, constant], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    if hashlib.sha256(args.archive.read_bytes()).hexdigest() != ARCHIVE:
        raise SystemExit("Expected the NP21/W rev108 beta 7 source zip")
    with tempfile.TemporaryDirectory(prefix="np21w-pit-") as folder:
        tmp = Path(folder).resolve()
        with zipfile.ZipFile(args.archive) as z:
            for path in ("pccore.c", "pccore.h", "nevent.c", SYSTEM):
                out = tmp / path
                out.parent.mkdir(parents=True, exist_ok=True)
                out.write_bytes(z.read("np21w-src-rev108-scanlines-v2/" + path))
        check(tmp, False)
        patch = HERE / "rev108b7-pit-tsc.patch"
        subprocess.run(["git", "apply", "--whitespace=nowarn", patch], cwd=tmp, check=True)
        check(tmp, True)
        subprocess.run(["git", "apply", "--reverse", "--whitespace=nowarn", patch], cwd=tmp, check=True)


if __name__ == "__main__":
    main()
