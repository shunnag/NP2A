/* Only appended to the temporary IA-32 translation unit.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(CPUCORE_IA32)
#include <stdio.h>
#include <bios/bios.h>
#include <stddef.h>

/* PCI Type 00h. Do not let interrupt setup modify register 40h. */
_Static_assert(sizeof(_PCICSH) == 0x40 && sizeof(((_PCICSH *)0)->capsptr) == 1 &&
               offsetof(_PCICSH, capsptr) == 0x34 && offsetof(_PCICSH, interruptline) == 0x3c &&
               offsetof(_PCICSH, interruptpin) == 0x3d && offsetof(_PCICSH, max_lat) == 0x3f,
               "PCI configuration registers must match the bus layout");

static UINT32 pci_writes, pci_target;

static void pci_notice(UINT32 dev, UINT8 fn, UINT8 off, UINT8 bytes, UINT32 data)
{
    (void)data;
    ++pci_writes;
    pci_target = (dev << 24) | (fn << 16) | (off << 8) | bytes;
}

/* Unimplemented functions must not answer, even when a driver ignores the
   multifunction bit. Exercise all three widths on the bus and via BIOS. */
static int check_pci_config(void)
{
    const UINT32 cf8 = pcidev.reg32_caddr, di = CPU_EDI;
    PCIDEVICE p = &pcidev.devices[5];
    int ok = 1;
    p->regwfn = pci_notice;
    p->cfgreg8[0x41] = 0x40;
    p->cfgreg8rom[0x41] = 0xf0;
    pci_writes = 0;
    for (unsigned fn = 1; fn < 8; ++fn) {
        pcidev_w32(0xcf8, 0x80002800u | (fn << 8));
        ok &= pcidev_r32(0xcfc) == 0xffffffff && pcidev_r16_0xcfc(0xcfc) == 0xffff &&
              pcidev_r8_0xcfc(0xcfc) == 0xff;
        pcidev_w32(0xcfc, 0);
        pcidev_w16_0xcfc(0xcfc, 0);
        pcidev_w8_0xcfc(0xcfc, 0);
        CPU_AX = 0xb10a; CPU_BX = 40 | fn; CPU_DI = 0;
        bios0x1a_pci_part(1);
        ok &= CPU_ECX == 0xffffffff;
        CPU_AX = 0xb10d; CPU_ECX = 0;
        bios0x1a_pci_part(0);
        ok &= CPU_AH == 0x86 && (CPU_FLAGL & C_FLAG);
    }
    ok &= !pci_writes && p->header.vendorID == 0x121a && p->header.deviceID == 2;
    for (unsigned i = 0; i < 3; ++i) {
        UINT32 offset = i ? 0x40 : 0x41;
        UINT32 value = i == 0 ? 0x4f : i == 1 ? 0x4fff : 0xffff4fff;
        CPU_BX = 40; CPU_DI = offset; CPU_AX = 0xb10b + i; CPU_ECX = 0xffffffff;
        bios0x1a_pci_part(i & 1);
        ok &= !CPU_AH && !(CPU_FLAGL & C_FLAG) && pci_writes == i + 1 &&
              pci_target == (0x05000000 | (offset << 8) | (1u << i));
        CPU_AX = 0xb108 + i; CPU_ECX = 0;
        bios0x1a_pci_part(i & 1);
        ok &= CPU_ECX == value && !CPU_AH && pcidev.reg32_caddr == 0x80002f00u;
    }
    CPU_AX = 0xb10d; CPU_DI = 0xff;
    bios0x1a_pci_part(1);
    ok &= CPU_AH == 0x87 && (CPU_FLAGL & C_FLAG) && pci_writes == 3;
    pcidev.reg32_caddr = cf8;
    CPU_EDI = di;
    if (!ok) fprintf(stderr, "PCI configuration function/mask/callback failure\n");
    return ok;
}

/* PCI BIOS 2.1, Find PCI Device. The same service is reached by the
   interrupt and BIOS32. Exercise non-contiguous slots and other IDs. */
