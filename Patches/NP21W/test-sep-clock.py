#!/usr/bin/env python3
"""Check the cycle debit in the original NP21/W SYSENTER/SYSEXIT handlers.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import os
from pathlib import Path
import runpy
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
PATCH = HERE / "rev108b7-sep-clock.patch"
FILES = ("ia32.c", "ia32.mcr", "segments.c", "segments.h", "instructions/system_inst.c")


def extract(root):
    code, macros, seg, desc, inst = [(root / name).read_text(encoding="latin1") for name in FILES]

    def body(text, name):
        first = text.index("void CPUCALL\n" + name + "(")
        return text[first:text.index("\n}", first) + 2]

    # Take the dispatcher's actual cycle macro, descriptor layout, privilege
    # and segment loaders. EFLAGS bookkeeping does not touch the clock.
    for name in ("modify_eflags", "set_eflags"):
        assert "CPU_WORKCLOCK" not in body(code, name) and "CPU_REMCLOCK" not in body(code, name)
    return "\n".join([
        macros[macros.index("#define\tCPU_WORKCLOCK("):macros.index("#define\tCPU_HALT(")],
        desc[desc.index("typedef struct {"):desc.index("} descriptor_t;") + len("} descriptor_t;")],
        "static descriptor_t CPU_CS_DESC, CPU_SS_DESC;",
        body(code, "set_cpl"), body(seg, "load_cs"), body(seg, "load_ss"),
        inst[inst.index("static void CPUCALL\nsysenter_load_segments("):],
    ])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    beta = runpy.run_path(str(HERE / "test-win-objects.py"))["revision"](args.archive)
    with tempfile.TemporaryDirectory(prefix="np21w-sep-") as folder:
        root = Path(folder).resolve()
        cpu = root / "i386c/ia32"
        with zipfile.ZipFile(args.archive) as archive:
            for name in FILES:
                member, = (p for p in archive.namelist() if p.partition("/")[2] == "i386c/ia32/" + name)
                (cpu / name).parent.mkdir(parents=True, exist_ok=True)
                (cpu / name).write_bytes(archive.read(member))
        subprocess.run(["git", "init", "-q"], check=True, cwd=root)
        print(f"NP21/W rev108 beta {beta}", flush=True)
        for fixed in (0, 1):
            if fixed:
                subprocess.run(["git", "apply", PATCH], check=True, cwd=root)
            (root / "sep.inc").write_text(extract(cpu), encoding="latin1")
            subprocess.run([os.getenv("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                            "-I", root, f"-DFIXED={fixed}", "-fsanitize=address,undefined",
                            "-fno-sanitize-recover=all", HERE / "test-sep-clock.c", "-o", root / "test"],
                           check=True, cwd=root)
            subprocess.run([root / "test"], check=True, cwd=root)


if __name__ == "__main__":
    main()
