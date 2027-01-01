#!/usr/bin/env python3
"""Check the RF changes in NP21/W's original and patched beta 8 dispatchers.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
from pathlib import Path
import re
import runpy
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
PATCH = "rev108b8-ia32-resume.patch"
UNITS = {
    "exception.c": ("exception",),
    "instructions/system_inst.c": ("MOV_DdRd", "MOV_RdDd"),
    "cpu.c": ("exec_1step", "cpu_debug_data_reset", "cpu_debug_data_check",
              "exec_debugstep", "exec_allstep"),
}


def functions(root):
    for path, names in UNITS.items():
        source = (root / path).read_bytes().decode("cp932")
        for name in names:
            body, = re.findall(r"^" + name + r"\([^\n]*\)\n\{\n.*?^\}", source, re.M | re.S)
            debug = name.startswith("cpu_debug_data_")
            if debug:
                yield "#if defined(SUPPORT_CPU_DEBUGREG)"
            yield "void\n" + body
            if debug:
                yield "#endif"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if runpy.run_path(str(HERE / "test-win-objects.py"))["revision"](args.archive) != 8:
        parser.error("this patch is for beta 8")
    with tempfile.TemporaryDirectory(prefix="np21w-rf-") as tmp:
        root = Path(tmp).resolve()
        cpu = root / "i386c/ia32"
        with zipfile.ZipFile(args.archive) as archive:
            for path in UNITS:
                member, = (p for p in archive.namelist() if p.partition("/")[2] == "i386c/ia32/" + path)
                (cpu / path).parent.mkdir(parents=True, exist_ok=True)
                (cpu / path).write_bytes(archive.read(member))
        subprocess.run(["git", "init", "-q"], cwd=root, check=True)
        for before in (True, False):
            if not before:
                subprocess.run(["git", "apply", "--whitespace=nowarn", HERE / PATCH], cwd=root, check=True)
            (root / "functions.inc").write_text("\n".join(functions(cpu)) + "\n", encoding="utf-8")
            for debug in (False, True):
                flags = ["-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-Wno-implicit-fallthrough"]
                if before:
                    flags += ["-DBEFORE"]
                if debug:
                    flags += ["-DSUPPORT_CPU_DEBUGREG"]
                if args.sanitize:
                    flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
                subprocess.run(["cc", *flags, "-I", root, HERE / "test-resume.c", "-o", root / "resume"],
                               cwd=root, check=True)
                subprocess.run([root / "resume"], cwd=root, check=True)


if __name__ == "__main__":
    main()
