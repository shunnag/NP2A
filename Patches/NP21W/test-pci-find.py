#!/usr/bin/env python3
"""Run the original and patched Find PCI Device cases from the NP21/W archive.
Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
"""
from pathlib import Path
import argparse
import hashlib
import runpy
import subprocess
import tempfile
import zipfile

HERE = Path(__file__).resolve().parent
ARCHIVE = runpy.run_path(str(HERE / "test-win-objects.py"))["ARCHIVE"]
TEST = r"""
#include <stdint.h>
#include <stdio.h>
#define PCI_DEVICES_MAX 32
#define C_FLAG 1
static struct { struct {
    int enable;
    struct { uint16_t vendorID, deviceID; } header;
} devices[PCI_DEVICES_MAX]; } pcidev;
static uint8_t CPU_AH, CPU_BH, CPU_BL, CPU_FLAGL;
static uint16_t CPU_DX, CPU_CX, CPU_SI;

@STATUS@

static void find(void)
{
    int i, idx;
    switch (2) {
@FIND@
    }
}
int main(void)
{
    for (unsigned i = 0; i < 32; i++) {
        pcidev.devices[i].enable = i == 5 || i == 8 || i == 13 || i == 28;
        pcidev.devices[i].header.vendorID = i == 8 ? 0x1234 : 0x121a;
        pcidev.devices[i].header.deviceID = i == 13 ? 3 : 2;
    }
    int failures = 0;
    for (int i = 0; i < 65536; ++i) {
        CPU_CX = 2; CPU_DX = 0x121a; CPU_SI = i;
        CPU_BH = CPU_BL = 0xff;
        CPU_FLAGL = i < 2 ? 0x43 : 0x42;
        find();
        if (CPU_SI != i || (i < 2 ?
            CPU_FLAGL != 0x42 || CPU_AH != 0 || CPU_BH || CPU_BL != ((i ? 28 : 5) << 3) :
            CPU_FLAGL != 0x43 || CPU_AH != 0x86)) failures++;
    }
    CPU_DX = 0xffff; CPU_SI = 0; CPU_FLAGL = 0x42; find();
    failures += CPU_FLAGL != 0x43 || CPU_AH != 0x83;
    printf("%d\n", failures);
    return 0;
}
"""


def run(folder, source):
    body = source.read_text(encoding="cp932")
    status = body.index("PCIBIOS_STATUS_SUCCESSFUL")
    start = body.index("case 0x02: // FIND PCI DEVICE", status)
    stop = body.index("case 0x03: // FIND PCI CLASS CODE", start)
    test = TEST.replace("@STATUS@", body[body.rindex("enum", 0, status):body.index("};", status)+2])
    test = test.replace("@FIND@", body[start:stop])
    exe = folder / "pci"
    subprocess.run(["clang", "-std=c11", "-O2", "-Wall", "-Werror", "-Wno-unused-variable",
                    "-x", "c", "-", "-o", exe], text=True, input=test, check=True)
    return int(subprocess.check_output([exe]))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("archive", type=Path)
    args = p.parse_args()
    if hashlib.sha256(args.archive.read_bytes()).hexdigest() != ARCHIVE:
        p.error("Expected the reviewed NP21/W rev108 beta 7 source ZIP")
    with tempfile.TemporaryDirectory() as path:
        folder = Path(path)
        source = folder / "bios/bios1a.c"
        source.parent.mkdir()
        with zipfile.ZipFile(args.archive) as z:
            source.write_bytes(z.read(next(s for s in z.namelist() if s.endswith("/bios/bios1a.c"))))
        old = run(folder, source)
        subprocess.run(["git", "apply", HERE / "rev108b7-pci-find.patch"], cwd=folder, check=True)
        new = run(folder, source)
        print(f"Find PCI Device, 65536 indices and vendor FFFFh: mismatches {old} -> {new}")
        if (old, new) != (65536, 0):
            raise SystemExit("Check the PCI search change")


if __name__ == "__main__":
    main()
