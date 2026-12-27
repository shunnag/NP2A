/* Only appended to the test build of rs/display.c.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>

#define VERIFY(expr) do { if (!(expr)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); return 0; } } while (0)

__attribute__((visibility("default"))) int nd2_board(void)
{
    return rs_nd2.pixels != NULL;
}

__attribute__((visibility("default"))) int nd2_map_test(void)
{
    __typeof__(CPU_STATSAVE) saved = CPU_STATSAVE;
    const uint32_t mask = CPU_ADRSMASK;
    uint8_t copy[ND2_PAGE * 4];
    const unsigned base = 0x60000;
    memcpy(copy, mem + base, sizeof(copy));
    memset(mem + base, 0, sizeof(copy));
    CPU_CR3 = base | 0x18;
    CPU_CR4 = CPU_STAT_VM86 = CPU_STAT_CPL = CPU_STAT_USER_MODE = 0;
    CPU_STAT_PAGING = 1;
    CPU_ADRSMASK = UINT32_MAX;
    VERIFY(memp_read32(ND2_CONTROL) == 0x3244504e);
    const uint32_t va = 0x80402000u;
    const unsigned directory = base + (va >> 22) * 4;
    const unsigned table = base + ND2_PAGE + (va >> 12 & 1023u) * 4;
    memp_write32(directory, base + ND2_PAGE + 3);
    memp_write32(table, 0x62003);
    memp_write32(table + 4, 0x63003);
    VERIFY(guest_page(NULL, va, true) == mem + 0x62000);
    VERIFY(guest_page(NULL, va + ND2_PAGE, false) == mem + 0x63000);
    VERIFY(!guest_page(NULL, va + 2 * ND2_PAGE, false));
    // Test INFO spanning two pages. Failure on the last must not modify
    // either one, set A/D bits or raise an exception on the issuing CPU.
    memp_write32(0x62ff4, 0x10000);
    memp_write32(0x62ff8, 16);
    memp_write32(0x62ffc, 0x76543210);
    memp_write32(0x63000, 0x98765432);
    memp_write32(ND2_CONTROL + 0x34, va + 0xff4);
    memp_write32(table + 4, 0x63001);
    memp_write32(ND2_CONTROL + 0x38, 2);
    VERIFY(memp_read32(ND2_CONTROL + 0x3c) == 2);
    VERIFY(memp_read32(0x62ffc) == 0x76543210 && memp_read32(0x63000) == 0x98765432);
    memp_write32(table + 4, 0x63003);
    memp_write32(ND2_CONTROL + 0x38, 2);
    VERIFY(memp_read32(ND2_CONTROL + 0x3c) == 1);
    VERIFY(memp_read32(0x62ffc) >= 10 && !memp_read32(0x63000));
    VERIFY(memp_read32(directory) == base + ND2_PAGE + 3);
    VERIFY(memp_read32(table) == 0x62003 && memp_read32(table + 4) == 0x63003);
    memp_write32(directory, base + ND2_PAGE + 1);
    VERIFY(!guest_page(NULL, va, true) && guest_page(NULL, va, false));
    memp_write32(directory, base + ND2_PAGE + 3);
    const uint32_t excluded[] = {0, 0xa8000, 0xf8000, 0xf00000, ND2_BASE, ND2_CONTROL, 0xfffff000};
    for (unsigned i = 0; i < sizeof(excluded)/sizeof(*excluded); ++i) {
        memp_write32(table, excluded[i] | 3);
        VERIFY(!guest_page(NULL, va, false));
    }
    for (uint32_t a = 0x100000; a < USE_HIMEM; a += ND2_PAGE) {
        memp_write32(table, a | 3);
        VERIFY(guest_page(NULL, va, false) == mem + a);
    }
    memp_write32(table, USE_HIMEM | 3);
    VERIFY(guest_page(NULL, va, true) == CPU_EXTMEMBASE + USE_HIMEM);
    CPU_ADRSMASK = 0x000fffff;
    VERIFY(!guest_page(NULL, va, false));
    CPU_ADRSMASK = UINT32_MAX;
    CPU_STAT_PAGING = 0;
    VERIFY(!guest_page(NULL, va, false));
    CPU_STAT_PAGING = 1;
    CPU_STAT_USER_MODE = 1;
    VERIFY(!guest_page(NULL, va, false));
    CPU_STAT_USER_MODE = 0;
    CPU_STAT_CPL = 3;
    VERIFY(!guest_page(NULL, va, false));
    CPU_STAT_CPL = 0;
    CPU_STAT_VM86 = 1;
    VERIFY(!guest_page(NULL, va, false));
    CPU_STAT_VM86 = 0;
    CPU_CR4 = CPU_CR4_PAE;
    VERIFY(!guest_page(NULL, va, false));
    CPU_CR4 = CPU_CR4_PSE;
    memp_write32(directory, 0x400083);
    VERIFY(guest_page(NULL, va, true) == CPU_EXTMEMBASE + 0x402000);
    memp_write32(directory, 0x402083);
    VERIFY(!guest_page(NULL, va, true));
    memcpy(mem + base, copy, sizeof(copy));
    CPU_STATSAVE = saved;
    CPU_ADRSMASK = mask;
    return 1;
}

// Put a single opaque pixel over the first VRAM word. The pointer
// command crosses a PTE boundary, and its source disappears immediately.
__attribute__((visibility("default"))) int nd2_shape_test(int clear)
{
    __typeof__(CPU_STATSAVE) saved = CPU_STATSAVE;
    const uint32_t mask = CPU_ADRSMASK, va = 0x80402000u;
    uint8_t copy[ND2_PAGE * 4];
    const unsigned base = 0x60000;
    memcpy(copy, mem + base, sizeof(copy));
    memset(mem + base, 0, sizeof(copy));
    CPU_CR3 = base;
    CPU_CR4 = CPU_STAT_VM86 = CPU_STAT_CPL = CPU_STAT_USER_MODE = 0;
    CPU_STAT_PAGING = 1;
    CPU_ADRSMASK = UINT32_MAX;
    memp_write32(base + (va >> 22)*4, 0x61003);
    memp_write32(0x61008, 0x62003);
    memp_write32(0x6100c, 0x63003);
    const uint32_t packet[] = {
        0x10000, clear ? 32 : 48, 0x16, clear ? 4 : 5, 0, 0, 32, 16,
        0, 0x10001, 0x20000004, 0xffabcdef
    };
    memcpy(mem+0x62ff4, packet, sizeof packet);
    memp_write32(ND2_CONTROL+0x34, va+0xff4);
    memp_write32(ND2_CONTROL+0x38, 0x16);
    VERIFY(memp_read32(ND2_CONTROL+0x3c) == 1);
    VERIFY(memp_read32(ND2_BASE) == 0x12345678);
    memcpy(mem+base, copy, sizeof copy);
    CPU_STATSAVE = saved;
    CPU_ADRSMASK = mask;
    return 1;
}

__attribute__((visibility("default"))) int nd2_draw_test(int phase)
{
    const uint32_t mask = CPU_ADRSMASK;
    CPU_ADRSMASK = UINT32_MAX;
    if (phase == 0) {
        memp_write32(ND2_CONTROL + 8, 1024);
        memp_write32(ND2_CONTROL + 12, 768);
        memp_write32(ND2_CONTROL + 20, 4096);
        memp_write32(ND2_CONTROL + 24, 1);
        memp_write8(ND2_BASE, 0x78);
        memp_write16(ND2_BASE + 1, 0x3456);
        memp_write8(ND2_BASE + 3, 0x12);
        memp_write32(ND2_BASE + 4095, 0x89abcdef);
        VERIFY(rs_nd2.written == 4099);
    } else if (phase == 1) {
        memp_write32(ND2_BASE, 0);
        memp_write32(ND2_BASE + 0x20000, 12345);
        memp_write32(ND2_CONTROL + 24, 2);
    } else if (phase == 3 || phase == 4) {
        memp_write32(ND2_CONTROL + 8, 640);
        memp_write32(ND2_CONTROL + 12, 480);
        unsigned kind = phase == 3 ? ND2_RGB565 : ND2_XRGB;
        VERIFY(memp_read32(ND2_CONTROL + (phase == 3 ? ND2_HAS_565 : ND2_HAS_XRGB)) == kind);
        memp_write32(ND2_CONTROL + 16, phase == 3 ? 16 : 32);
        memp_write32(ND2_CONTROL + 20, phase == 3 ? 1280 : 2560);
        memp_write32(ND2_CONTROL + 24, kind);
        if (phase == 3) memp_write16(ND2_BASE + 0x300000, 0x07e0);
        else memp_write32(ND2_BASE + 0x300000, 0xff00);
        memp_write32(ND2_CONTROL + ND2_SCAN, 0x300000);
        VERIFY(memp_read32(ND2_CONTROL + ND2_SCAN) == 0x300000);
    } else if (phase == 5) {
        VERIFY(rs_nd2.gpu && !rs_nd2.ramp);
        rs_nd2.ramp = malloc(sizeof *rs_nd2.ramp);
        VERIFY(rs_nd2.ramp);
        for (unsigned i = 0; i < 256; ++i) {
            rs_nd2.ramp->red[i] = i ^ 0x42;
            rs_nd2.ramp->green[i] = i & 0x55;
            rs_nd2.ramp->blue[i] = i ^ 0x33;
        }
        rs_nd2.composited = false;
        rs_nd2.dirty = true;
    } else {
        VERIFY(memp_read32(ND2_BASE) == 0x12345678);
        VERIFY(memp_read16(ND2_BASE + 1) == 0x3456);
        VERIFY(memp_read8(ND2_BASE + 3) == 0x12);
        VERIFY(memp_read32(ND2_BASE + 4095) == 0x89abcdef);
        VERIFY(!memp_read32(ND2_BASE + 0x20000));
        VERIFY(rs_nd2.written == 4099);
    }
    CPU_ADRSMASK = mask;
    return 1;
}
