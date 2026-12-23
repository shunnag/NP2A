#!/usr/bin/env python3
"""Compare PCI config mechanism 1 with BIOS reads and writes on rev108 beta 7.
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
#include <string.h>
#include <stdio.h>
typedef unsigned UINT;
typedef uint8_t UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef char OEMCHAR;
typedef struct Config NP2CFG;
#define SUPPORT_PC9821
#define SUPPORT_PCI
#define IOOUTCALL
#define C_FLAG 1
#include "io/pcidev.h"
static _PCIDEV pcidev;
static unsigned CPU_RAM_D000;
static UINT8 CPU_AH, CPU_AL, CPU_BH, CPU_BL, CPU_FLAGL;
static UINT16 CPU_DI;
static union { UINT32 d; UINT16 w; UINT8 b; } cx;
#define CPU_ECX cx.d
#define CPU_CX cx.w
#define CPU_CL cx.b
@MACROS@
@D000@
@PORTS@
@STATUS@
static void bios(UINT8 op) {
    int devnum, funcnum;
    CPU_AL = op;
    switch (CPU_AL & 0x7f) {
        @CASES@
    }
}

static unsigned notices, correct;
static void notice(UINT32 dev, UINT8 fn, UINT8 off, UINT8 bytes, UINT32 value)
{
    (void)value;
    ++notices;
    if (dev == 12 && !fn && bytes == 1u << correct && off == (bytes == 1 ? 0x41 : 0x40))
        ++correct;
}

int main(void)
{
    pcidev.enable = 1;
    PCIDEVICE p = pcidev.devices + 12;
    p->enable = 1;
    p->header.vendorID = 0x121a;
    p->header.deviceID = 2;
    p->regwfn = notice;
    unsigned ports = 0, service = 0, writes = 0, masked = 0;
    for (unsigned fn = 0; fn < 8; ++fn) {
        pcidev_w32(0xcf8, 0x80006000u | (fn << 8));
        if (pcidev_r32(0xcfc) == 0x0002121a && pcidev_r16_0xcfc(0xcfc) == 0x121a &&
            pcidev_r8_0xcfc(0xcfc) == 0x1a) ++ports;
        CPU_BL = 96 + fn;
        CPU_DI = 0;
        CPU_ECX = 0;
        bios(0x0a);
        service += CPU_ECX == 0x0002121a;
        if (!fn) continue;
        pcidev_w32(0xcf8, 0x80006040u | (fn << 8));
        pcidev_w32(0xcfc, 0);
        pcidev_w16_0xcfc(0xcfc, 0);
        pcidev_w8_0xcfc(0xcfc, 0);
        CPU_DI = 0x40;
        bios(0x0d);
        writes += CPU_AH == 0x86 && (CPU_FLAGL & C_FLAG);
    }
    unsigned stray = notices;
    notices = correct = 0;
    CPU_BL = 96;
    p->cfgreg8[0x41] = 0x40;
    p->cfgreg8rom[0x41] = 0xf0;
    for (unsigned i = 0; i < 3; ++i) {
        CPU_DI = i ? 0x40 : 0x41;
        CPU_ECX = 0xffffffff;
        bios(0x0b + i);
        CPU_ECX = 0;
        bios(0x08 + i);
        masked += !CPU_AH && !(CPU_FLAGL & C_FLAG) &&
                  CPU_ECX == (i == 0 ? 0x4f : i == 1 ? 0x4fff : 0xffff4fff);
    }
    unsigned latch = pcidev.reg32_caddr == 0x80006740u;
    pcidev_w32(0xcf8, 0x80006003u);
    unsigned aligned = pcidev_r8_0xcfc(0xcfd) == 0x12;
    // Use a fully contained misaligned word to test the unpatched source too.
    CPU_DI = 0x41;
    bios(0x09);
    unsigned invalid = CPU_AH == 0x87 && (CPU_FLAGL & C_FLAG);
    pcidev_w32(0xcf8, 0x80000164u);
    pcidev_w8_0xcfc(0xcfc, 0x80);
    printf("%u %u %u %u %u %u %u %u %u %u\n", ports, service, stray, writes, masked,
           correct, latch, aligned, invalid, CPU_RAM_D000);
    return 0;
}
"""


def run(folder, source):
    def read(name):
        return (source / name).read_text(encoding="cp932")
    def section(text, start, end):
        first = text.index(start)
        return text[first:text.index(end, first)]
    bus, bios = read("io/pcidev.c"), read("bios/bios1a.c")
    status = bios.index("PCIBIOS_STATUS_SUCCESSFUL")
    test = TEST.replace("@MACROS@", section(bus, "#define GETCFGREG_B", "int pcidev_pcmc_deviceid"))
    test = test.replace("@D000@", section(bus, "static void setRAM_D000", "void pcidev_pcmc_cfgreg_w"))
    test = test.replace("@PORTS@", section(bus, "void IOOUTCALL pcidev_w8_0xcfc", "static void IOOUTCALL pci_o063c"))
    test = test.replace("@STATUS@", bios[bios.rindex("enum", 0, status):bios.index("};", status)+2])
    test = test.replace("@CASES@", section(bios[bios.index("void bios0x1a_pci_part"):], "case 0x08:", "case 0x0E:"))
    (folder / "io/pcidev.h").write_text(read("io/pcidev.h"), encoding="utf-8")
    exe = folder / "pci"
    subprocess.run(["clang", "-std=c11", "-O2", "-Wall", "-Werror", "-Wno-unused-variable",
                    "-Wno-unused-but-set-variable", "-x", "c", "-", "-o", exe],
                   cwd=folder, text=True, input=test, check=True)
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
        raw = folder / "raw"
        with zipfile.ZipFile(args.archive) as z:
            for name in ("io/pcidev.h", "io/pcidev.c", "bios/bios1a.c"):
                target = raw / name
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(z.read(next(s for s in z.namelist() if s.endswith("/" + name))))
        old = run(folder, raw)
        subprocess.run(["git", "apply", HERE / "rev108b7-pci-function.patch"], cwd=raw, check=True)
        new = run(folder, raw)
        print("port/BIOS hits, stray calls, rejected writes, masks, notices, latch, lanes, error, D000")
        print(old, "->", new)
        if old != (8, 8, 21, 0, 0, 0, 1, 0, 0, 0xf000) or new != (1, 1, 0, 7, 3, 3, 1, 1, 1, 0):
            raise SystemExit("Review PCI configuration behaviour")


if __name__ == "__main__":
    main()
