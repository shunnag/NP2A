/* Independent layout checks for write-only Glide LFB mappings.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "lfb.h"

static void check_channels(void)
{
    const uint32_t rgba[] = {0x11e5a062, 0x1162a0e5, 0xe5a06211, 0x62a0e511};
    const uint16_t red[] = {0xf800,0x001f,0xf800,0x001f};
    const uint16_t red555[] = {0x7c00,0x001f,0xf800,0x003e};
    for (unsigned order = 0; order < 4; ++order) {
        assert(lfb_decode32(rgba[order], order) == (28 << 11 | 40 << 5 | 12));
        assert(lfb_decode16(red[order], order, 0) == 0xf800);
        for (unsigned f = 1; f <= 2; ++f) {
            assert(lfb_decode16(red555[order], order, f) == 0xf800);
            assert(lfb_decode16(red555[order] | (order < 2 ? 0x8000 : 1), order, f) == 0xf800);
        }
    }
    assert(lfb_shuffle32(0x11223344, LFB_BYTES) == 0x44332211);
    assert(lfb_shuffle32(0x11223344, LFB_WORDS) == 0x33441122);
    assert(lfb_shuffle32(0x11223344, LFB_BYTES | LFB_WORDS) == 0x22114433);
    assert(lfb_decode16(0x00f8, LFB_BYTES, 0) == 0xf800);
    assert(lfb_pair_swap(LFB_BYTES) && lfb_pair_swap(LFB_WORDS) &&
           !lfb_pair_swap(0) && !lfb_pair_swap(LFB_BYTES | LFB_WORDS));
}

static void check_rows(void)
{
    static LfbTable table;
    enum { WIDTH = 1024 };
    uint16_t screen[WIDTH], narrow[WIDTH];
    uint32_t wide[WIDTH];
    for (unsigned layout = 0; layout < 16; ++layout) for (unsigned f = 0; f <= 5; ++f) {
        if (f == 3) continue;
        unsigned swap = lfb_pair_swap(layout);
        void *row = f >= 4 ? (void *)wide : (void *)narrow;
        for (unsigned start = 0; start < 65536; start += WIDTH) {
            lfb_prepare(&table, layout, f);
            for (unsigned x = 0; x < WIDTH; ++x) screen[x] = start+x;
            assert(!lfb_row(&table, screen, row, WIDTH, 0));
            assert(!lfb_row(&table, screen, row, WIDTH, 1));
            for (unsigned x = 0; x < WIDTH; ++x) {
                assert(screen[x] == start+x);
                if (f >= 4) assert(wide[x] == lfb_encode32(start+x, layout, f));
                else assert(narrow[x ^ swap] == lfb_encode16(start+x, layout, f));
            }
            // Change alternate pixels. Check that an unchanged neighbour
            // preserves its low green bit even in a dirty, swizzled pair.
            for (unsigned parity = 0; parity < 2; ++parity) {
                for (unsigned x = parity; x < WIDTH; x += 2) {
                    uint16_t c = (start+x)^1;
                    if (f >= 4) wide[x] = lfb_encode32(c, layout, f);
                    else narrow[x ^ swap] = lfb_encode16(c, layout, f);
                }
                assert(lfb_row(&table, screen, row, WIDTH, 1));
                for (unsigned x = 0; x < WIDTH; ++x) {
                    unsigned c = start+x;
                    if ((x & 1) <= parity) {
                        c ^= 1;
                        if (f == 1 || f == 2)
                            c = (c & ~0x7e0u) | ((((c >> 6) & 31)*63 + 15)/31 << 5);
                    }
                    assert(screen[x] == c);
                }
            }
        }
    }
}

static void check_copy(void)
{
    uint8_t src[2060], dst[2060];
    for (unsigned i = 0; i < sizeof src; ++i) src[i] = (uint8_t)(i*73u);
    for (unsigned x = 0; x < 4; ++x) for (unsigned y = 1; y <= 4; ++y) {
        for (unsigned n = 1; n <= 1024; ++n) {
            memset(dst, 0xa5, sizeof dst);
            lfb_copy(dst+y, src+x, n);
            assert(!memcmp(dst+y, src+x, n*2));
            assert(dst[y-1] == 0xa5 && dst[y+2*n] == 0xa5);
        }
    }
}

int main(void)
{
    check_channels();
    check_rows();
    check_copy();
    unsigned lost = 0;
    for (unsigned c = 0; c <= 65535; ++c) {
        unsigned g = (c >> 6) & 31;
        unsigned quantized = (c & ~0x07e0u) | ((g * 63 + 15) / 31 << 5);
        lost += quantized != c;
        for (unsigned layout = 0; layout < 16; ++layout) {
            for (unsigned f = 0; f < 3; ++f) {
                uint16_t raw = lfb_encode16(c, layout, f);
                assert(lfb_decode16(raw, layout, f) == (f ? quantized : c));
            }
            for (unsigned f = 4; f <= 5; ++f)
                assert(lfb_decode32(lfb_encode32(c, layout, f), layout) == c);
        }
    }
    assert(lost == 32768);
    puts("Glide LFB: all 65536 colours, 16 layouts, five formats and unchanged green bits OK");
    return 0;
}
