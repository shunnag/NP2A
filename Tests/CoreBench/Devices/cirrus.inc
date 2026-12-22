/* Only appended to the temporary IA-32 translation unit.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(CPUCORE_IA32)
#include <stdio.h>

__attribute__((visibility("default"))) int check_pci(const char *path, int enabled)
{
    extern int pcidev_pcmc_deviceid;
    if (!!pcidev.enable != enabled) return 0;
    if (enabled && !pcidev.devices[pcidev_pcmc_deviceid].regwfn) return 0;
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
