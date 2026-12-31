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
    ROM_SET("MEMswtch", "48 05 04 20 01 00 00 2e");
    np2a_reset();
    ROM_TEST(solid(mem + 0xd4000, 0x37));
    ROM_TEST(solid(mem + 0xd2000, 0x51));
    ROM_TEST(solid(fontrom + 0x80000, 0xa6));
    ROM_TEST(solid(fontrom + 0x24240, 0xa6));
#if defined(SUPPORT_PCI)
    ROM_TEST(solid(pcidev.biosrom, 0xc1));
    ROM_TEST(!strcmp(pcidev.biosname, "bank0.bin"));
    ROM_SET("PCI_ROM", "false");
#endif
#if defined(SUPPORT_IDEIO)
    ROM_TEST(!solid(mem + 0xd8000, 0x1d));
    ROM_SET("IDE_BIOS", "true");
#endif
    ROM_SET("SCSI_ROM", "false");
    ROM_SET("GPIB_ROM", "false");
    ROM_SET("FONT_ROM", "false");
    np2a_reset();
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
    ROM_SET("GPIB_ROM", "true");
    ROM_SET("MEMswtch", "48 05 04 00 01 00 00 2e");
    np2a_reset();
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
    return 1;
}
