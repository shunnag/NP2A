#!/usr/bin/env python3
"""Confirm that the Type 00h fields stop before the device registers.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
import argparse
import hashlib
from pathlib import Path
import runpy
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ARCHIVE = runpy.run_path(str(HERE / "test-win-objects.py"))["ARCHIVE"]
TEST = r"""
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
typedef unsigned UINT;
typedef uint8_t UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef char OEMCHAR;
typedef struct Config NP2CFG;
#define SUPPORT_PC9821
#define SUPPORT_PCI
#define IOOUTCALL
#include "io/pcidev.h"
int main(void)
{
    _PCIDEVICE card = {0};
    uint32_t init = 0xd0800801, check;
    memcpy(card.cfgreg8 + 0x40, &init, 4);
    card.header.capsptr = 0x90;
    card.header.interruptline = 0xff;
    card.header.interruptpin = 2;
    card.header.min_gnt = 3;
    card.header.max_lat = 4;
    memcpy(&check, card.cfgreg8 + 0x40, 4);
    printf("%zu %zu %zu %zu %zu %u %u\n", sizeof(_PCICSH), sizeof(card.header.capsptr),
           offsetof(_PCICSH, capsptr), offsetof(_PCICSH, interruptline), offsetof(_PCICSH, interruptpin),
           !memcmp(card.cfgreg8 + 0x3c, "\xff\x02\x03\x04", 4), init == check);
    return 0;
}
"""


def run(folder, path):
    target = folder / "io/pcidev.h"
    target.write_text(path.read_text(encoding="cp932"), encoding="utf-8")
    exe = folder / "pci"
    subprocess.run(["clang", "-std=c11", "-O2", "-Wall", "-Werror", "-x", "c", "-", "-o", exe],
                   cwd=folder, text=True, input=TEST, check=True)
    return tuple(map(int, subprocess.check_output([exe]).split()))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive", type=Path)
    args = p.parse_args()
    if hashlib.sha256(args.archive.read_bytes()).hexdigest() != ARCHIVE:
        p.error("Expected the rev108 beta 7 source ZIP")
    with tempfile.TemporaryDirectory() as path:
        folder = Path(path)
        (folder / "io").mkdir()
        source = folder / "raw/io/pcidev.h"
        source.parent.mkdir(parents=True)
        with zipfile.ZipFile(args.archive) as z:
            source.write_bytes(z.read(next(s for s in z.namelist() if s.endswith("/io/pcidev.h"))))
        old = run(folder, source)
        subprocess.run(["git", "apply", HERE / "rev108b7-pci-header.patch"], cwd=folder / "raw", check=True)
        new = run(folder, source)
        print("Type 00h size, cap size/offset, line, pin, IRQ bytes, private register preserved")
        print(old, "->", new)
        if old != (68, 2, 52, 64, 65, 0, 0) or new != (64, 1, 52, 60, 61, 1, 1):
            raise SystemExit("Review the Type 00h layout")


if __name__ == "__main__":
    main()
