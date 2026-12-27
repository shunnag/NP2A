/* Independent layout checks for write-only Glide LFB mappings.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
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

int main(void)
{
    check_channels();
    unsigned lost = 0;
    for (unsigned c = 0; c <= 65535; ++c) {
        unsigned g = (c >> 6) & 31;
        unsigned quantized = (c & ~0x07e0u) | ((g * 63 + 15) / 31 << 5);
        lost += quantized != c;
        for (unsigned layout = 0; layout < 16; ++layout) {
            for (unsigned f = 0; f < 3; ++f) {
                uint16_t raw = lfb_encode16(c, layout, f);
                assert(lfb_decode16(raw, layout, f) == (f ? quantized : c));
                assert(lfb_merge16(c, raw, layout, f) == c);
                assert(lfb_merge16(c ^ 1, raw, layout, f) == (f ? quantized : c));
            }
            for (unsigned f = 4; f <= 5; ++f)
                assert(lfb_decode32(lfb_encode32(c, layout, f), layout) == c);
        }
    }
    assert(lost == 32768);
    puts("Glide LFB: all 65536 colours, 16 layouts, five formats and unchanged green bits OK");
    return 0;
}
