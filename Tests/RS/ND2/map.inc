/* Only appended to the test build of rs/display.c.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#include "nd2_rect.h"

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
    uint8_t *pages[4];
    VERIFY(rs_nd2.read_pages == guest_read_pages);
    VERIFY(!guest_read_pages(NULL, va, 0, pages));
    VERIFY(!guest_read_pages(NULL, va + 1, 1, pages));
    VERIFY(guest_read_pages(NULL, va, 2, pages));
    VERIFY(pages[0] == mem + 0x62000 && pages[1] == mem + 0x63000);
    VERIFY(!guest_read_pages(NULL, va, 3, pages));
    memp_write32(table + 4, 0x62001);
    VERIFY(guest_read_pages(NULL, va, 2, pages));
    VERIFY(pages[0] == pages[1] && memp_read32(table + 4) == 0x62001);
    memp_write32(table + 4, 0x63003);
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
        VERIFY(!guest_read_pages(NULL, va, 2, pages));
    }
    for (uint32_t a = 0x100000; a < USE_HIMEM; a += ND2_PAGE) {
        memp_write32(table, a | 3);
        VERIFY(guest_page(NULL, va, false) == mem + a);
    }
    memp_write32(table, USE_HIMEM | 3);
    VERIFY(guest_page(NULL, va, true) == CPU_EXTMEMBASE + USE_HIMEM);
    // Cross a directory entry, switch the second table to read-only
    // and change a mapping between two calls. No A/D flags may change.
    const uint32_t edge = (va & 0xffc00000u) + 0x3fe000u;
    unsigned tail = base + 2 * ND2_PAGE - 8;
    memp_write32(tail, 0x63001);
    memp_write32(tail + 4, 0x62003);
    memp_write32(directory + 4, 0);
    VERIFY(!guest_read_pages(NULL, edge, 3, pages));
    memp_write32(directory + 4, base + 2 * ND2_PAGE + 1);
    memp_write32(tail + 8, 0x100003);
    memp_write32(tail + 12, USE_HIMEM | 3);
    VERIFY(guest_read_pages(NULL, edge, 4, pages));
    for (unsigned i = 0; i < 4; ++i)
        VERIFY(pages[i] == guest_page(NULL, edge + ND2_PAGE * i, false));
    VERIFY(memp_read32(directory + 4) == base + 2 * ND2_PAGE + 1);
    VERIFY(memp_read32(tail) == 0x63001 && memp_read32(tail + 12) == (USE_HIMEM | 3));
    memp_write32(tail + 12, ND2_BASE | 3);
    VERIFY(!guest_read_pages(NULL, edge, 4, pages));
    memp_write32(directory + 4, ND2_BASE | 3);
    VERIFY(!guest_read_pages(NULL, edge, 3, pages));
    memp_write32(base + ND2_PAGE - 4, base + ND2_PAGE + 3);
    VERIFY(guest_read_pages(NULL, 0xffffe000u, 2, pages));
    VERIFY(pages[0] == mem + 0x63000 && pages[1] == mem + 0x62000);
    VERIFY(!guest_read_pages(NULL, 0xffffe000u, 3, pages));
    CPU_ADRSMASK = 0x000fffff;
    VERIFY(!guest_page(NULL, va, false));
    VERIFY(!guest_read_pages(NULL, va, 2, pages));
    CPU_ADRSMASK = UINT32_MAX;
    CPU_STAT_PAGING = 0;
    VERIFY(!guest_page(NULL, va, false));
    VERIFY(!guest_read_pages(NULL, va, 2, pages));
    CPU_STAT_PAGING = 1;
    CPU_STAT_USER_MODE = 1;
    VERIFY(!guest_page(NULL, va, false));
    VERIFY(!guest_read_pages(NULL, va, 2, pages));
    CPU_STAT_USER_MODE = 0;
    CPU_STAT_CPL = 3;
    VERIFY(!guest_page(NULL, va, false));
    VERIFY(!guest_read_pages(NULL, va, 2, pages));
    CPU_STAT_CPL = 0;
    CPU_STAT_VM86 = 1;
    VERIFY(!guest_page(NULL, va, false));
    VERIFY(!guest_read_pages(NULL, va, 2, pages));
    CPU_STAT_VM86 = 0;
    CPU_CR4 = CPU_CR4_PAE;
    VERIFY(!guest_page(NULL, va, false));
    VERIFY(!guest_read_pages(NULL, va, 2, pages));
    CPU_CR4 = CPU_CR4_PSE;
    memp_write32(directory, 0x400083);
    VERIFY(guest_page(NULL, va, true) == CPU_EXTMEMBASE + 0x402000);
    VERIFY(guest_read_pages(NULL, va, 4, pages));
    for (unsigned i = 0; i < 4; ++i)
        VERIFY(pages[i] == CPU_EXTMEMBASE + 0x402000 + ND2_PAGE * i);
    memp_write32(directory, 0x402083);
    VERIFY(!guest_page(NULL, va, true));
    VERIFY(!guest_read_pages(NULL, va, 2, pages));
    memcpy(mem + base, copy, sizeof(copy));
    CPU_STATSAVE = saved;
    CPU_ADRSMASK = mask;
    return 1;
}

// Map two guest pages in reverse physical order. Only the command
// header is on the first one. Remove both mappings on return.
static unsigned nd2_split_command(const uint32_t *packet, size_t size)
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
    memp_write32(0x61008, 0x63003);
    memp_write32(0x6100c, 0x62003);
    memcpy(mem+0x63ff4, packet, 12);
    memcpy(mem+0x62000, packet+3, size-12);
    memp_write32(ND2_CONTROL+0x34, va+0xff4);
    memp_write32(ND2_CONTROL+0x38, packet[2]);
    unsigned status = memp_read32(ND2_CONTROL+0x3c);
    memcpy(mem+base, copy, sizeof copy);
    CPU_STATSAVE = saved;
    CPU_ADRSMASK = mask;
    return status;
}

// Put a single opaque pixel over the first VRAM word.
__attribute__((visibility("default"))) int nd2_shape_test(int flags)
{
    int clear = flags & 1;
    const uint32_t mask = CPU_ADRSMASK;
    CPU_ADRSMASK = UINT32_MAX;
    const uint32_t packet[] = {
        0x10000, clear ? 32 : 48, (flags & 2) ? ND2_SET_POINTER : 0x16, clear ? 4 : 5, 0, 0, 32, 16,
        0, 0x10001, 0x20000004, 0xffabcdef
    };
    VERIFY(nd2_split_command(packet, sizeof packet) == ND2_OK);
    VERIFY(memp_read32(ND2_BASE) == 0x12345678);
    CPU_ADRSMASK = mask;
    return 1;
}

// Resume between identical MMIO stores. A pipeline lock blends again
// Raw colour and Z locks count twice, preserving the opposite plane.
static int nd2_lfb_argb_test(int resume, int raw)
{
    ND2Lfb lfb = {
        .version = ND2_LFB_ARGB, .window = 0x700000, .stride = 4096, .format = 5,
        .width = 640, .height = 480, .right = 640, .bottom = 480,
        .color = 0x300000, .pitch = 2560, .z = 0x500000, .z_pitch = 2560,
        .depth = 0x234567, .write_z = 1, .write_rgb = 15, .mode = 1, .compare = 3,
        .wide = {.alpha_func = 7, .stencil = 1, .st_func = 7, .st_pass = 6,
                 .st_write = 255, .rgb_src = 1, .rgb_dst = 5, .alpha_src = 4}
    };
    if (raw) {
        lfb.version = raw == 2 ? ND2_LFB_RAW_Z32 : ND2_LFB_RAW32;
        lfb.mode = lfb.write_z = 0;
        if (raw == 2) {
            lfb.format = 8;
            lfb.write_z = 1;
            lfb.write_rgb = 0;
        }
        lfb.wide = (ND2Lfb32){.alpha_func = 7, .rgb_src = 4, .alpha_src = 4};
    }
    if (rs_nd2.vram) lfb.window = ND2_TEXTURE_END - lfb.stride * lfb.height;
    uint32_t rgb = ND2_BASE + lfb.color + 4, z = ND2_BASE + lfb.z + 4;
    uint32_t src = ND2_BASE + lfb.window + 4;
    if (!resume) {
        memp_write32(rgb, 0xff0000ff);
        memp_write32(z, 0xffffff7e);
        if (raw) memp_write32(ND2_CONTROL + ND2_STATS_CONTROL, ND2_STATS_START);
        VERIFY(!rs_nd2.lfb.window);
        rs_nd2.lfb = lfb;
    } else {
        VERIFY(!memcmp(&rs_nd2.lfb, &lfb, sizeof lfb));
        VERIFY(memp_read32(rgb) == (raw == 2 ? 0xff0000ff : raw ? 0x80ff0000 : 0x8080007f));
        VERIFY(memp_read32(z) == (raw == 2 ? 0x80ff007e : raw ? 0xffffff7e : 0x2345677f));
        VERIFY(memp_read32(src) == 0x80ff0000);
    }
    memp_write32(src, 0x80ff0000);
    uint32_t color = raw == 2 ? 0xff0000ff : raw ? 0x80ff0000 : resume ? 0x80c0003f : 0x8080007f;
    uint32_t depth = raw == 2 ? 0x80ff007e : raw ? 0xffffff7e : resume ? 0x23456780 : 0x2345677f;
    VERIFY(memp_read32(rgb) == color && memp_read32(z) == depth);
    if (resume) {
        memp_write32(ND2_CONTROL + 0x38, ND2_LFB_END);
        VERIFY(!rs_nd2.lfb.window && memp_read32(ND2_CONTROL + 0x3c) == ND2_OK);
        memp_write32(src, 0xff00ff00);
        VERIFY(memp_read32(rgb) == color && memp_read32(z) == depth);
    }
    if (raw) {
        VERIFY(memp_read32(ND2_CONTROL + ND2_STATS_CONTROL) == ND2_STATS_START);
        VERIFY(!memp_read32(ND2_CONTROL + ND2_PIXELS_IN));
        VERIFY(memp_read32(ND2_CONTROL + ND2_PIXELS_OUT) == (resume ? 2u : 1u));
    }
    return 1;
}

__attribute__((visibility("default"))) int nd2_lfb_test(int resume, int paired, int raw)
{
    const uint32_t mask = CPU_ADRSMASK;
    CPU_ADRSMASK = UINT32_MAX;
    if (rs_nd2.state.active == ND2_XRGB) {
        int ok = nd2_lfb_argb_test(resume, raw);
        CPU_ADRSMASK = mask;
        return ok;
    }
    ND2Lfb lfb = {
        .version = ND2_LFB_REPLY, .window = 0x500000, .stride = 2048,
        .width = 640, .height = 480, .right = 640, .bottom = 480,
        .color = 0x300000, .pitch = 1280, .z = 0x400000, .z_pitch = 1280,
        .alpha = 128, .depth = 0x2345, .write_z = 1, .write_rgb = 1,
        .mode = 1, .compare = 3, .test = 7, .src = 1, .dst = 5
    };
    if (rs_nd2.argb1555) lfb.version = ND2_LFB_1555;
    uint16_t first = rs_nd2.argb1555 ? 0xc00f : 0x800f;
    uint16_t second = rs_nd2.argb1555 ? 0xe007 : 0xc007;
    if (paired) {
        lfb.version = ND2_LFB_READ_RGB;
        lfb.readback = 0x600000;
    }
    if (rs_nd2.vram) {
        lfb.window += ND2_SIZE;
        if (paired) lfb.readback = ND2_TEXTURE_END - 2 * ND2_LFB_PITCH21 * lfb.height;
    }
    if (!resume) {
        memp_write16(ND2_BASE + lfb.color + 2, 31);
        memp_write16(ND2_BASE + lfb.z + 2, 65535);
        VERIFY(!rs_nd2.lfb.window);
        rs_nd2.lfb = lfb;
    } else {
        VERIFY(!memcmp(&rs_nd2.lfb, &lfb, sizeof lfb));
        VERIFY(memp_read16(ND2_BASE + lfb.color + 2) == first);
        VERIFY(memp_read16(ND2_BASE + lfb.z + 2) == lfb.depth);
        VERIFY(memp_read16(ND2_BASE + lfb.window + 2) == 0xf800);
        if (paired) VERIFY(memp_read16(ND2_BASE + lfb.readback + 2) == 0x800f);
    }
    memp_write16(ND2_BASE + lfb.window + 2, 0xf800);
    VERIFY(memp_read16(ND2_BASE + lfb.color + 2) == (resume ? second : first));
    if (paired) VERIFY(memp_read16(ND2_BASE + lfb.readback + 2) == (resume ? 0xc007 : 0x800f));
    VERIFY(memp_read16(ND2_BASE + lfb.z + 2) == lfb.depth);
    if (resume) {
        memp_write32(ND2_CONTROL + 0x38, ND2_LFB_END);
        VERIFY(!rs_nd2.lfb.window && memp_read32(ND2_CONTROL + 0x3c) == ND2_OK);
        memp_write16(ND2_BASE + lfb.window + 2, 0);
        VERIFY(memp_read16(ND2_BASE + lfb.color + 2) == second);
    }
    CPU_ADRSMASK = mask;
    return 1;
}

// Exercise both ends of the private bank map and a stale middle page.
__attribute__((visibility("default"))) int nd2_banks_test(int present, int resume)
{
    ND2Banks9 *b = rs_nd2.banks9;
    VERIFY(b && rs_nd2.gpu_capacity == 9);
    const unsigned rgb = present >= 3 ? 1024 * 768 * 4 : 640 * 480 * 2;
    // A smaller quad primary can coexist with a larger paired one.
    // Exercise both a fresh restore and a stale page in the extra pair.
    if (present >= 4) {
        unsigned bytes = 640 * 480 * 2;
        if (!resume) VERIFY(nd2_reserve_samples4(&rs_nd2));
        ND2Banks9 *q = rs_nd2.banks4;
        VERIFY(q);
        if (resume) {
            VERIFY(q->data[0][bytes-1] == 91 && q->data[1][ND2_SIZE-1] == 157);
            VERIFY(q->data[0][32u << 20] == 0 && !q->bits[(32u << 20)/ND2_PAGE/64]);
        } else {
            nd2_mark_banks9(q, 0, bytes);
            nd2_mark_banks9(q, ND2_SIZE - 1, ND2_SIZE);
            q->data[0][bytes-1] = 91;
            q->data[1][ND2_SIZE-1] = 157;
        }
    } else if (resume) VERIFY(!rs_nd2.banks4);
    else if (!present) {
        VERIFY(!rs_nd2.banks4 && nd2_reserve_samples4(&rs_nd2));
        nd2_mark_banks9(rs_nd2.banks4, 32u << 20, (32u << 20)+1);
        rs_nd2.banks4->data[0][32u << 20] = 255;
    }
    if (present == 8) {
        unsigned bytes = 640 * 480 * 2;
        if (!resume) VERIFY(nd2_reserve_samples8(&rs_nd2));
        ND2Banks8 *upper = rs_nd2.banks8;
        VERIFY(upper);
        if (!resume) {
            nd2_mark_pages(upper->bits, 0, bytes);
            nd2_mark_pages(upper->bits, ND2_SIZE - 1, ND2_SIZE);
        }
        for (unsigned k = 0; k < 4; ++k) {
            uint8_t *plane = upper->data[k];
            if (resume) {
                VERIFY(plane[bytes-1] == 80+k && plane[ND2_SIZE-1] == 123+k);
                VERIFY(!plane[32u << 20] && !upper->bits[(32u << 20)/ND2_PAGE/64]);
            } else {
                plane[bytes-1] = 80+k;
                plane[ND2_SIZE-1] = 123+k;
            }
        }
    } else if (resume) VERIFY(!rs_nd2.banks8);
    else if (!present) {
        VERIFY(!rs_nd2.banks8 && nd2_reserve_samples8(&rs_nd2));
        nd2_mark_pages(rs_nd2.banks8->bits, 32u << 20, (32u << 20)+1);
        for (unsigned k = 0; k < 4; ++k) rs_nd2.banks8->data[k][32u << 20] = 99;
    }
    const unsigned at[] = {present >= 2 ? 0 : 3u << 20, ND2_SIZE - 1, 32u << 20};
    if (present >= 2) {
        if (resume) {
            VERIFY(b->data[0][rgb-1] == 76 && b->data[1][rgb-1] == 130);
        } else {
            nd2_mark_banks9(b, 0, rgb);
            b->data[0][rgb-1] = 76;
            b->data[1][rgb-1] = 130;
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        unsigned page = at[i] / ND2_PAGE;
        int live = i < 2 && present;
        if (resume) {
            VERIFY(((b->bits[page/64] >> (page%64)) & 1) == (unsigned)live);
            for (unsigned k = 0; k < 2; ++k)
                VERIFY(b->data[k][at[i]] == (live ? 17 + 2*i + k : 0));
        } else if (live || (!present && i == 2)) {
            nd2_mark_banks9(b, at[i], at[i]+1);
            for (unsigned k = 0; k < 2; ++k)
                b->data[k][at[i]] = 17 + 2*i + k;
        }
    }
    return 1;
}

__attribute__((visibility("default"))) int nd2_planes_test(unsigned count, int layout, int packed_ms, int resume)
{
    unsigned active = count == 1 ? 0 : count;
    unsigned words = layout == 2 ? 2048*2048 : layout ? ND2_GPU_MAX_WORDS : ND2_GPU_WORDS;
    VERIFY(rs_nd2.gpu && rs_nd2.gpu_capacity >= count);
    if (layout) VERIFY(!active && nd2_layout_supported(&rs_nd2, layout));
    static uint64_t epoch;
    const uint32_t mask = CPU_ADRSMASK;
    CPU_ADRSMASK = UINT32_MAX;
    int timer = nd2_features6(memp_read32(ND2_CONTROL + ND2_GPU_FEATURES6), ND2_QUERY_TIME);
    VERIFY(nd2_gpu_time(&rs_nd2) == !rs_runtime.deterministic);
    VERIFY(timer == !rs_runtime.deterministic);
    if (timer) {
        uint64_t start = memp_read32(ND2_CONTROL + ND2_EPOCH_LO) |
                         ((uint64_t)memp_read32(ND2_CONTROL + ND2_EPOCH_HI) << 32);
        VERIFY(start && start == rs_nd2.gpu_epoch);
        if (resume) VERIFY(start != epoch);
        epoch = start;
        VERIFY(rs_nd2.gpu_clock() >= start);
        VERIFY(memp_read32(ND2_CONTROL + ND2_GPU_WAIT) == ND2_GPU_IDLE);
    } else {
        VERIFY(!memp_read32(ND2_CONTROL + ND2_STAMP_LO));
        VERIFY(!memp_read32(ND2_CONTROL + ND2_EPOCH_LO));
    }
    CPU_ADRSMASK = mask;
    if (resume) {
        VERIFY(rs_nd2.gpu_used && rs_nd2.gpu_samples == active && rs_nd2.gpu_layout == (ND2Layout)layout);
        VERIFY(rs_nd2.gpu_aa565 == !!packed_ms);
    } else {
        rs_nd2.gpu_used = true;
        rs_nd2.gpu_samples = active;
        rs_nd2.gpu_aa565 = !!packed_ms;
        rs_nd2.gpu_layout = (ND2Layout)layout;
    }
    // Distinguish every plane and its first and last colour/depth words.
    for (unsigned i = 0; i < count; ++i) {
        uint16_t *p = rs_nd2.gpu + i * (ND2_GPU_BYTES / 2);
        for (unsigned j = 0; j < 4; ++j) {
            uint16_t value = 0x2345 + 17 * i + 2 * j;
            unsigned first = j * words, last = first + words - 1;
            if (resume) {
                VERIFY(p[first] == value && p[last] == value + 1);
            } else {
                p[first] = value;
                p[last] = value + 1;
            }
        }
    }
    if (resume) {
        unsigned end = rs_nd2.gpu_capacity * (ND2_GPU_BYTES / 2);
        for (unsigned i = 4 * words * count; i < end; ++i) VERIFY(!rs_nd2.gpu[i]);
    }
    return 1;
}

// The first and last auxiliary pages, and one unaligned store across two
// DDB pages. They must not inflate the primary framebuffer record.
__attribute__((visibility("default"))) int nd2_vram_test(unsigned step)
{
    uint32_t mask = CPU_ADRSMASK;
    CPU_ADRSMASK = UINT32_MAX;
    const uint32_t start = ND2_BASE + ND2_SIZE, end = ND2_BASE + ND2_APERTURE;
    const uint32_t split = ND2_BASE + ND2_DDB_FIRST + ND2_PAGE - 1;
    if (!step) {
        VERIFY(!rs_nd2.vram && memp_read32(ND2_CONTROL + 0x30) == ND2_SIZE);
    } else {
        VERIFY(rs_nd2.vram && memp_read32(ND2_CONTROL + 0x30) == ND2_APERTURE);
        VERIFY((memp_read32(ND2_CONTROL + 0x28) & 0xe0000) == 0x60000);
        if (step == 1) {
            memp_write8(start, 0x45);
            memp_write32(split, 0x11223344);
            memp_write32(end - 4, 0xabcdef12);
        } else if (step == 2) {
            memp_write8(start, 0);
            memp_write32(split, 0);
            memp_write32(end - 4, 0);
            memp_write16(start + 5 * ND2_PAGE, 0xf00d);
        }
        bool old = step != 2 && step != 3;
        VERIFY(memp_read8(start) == (old ? 0x45 : 0));
        VERIFY(memp_read32(split) == (old ? 0x11223344u : 0));
        VERIFY(memp_read32(end - 4) == (old ? 0xabcdef12u : 0));
        VERIFY(memp_read16(start + 5 * ND2_PAGE) == (old ? 0 : 0xf00d));
    }
    VERIFY(rs_nd2.written == 4099);
    CPU_ADRSMASK = mask;
    return 1;
}

// Submit a split 0.4 geometric rectangle before saving the board.
// A resumed guest may still have the bit cached with the option off.
__attribute__((visibility("default"))) int nd2_output_test(int enabled, int restored)
{
    const uint32_t mask = CPU_ADRSMASK, cap = 0x100020;
    const uint32_t stroke = ND2_BASE + (19*1024+19)*4, fill = ND2_BASE + (22*1024+22)*4;
    const uint32_t packet[] = {0x10000,116,0x11,3,1, 0,0, 0,0,0,0,0,0, 12,0,0,
                               320,320,960,960, 0x3067e3,0x18c13c,0xd0d,0xd0d,3,0,0,0,0};
    CPU_ADRSMASK = UINT32_MAX;
    VERIFY((memp_read32(ND2_CONTROL + 0x28) & cap) == (enabled ? cap : 0));
    if (restored) {
        VERIFY(memp_read32(stroke) == 0x3067e3 && memp_read32(fill) == 0x18c13c);
        VERIFY(memp_read32(ND2_CONTROL + 0x3c) == ND2_OK);
    }
    memp_write32(stroke, 0);
    memp_write32(fill, 0);
    VERIFY(nd2_split_command(packet, sizeof packet) == (enabled ? ND2_OK : ND2_UNSUPPORTED));
    VERIFY(memp_read32(stroke) == (enabled ? 0x3067e3 : 0));
    VERIFY(memp_read32(fill) == (enabled ? 0x18c13c : 0));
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
    } else if (phase == 6) {
        memp_write16(ND2_BASE + 0x300000, 0x07e1);
        memp_write32(ND2_CONTROL + 0x38, ND2_FILTER_ON);
        VERIFY(memp_read32(ND2_CONTROL + 0x3c) == ND2_OK && rs_nd2.smooth);
    } else if (phase == 13 || phase == 14) {
        if (phase == 13) {
            memp_write16(ND2_BASE + 0x300000, 0x83e0);
            memp_write32(ND2_CONTROL + 0x38, ND2_1555_ON);
            VERIFY(memp_read32(ND2_CONTROL + 0x3c) == ND2_OK);
        }
        VERIFY(rs_nd2.argb1555 && memp_read16(ND2_BASE + 0x300000) == 0x83e0);
    } else if (phase == 15 || phase == 16) {
        ND2Overlay video = {.size=sizeof video, .format=ND2_RECT_YUY2, .base=0x500000,
            .pitch=4, .width=2, .height=1, .columns=2, .rows=1, .dest_width=2, .dest_height=1};
        if (phase == 15) {
            memp_write32(ND2_BASE + video.base, 0xf0915a51u);
            VERIFY(!rs_nd2.overlay.format && nd2_overlay_valid(&rs_nd2.state, rs_nd2.scan_base, &video));
            rs_nd2.overlay = video;
            rs_nd2.composited = false;
            rs_nd2.dirty = true;
        } else {
            VERIFY(!memcmp(&rs_nd2.overlay, &video, sizeof video));
            VERIFY(memp_read32(ND2_BASE + video.base) == 0xf0915a51u);
            memp_write32(ND2_CONTROL + 0x38, ND2_HIDE_OVERLAY);
            VERIFY(memp_read32(ND2_CONTROL + 0x3c) == ND2_OK && !rs_nd2.overlay.format);
        }
    } else if (phase == 7 || phase == 8) {
        if (phase == 7) {
            memp_write32(ND2_CONTROL + ND2_SWAP_CONTROL, ND2_HISTORY_START);
            VERIFY(rs_nd2.recording_swaps && !rs_nd2.history.packed);
            rs_nd2.history.packed = 0xf0123456;
            rs_nd2.history.retrace = 0x1234ffff;
        }
        VERIFY(memp_read32(ND2_CONTROL + ND2_SWAP_CONTROL) == ND2_HISTORY_START);
        VERIFY(memp_read32(ND2_CONTROL + ND2_SWAP_HISTORY) == 0xf0123456);
        VERIFY(rs_nd2.history.retrace == 0x1234ffff);
    } else if (phase == 11 || phase == 12) {
        const unsigned control = ND2_CONTROL + ND2_STIPPLE_CONTROL;
        const unsigned data = ND2_CONTROL + ND2_STIPPLE_DATA;
        if (phase == 11) {
            VERIFY(memp_read32(control) == ND2_STIPPLE_TAG);
            memp_write32(control, ND2_STIPPLE_TAG | ND2_STIPPLE_ROTATE);
            memp_write32(data, 0x52f80069);
            memp_write32(control, ND2_STIPPLE_TAG | 4);
            memp_write32(control + 2, 0xdeadbeef);
            memp_write16(data + 2, 0);
            memp_write8(data, 0xff);
        }
        VERIFY(memp_read32(control) == (ND2_STIPPLE_TAG | ND2_STIPPLE_ROTATE));
        VERIFY(memp_read32(data) == 0x52f80069);
    } else if (phase == 9 || phase == 10) {
        const unsigned port = ND2_CONTROL + ND2_STATS_CONTROL;
        VERIFY(nd2_features4(memp_read32(ND2_CONTROL + ND2_GPU_FEATURES4), ND2_GLIDE_STATS));
        if (phase == 9) {
            memp_write16(port, ND2_STATS_START & 0xffff);
            memp_write16(port+2, ND2_STATS_START >> 16);
            memp_write32(port, ND2_STATS_START ^ 2);
            VERIFY(!rs_nd2.counting_pixels && !memp_read32(port));
            memp_write32(port, ND2_STATS_START);
            VERIFY(rs_nd2.counting_pixels && !memp_read32(ND2_CONTROL + ND2_PIXELS_OUT));
            nd2_count_pixels(&rs_nd2.stats, 0xfffffe, 0xffffff, 0xffffff, 0xffffff, 0xffffff);
            nd2_count_pixels(&rs_nd2.stats, 17, 2, 3, 4, 10);
            memp_write32(ND2_CONTROL + ND2_Z_FAIL, 0);
            memp_write8(port, ND2_STATS_STOP & 0xff);
            memp_write32(port + 1, ND2_STATS_STOP);
        }
        VERIFY(memp_read32(port) == ND2_STATS_START);
        VERIFY(memp_read32(ND2_CONTROL + ND2_PIXELS_IN) == 15);
        VERIFY(memp_read32(ND2_CONTROL + ND2_CHROMA_FAIL) == 1);
        VERIFY(memp_read32(ND2_CONTROL + ND2_Z_FAIL) == 2);
        VERIFY(memp_read32(ND2_CONTROL + ND2_ALPHA_FAIL) == 3);
        VERIFY(memp_read32(ND2_CONTROL + ND2_PIXELS_OUT) == 9);
        if (phase == 10) {
            memp_write32(port, ND2_STATS_START);
            VERIFY(rs_nd2.counting_pixels && !memp_read32(ND2_CONTROL + ND2_PIXELS_IN));
            memp_write32(port, ND2_STATS_STOP);
            VERIFY(!memp_read32(port) && !memp_read32(ND2_CONTROL + ND2_CHROMA_FAIL));
            VERIFY(!memp_read32(ND2_CONTROL + ND2_STIPPLE_CONTROL) && !memp_read32(ND2_CONTROL + ND2_STIPPLE_DATA));
            memp_write32(port, ND2_STATS_START);
            memp_write32(ND2_CONTROL + 24, 2);
            VERIFY(!rs_nd2.counting_pixels && !memp_read32(port));
        }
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
