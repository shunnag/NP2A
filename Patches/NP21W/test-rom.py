#!/usr/bin/env python3
"""Exercise NP21/W fixed-length ROM reads on synthetic inputs only.
Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
"""
import argparse
import os
from pathlib import Path
import runpy
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
PATCH = HERE / "rev108b7-rom-complete.patch"
WIN = runpy.run_path(str(HERE / "test-win-objects.py"))
SOURCES = ("bios/bios.c", "cbus/ideio.c", "cbus/idebios.res", "sound/soundrom.c")


def readers(root):
    # Keep the originals' read, fallback and close paths. Omit subsequent
    # BIOS relocation, disk geometry detection and unrelated board setup.
    def extract(file, first, after):
        text = (root / file).read_text(encoding="cp932")
        start = text.index(first)
        return text[start:text.index(after, start)]

    bios = extract(SOURCES[0], "\tbiosrom = FALSE;", "\n\tif (biosrom) {")
    ide = extract(SOURCES[1], "\t\t\tif (fh != FILEH_INVALID) {\n\t\t\t\t// IDE BIOS",
                  "\n\t\t}\n\t}\n\n\t(void)pConfig;")
    sound = extract(SOURCES[3], "static BRESULT loadsoundrom(", "\n#if defined(SUPPORT_EMU_SOUNDBIOS)")
    for name, text in (("system", bios), ("ide", ide), ("sound", sound)):
        if text.count("file_read(") != 1:
            raise SystemExit(f"Review {name} source selection")
        (root / (name + ".inc")).write_text(text, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    args = parser.parse_args()
    print(f"NP21/W rev108 beta {WIN['revision'](args.archive)}", flush=True)
    with tempfile.TemporaryDirectory(prefix="np21w-rom-") as tmp:
        root = Path(tmp).resolve()
        with zipfile.ZipFile(args.archive) as archive:
            for name in SOURCES:
                member, = (n for n in archive.namelist() if n.partition("/")[2] == name)
                file = root / name
                file.parent.mkdir(exist_ok=True)
                raw = archive.read(member)
                if name.endswith(".res"):
                    raw = raw.decode("cp932").encode()
                file.write_bytes(raw)
        subprocess.run(["git", "init", "-q"], cwd=root, check=True)
        for fixed in (0, 1):
            if fixed:
                subprocess.run(["git", "apply", PATCH], cwd=root, check=True)
            readers(root)
            subprocess.run([os.getenv("CC", "clang"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                            "-fsanitize=address,undefined", "-fno-sanitize-recover=all", f"-DFIXED={fixed}",
                            "-I", root, HERE / "test-rom.c", "-o", root / "test"], cwd=root, check=True)
            subprocess.run([root / "test"], cwd=root, check=True)
        subprocess.run(["git", "apply", "-R", "--check", PATCH], cwd=root, check=True)


if __name__ == "__main__":
    main()
