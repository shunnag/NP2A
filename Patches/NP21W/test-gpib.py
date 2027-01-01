#!/usr/bin/env python3
"""Compare GP-IB ROM file lifetime in the original and patched reset function.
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
PATCH = HERE / "rev108b7-gpib-reset.patch"
WIN = runpy.run_path(str(HERE / "test-win-objects.py"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    print(f"NP21/W rev108 beta {WIN['revision'](args.archive)}", flush=True)
    with tempfile.TemporaryDirectory(prefix="np21w-gpib-") as tmp:
        root = Path(tmp).resolve()
        device = root / "cbus/gpibio.c"
        device.parent.mkdir()
        with zipfile.ZipFile(args.archive) as archive:
            source, = (n for n in archive.namelist() if n.partition("/")[2] == "cbus/gpibio.c")
            device.write_bytes(archive.read(source))
        subprocess.run(["git", "init", "-q"], cwd=root, check=True)
        for fixed in (0, 1):
            if fixed:
                subprocess.run(["git", "apply", PATCH], cwd=root, check=True)
            text = device.read_text(encoding="cp932")
            body = text[text.index("void gpibio_reset("):text.index("void gpibio_bind(")]
            (root / "reset.inc").write_text(body, encoding="utf-8")
            subprocess.run([os.getenv("CC", "clang"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=address,undefined", "-fno-sanitize-recover=all", f"-DFIXED={fixed}",
                            "-I", root, HERE / "test-gpib.c", "-o", root / "test"], cwd=root, check=True)
            subprocess.run([root / "test"], cwd=root, check=True)


if __name__ == "__main__":
    main()