static int check_pci_find(void)
{
    static const struct {
        UINT16 vendor, device, index;
        UINT8 status, slot;
    } cases[] = {
        {0x121a, 2, 0, 0, 5}, {0x121a, 2, 1, 0, 28},
        {0x121a, 2, 2, 0x86, 0}, {0x121a, 2, 0xffff, 0x86, 0},
        {0x121a, 3, 0, 0, 8}, {0x121a, 3, 1, 0x86, 0},
        {0x121a, 4, 0, 0x86, 0}, {0xffff, 2, 0, 0x83, 0}
    };
    static _PCIDEVICE saved[PCI_DEVICES_MAX];
    const UINT32 ax = CPU_EAX, bx = CPU_EBX, cx = CPU_ECX, dx = CPU_EDX, si = CPU_ESI;
    const UINT8 flags = CPU_FLAGL;
    int ok = 1;
    memcpy(saved, pcidev.devices, sizeof(saved));
    memset(pcidev.devices, 0, sizeof(saved));
    for (unsigned j = 0; j < PCI_DEVICES_MAX; j++) {
        PCIDEVICE p = &pcidev.devices[j];
        p->enable = j == 5 || j == 7 || j == 8 || j == 28;
        p->header.vendorID = j == 7 ? 0x1234 : 0x121a;
        p->header.deviceID = j == 8 ? 3 : 2;
    }
    for (int mode = 0; mode < 2; mode++) {
        for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            CPU_AX = 0xb102;
            CPU_BX = 0xdead;
            CPU_CX = cases[i].device;
            CPU_DX = cases[i].vendor;
            CPU_ESI = 0xa4560000u | cases[i].index;
            CPU_FLAGL = cases[i].status ? 0x42 : 0x43;
            bios0x1a_pci_part(mode);
            if (CPU_AH != cases[i].status || CPU_FLAGL != (cases[i].status ? 0x43 : 0x42) ||
                (!cases[i].status && CPU_BX != (cases[i].slot << 3)) ||
                CPU_ESI != (0xa4560000u | cases[i].index) ||
                CPU_CX != cases[i].device || CPU_DX != cases[i].vendor) {
                fprintf(stderr, "PCI mode %d %04x:%04x SI=%04x returned AH=%02x BX=%04x CF=%d\n",
                        mode, cases[i].vendor, cases[i].device, cases[i].index, CPU_AH, CPU_BX, CPU_FLAGL & 1);
                ok = 0;
            }
        }
    }
    ok &= check_pci_config();
    memcpy(pcidev.devices, saved, sizeof(saved));
    CPU_EAX = ax; CPU_EBX = bx; CPU_ECX = cx; CPU_EDX = dx; CPU_ESI = si;
    CPU_FLAGL = flags;
    return ok;
}

__attribute__((visibility("default"))) int check_pci(const char *path, int enabled)
{
    extern int pcidev_pcmc_deviceid;
    if (!!pcidev.enable != enabled) return 0;
    if (enabled && !pcidev.devices[pcidev_pcmc_deviceid].regwfn) return 0;
    if (enabled && !check_pci_find()) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    /* NP2 state header, followed by 16-byte aligned sections. */
    int ok = 0;
    UINT32 header[4];
    fseek(f, 48, SEEK_SET);
    while (fread(header, 1, sizeof(header), f) == sizeof(header)) {
        if (!memcmp(header, "PCI\0", 4)) {
            static _PCIDEV image;
            if (header[3] != sizeof(image) || fread(&image, 1, sizeof(image), f) != sizeof(image)) break;
            ok = !!image.enable == enabled;
            for (int i = 0; i < PCI_DEVICES_MAX; ++i) {
                if (image.devices[i].regwfn) ok = 0;
            }
            break;
        }
        if (fseek(f, (header[3] + 15u) & ~15u, SEEK_CUR)) break;
    }
    fclose(f);
    return ok;
}

__attribute__((visibility("default"))) int check_cirrus(void)
{
    CirrusVGAState *s = cirrusvga;
    UINT8 *base = s->cirrus_bltbuf;
    const UINT32 size = sizeof(s->cirrus_bltbuf);
    /* The two UINT32 offsets immediately follow the transfer buffer.
       Mark its tail to find it independently of the rest of the record. */
    static const char mark[] = "NP2 cursor test";
    memcpy(base + size - sizeof(mark), mark, sizeof(mark));
    s->cirrus_srcptr = NULL;
    s->cirrus_srcptr_end = NULL;
    pc98_cirrus_vga_save();
    UINT8 *slot = NULL;
    for (size_t i = CIRRUS_VRAM_SIZE; i + sizeof(mark) + 8 <= sizeof(cirrusvga_statsavebuf); ++i) {
        if (!memcmp(cirrusvga_statsavebuf + i, mark, sizeof(mark))) {
            slot = cirrusvga_statsavebuf + i + sizeof(mark);
            break;
        }
    }
    UINT32 cursor[2];
    if (!slot) return 0;
    memcpy(cursor, slot, sizeof(cursor));
    if (cursor[0] || cursor[1]) return 0;
    s->cirrus_srcptr = base + 7;
    s->cirrus_srcptr_end = base + size;
    pc98_cirrus_vga_save();
    s->cirrus_srcptr = s->cirrus_srcptr_end = base;
    pc98_cirrus_vga_load();
    if (s->cirrus_srcptr != base + 7 || s->cirrus_srcptr_end != base + size) return 0;
    const UINT32 invalid[][2] = {{7, 1}, {0, size + 1}, {~0u, ~0u}};
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        memcpy(slot, invalid[i], sizeof(invalid[i]));
        pc98_cirrus_vga_load();
        if (s->cirrus_srcptr != base || s->cirrus_srcptr_end != base) return 0;
    }
    return 1;
}
#endif
