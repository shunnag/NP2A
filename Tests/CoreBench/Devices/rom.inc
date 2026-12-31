/* Appended to the temporary facade only. No instructions execute from
 * these synthetic images. Inspect the actual backing stores after reset.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <font/fontdata.h>
#include <stdio.h>
#include <unistd.h>

#if defined(CPUCORE_IA32)
#define check_roms check_roms_ia32
#else
#define check_roms check_roms_i286
#endif
#define ROM_TEST(expr) do { if (!(expr)) { fprintf(stderr, "ROM check %d: %s failed\n", __LINE__, #expr); return 0; } } while (0)
#define ROM_SET(key, value) ROM_TEST(np2a_setting_set(key, value) == NP2A_OK)

static int solid(const UINT8 *p, UINT8 pattern)
{
    for (unsigned i = 0; i < 32; ++i) if (p[i] != pattern) return 0;
    return 1;
}

#if defined(SUPPORT_PCI_ROM_WINDOW)
static void live_pci(UINT8 enabled)
{
    /* np2sysp changeconfig, selector 4. */
    iocore_out8(0x7ed, enabled);
    iocore_out8(0x7ed, 4);
    for (const char *s = "changeconfig"; *s; ++s) iocore_out8(0x7ef, *s);
}

static int pci_rom_window(void)
{
    const UINT16 mask = CPU_RAM_D000;
    ROM_TEST(pcidev.enable && iocore_inp8(0x63c) == 0xfe);
    ROM_TEST(!memp_get_direct_host_page(0xd8000));
    /* The first half is the ROM. The second half must never leak. */
    for (UINT i = 0; i < 0x8000; i++)
        pcidev.biosrom[i] = (UINT8)((i * 29 + 0x83) ^ (i >> 8));
    iocore_out8(0x63c, 1);
    iocore_out8(0x63c, 0xfd);
    ROM_TEST(iocore_inp8(0x63c) == 0xfd);
    /* Force RAM writable behind the ROM. Then toggle write protection
       on the neighbouring pages. Nothing should touch an invisible byte. */
    static const UINT32 edges[] = {0xd8000, 0xdc000};
    for (int writable = 0; writable <= 1; ++writable) {
        CPU_RAM_D000 = writable ? 0xffff : 0x0f00;
        for (unsigned k = 0; k < NELEMENTS(edges); ++k) {
            for (UINT32 p = edges[k] - 4; p <= edges[k] + 3; ++p) {
                UINT32 value = 0;
                for (UINT j = 0; j < 4; ++j) {
                    UINT32 a = p + j;
                    mem[a] = (UINT8)(0x18 + j);
                    UINT8 byte = a < 0xd8000 || a >= 0xdc000 ? mem[a] : pcidev.biosrom[a - 0xd8000];
                    value |= (UINT32)byte << (8 * j);
                }
                ROM_TEST(memp_read8(p) == (UINT8)value && memp_read8_fast(p) == (UINT8)value);
                ROM_TEST(memp_read8_codefetch(p) == (UINT8)value && memp_read8_codefetch_fast(p) == (UINT8)value);
                ROM_TEST(memp_read16(p) == (UINT16)value && memp_read16_fast(p) == (UINT16)value);
                ROM_TEST(memp_read16_codefetch(p) == (UINT16)value && memp_read16_codefetch_fast(p) == (UINT16)value);
                ROM_TEST(memp_read32(p) == value && memp_read32_fast(p) == value);
                ROM_TEST(memp_read32_codefetch(p) == value && memp_read32_codefetch_fast(p) == value);
                for (int fast = 0; fast <= 1; ++fast) {
                    for (UINT width = 1; width <= 4; width *= 2) {
                        for (UINT j = 0; j < 4; ++j) mem[p + j] = (UINT8)(0x18 + j);
                        if (width == 1) (fast ? memp_write8_fast : memp_write8)(p, 0xb0);
                        if (width == 2) (fast ? memp_write16_fast : memp_write16)(p, 0xb1b0);
                        if (width == 4) (fast ? memp_write32_fast : memp_write32)(p, 0xb3b2b1b0u);
                        for (UINT j = 0; j < 4; ++j) {
                            const UINT32 a = p + j;
                            const int mapped = a >= 0xd8000 && a < 0xdc000;
                            const int changed = writable && j < width && !mapped;
                            ROM_TEST(mem[a] == (changed ? 0xb0 + j : 0x18 + j));
                            if (mapped) ROM_TEST(memp_read8(a) == ((value >> (8 * j)) & 255));
                        }
                    }
                }
            }
        }
    }
    CPU_RAM_D000 = 0;
    iocore_out8(0x1e8e, 0x81);
    ROM_TEST((CPU_RAM_D000 & 0x1c00) == 0x1c00);
    iocore_out8(0x63c, 2);
    ROM_TEST((CPU_RAM_D000 & 0x1c00) == 0x1c00);
    memp_write8(0xda000, 0x94);
    iocore_out8(0x63c, 1);
    memp_write8(0xda000, 0x66);
    ROM_TEST(memp_read8(0xda000) == pcidev.biosrom[0x2000]);
    pcidev_basereset();
    ROM_TEST(iocore_inp8(0x63c) == 0xfe && memp_read8(0xda000) == 0x94);
    ROM_TEST(memp_read8(0xd2000) == 0x51 && memp_read8(0xd4000) == 0x37);
    iocore_out8(0x63c, 1);
    ROM_TEST(memp_read8(0xda000) == 0xc1);
    live_pci(0);
    iocore_out8(0x63c, 1);
    ROM_TEST(!pcidev.enable && iocore_inp8(0x63c) == 0xff && memp_read8(0xda000) == 0x94);
    live_pci(1);
    ROM_TEST(pcidev.enable && iocore_inp8(0x63c) == 0xfe);
    iocore_out8(0x63c, 1);
    ROM_TEST(memp_read8(0xda000) == 0xc1);
    ROM_SET("PCI_ROM", "false");
    pcidev_basereset();
    iocore_out8(0x63c, 1);
    ROM_TEST(iocore_inp8(0x63c) == 0xff && memp_read8(0xda000) == 0x94);
    ROM_TEST(!pcidev.biosname[0] && !solid(pcidev.biosrom, 0xc1));
    ROM_SET("PCI_ROM", "true");
    pcidev_basereset();
    ROM_TEST(iocore_inp8(0x63c) == 0xfe);
    CPU_RAM_D000 = mask;
    puts("PCI ROM window, ordinary and fast data/fetch paths, live PCI and warm resets OK");
    return 1;
}
#endif

