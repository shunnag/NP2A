#!/usr/bin/env python3
"""Apply the proposed device patch to the matching NP21/W source ZIP in a
temporary directory. Test the modified C paths with in-memory state I/O.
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
FILES = {
    "statsave.c": "a175aadc9d7a0894e676d8559756f42d65019bdd0c81bba134235d0c3b45696f",
    "statsave.tbl": "837fcdd665ce1b8c1cb1352d72dd21feed74b8df06af0185ccc00ffdeadc83cb",
    "io/pcidev.c": "19fa011af305611b515620844833567826a6a166350a377abb240c434bfbd2a2",
    "io/pcidev.h": "068722ca78910b0398808cd540312b8f51f92ebdfe8cffeedb0846fa00c46b4b",
    "wab/cirrus_vga.c": "caaaa16d30ea1ffb89ece90da649733572824167fc2379a29c94fd2f92e68f3f",
}


def extract(archive, tmp):
    beta = 7
    with zipfile.ZipFile(archive) as z:
        for name, digest in FILES.items():
            found = [e for e in z.infolist() if e.filename.partition("/")[2] == name]
            if len(found) != 1 or found[0].file_size > 512 * 1024:
                raise SystemExit(f"Check the NP21/W source archive for {name}")
            contents = z.read(found[0])
            actual = hashlib.sha256(contents).hexdigest()
            # Beta 8 adds a WHPX FPU refresh outside the serializer under test.
            if name == "statsave.c" and actual == "133cfccf3054c6ea33be4e05c92b19163e21564e6ce7d3ed402a8133c9bb278f":
                beta = 8
            elif actual != digest:
                raise SystemExit(f"Review changes to {name} before updating this test")
            target = tmp / name
            target.parent.mkdir(exist_ok=True)
            target.write_bytes(contents)
    return beta


def between(text, start, stop):
    begin = text.index(start)
    return text[begin:text.index(stop, begin)]


def compile_parts(tmp):
    def source(path):
        return (tmp / path).read_text(encoding="cp932")

    # Only the edited paths and their types, never the Windows GUI or a
    # binary in the archive. Keep the original array cursor macros.
    pci = source("io/pcidev.h")
    vga = source("wab/cirrus_vga.c")
    state = source("statsave.c")
    checks = (
        ("&pcidev,", source("statsave.tbl")), ("pcidev_bind();", state),
        ("pc98_cirrus_vga_load();", state), ("regwfn = &pcidev_cirrus_cfgreg_w", vga),
        ("regwfn = &pcidev_pcmc_cfgreg_w", source("io/pcidev.c").split("void pcidev_bind(void)")[1]),
    )
    if not all(mark in text for mark, text in checks):
        raise SystemExit("Review PCI rebinding")
    common = between(state, "/* Bind handlers from the local build", "\n}\n\n\n") + "\n}\n"
    # Include the conditional immediately above the first function.
    common = "#if defined(SUPPORT_PC9821) && defined(SUPPORT_PCI)\n" + common
    if "static int flagload_common" not in common:
        raise SystemExit("Review statsave.c")
    (tmp / "pci.inc").write_text(between(pci, "#define PCI_DEVICES_MAX", "#ifdef __cplusplus"))
    (tmp / "common.inc").write_text(common)
    (tmp / "cursor.inc").write_text(
        between(vga, "#define array_write", "/* load/save state */") +
        "static void save_cursor(Transfer *s, UINT8 *f) {\nint pos = 0;\n" +
        between(vga, "uint32_t_ cursor[2] =", "array_write(f, pos, &state_ver") +
        between(vga, "/* Before the first transfer", "array_write(f, pos, &s->cirrus_srccounter") +
        "assert(pos == 8);\n}\nstatic void load_cursor(Transfer *s, UINT8 *f) {\nint pos = 0;\n" +
        "uint32_t_ cursor[2];\n" +
        between(vga, "array_read(f, pos, cursor,", "array_read(f, pos, &s->cirrus_srccounter") +
        "assert(pos == 8);\n}\n")
    subprocess.run([os.getenv("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                    "-I", tmp, HERE / "test-state.c", "-o", tmp / "check"], cwd=tmp, check=True)
    subprocess.run([tmp / "check"], cwd=tmp, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("zip", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="np21w-") as folder:
        tmp = Path(folder).resolve()
        extract(args.zip, tmp)
        patch = HERE / "rev108b7-device-state.patch"
        for flags in (["--check"], []):
            subprocess.run(["git", "apply", "--whitespace=nowarn", *flags, patch], cwd=tmp, check=True)
        compile_parts(tmp)


if __name__ == "__main__":
    main()