__attribute__((visibility("default"))) int check_roms(const char *dir, const char *scsi)
{
    np2a_config cfg;
    np2a_config_init(&cfg);
    cfg.base_dir = dir;
    cfg.load_settings = false;
    cfg.deterministic = true;
    ROM_TEST(np2a_initialize(&cfg) == NP2A_OK);
    np2a_set_save_on_terminate(false);
    ROM_TEST(np2a_hdd_set(NP2A_HDD_SCSI0, scsi) == NP2A_OK);
#if defined(SUPPORT_PCI)
    ROM_SET("USE98PCI", "true");
#endif
    ROM_SET("MEMswtch", "48 05 04 20 01 00 00 2e");
    np2a_reset();
    ROM_TEST(solid(mem + 0xd4000, 0x37));
    ROM_TEST(solid(mem + 0xd2000, 0x51));
    ROM_TEST(solid(fontrom + 0x80000, 0xa6));
    ROM_TEST(solid(fontrom + 0x24240, 0xa6));
    unsigned expected = NP2A_LOADED_FONT | NP2A_LOADED_SCSI | NP2A_LOADED_GPIB;
#if defined(SUPPORT_PCI)
    expected |= NP2A_LOADED_PCI;
    ROM_TEST(solid(pcidev.biosrom, 0xc1));
    ROM_TEST(!strcmp(pcidev.biosname, "bank0.bin"));
#if defined(SUPPORT_PCI_ROM_WINDOW)
    ROM_TEST(pci_rom_window());
#endif
    ROM_SET("PCI_ROM", "false");
#endif
#if defined(SUPPORT_IDEIO)
    ROM_TEST(!solid(mem + 0xd8000, 0x1d));
    ROM_SET("IDE_BIOS", "true");
#endif
    ROM_SET("SCSI_ROM", "false");
    ROM_SET("GPIB_ROM", "false");
    ROM_SET("FONT_ROM", "false");
    ROM_TEST(np2a_loaded_roms() == expected);
    np2a_reset();
    ROM_TEST(np2a_loaded_roms() == 0);
    ROM_TEST(!solid(mem + 0xd4000, 0x37));
    ROM_TEST(!solid(mem + 0xd2000, 0x51));
#if defined(SUPPORT_PCI)
    ROM_TEST(!pcidev.biosname[0] && !solid(pcidev.biosrom, 0xc1));
#endif
#if defined(SUPPORT_IDEIO)
    ROM_TEST(!solid(mem + 0xd8000, 0x1d)); /* system BIOS switch still off */
    ROM_SET("USE_BIOS", "true");
    np2a_reset();
    ROM_TEST(solid(mem + 0xd8000, 0x1d));
    ROM_TEST(!strcmp(ideio.biosname, "bank3.bin"));
    ROM_TEST(np2a_loaded_roms() == NP2A_LOADED_IDE);
    ROM_SET("IDE_BIOS", "false");
    np2a_reset();
    ROM_TEST(!solid(mem + 0xd8000, 0x1d));
#endif

    /* Check for strokes in both halves of 日, and distinguish '0' from 'O'.
       A valid blank legacy cache is present throughout. */
    const unsigned day = (0x7c << 12) + (0x26 << 4);
    unsigned left = 0, right = 0;
    for (unsigned i = 0; i < 16; ++i) {
        left |= fontrom[day + i];
        right |= fontrom[day + 0x800 + i];
    }
    ROM_TEST(left && right && (left != 255 || right != 255));
    ROM_TEST(memcmp(fontrom + 0x80300, fontrom + 0x804f0, 16));
    ROM_TEST(!solid(fontrom + 0x80000, 0xa6));
    /* Only fill the missing ANK bank. Preserve other banks and gaiji. */
    memset(fontrom + 0x80800, 0x73, 32);
    memset(fontrom + day, 0x58, 32);
    fontrom[0x21560] = 0x9e;
    ROM_TEST(fontmake_memory(FONT_ANK16a, "") == 0);
    ROM_TEST(solid(fontrom + 0x80800, 0x73) && solid(fontrom + day, 0x58));
    font_load("", TRUE, "");
    ROM_TEST(fontrom[0x21560] == 0x9e);
    ROM_TEST(np2a_loaded_roms() == 0);
    /* A guest reset reloads the devices and retains the font. */
    ROM_SET("FONT_ROM", "true");
    np2a_reset();
    ROM_TEST(np2a_loaded_roms() == NP2A_LOADED_FONT);
    pccore_reset();
    ROM_TEST(np2a_loaded_roms() == NP2A_LOADED_FONT);
    ROM_SET("FONT_ROM", "false");
    ROM_SET("GPIB_ROM", "true");
    ROM_SET("MEMswtch", "48 05 04 00 01 00 00 2e");
    np2a_reset();
    ROM_TEST(np2a_loaded_roms() == 0);
    ROM_TEST(!solid(mem + 0xd4000, 0x37));
    /* With GP-IB disabled in memory switch 4, repeated resets must
       leave the next available descriptor unchanged (patch 0146). */
    int before = dup(STDOUT_FILENO);
    ROM_TEST(before >= 0);
    close(before);
    for (int i = 0; i < 4; ++i) np2a_reset();
    int after = dup(STDOUT_FILENO);
    ROM_TEST(after == before);
    close(after);
    np2a_terminate();
    ROM_TEST(np2a_loaded_roms() == 0);
    return 1;
}
