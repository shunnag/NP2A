/* Independent layout checks for write-only Glide LFB mappings.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "lfb.h"
#include "nd2_lfb_math.h"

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

// Compare the host pixel input with the guest's independent direct
// conversion. For packed writes, only the low word carries colour.
static void check_pipeline(void)
{
    ND2Lfb p = {.alpha=73, .depth=3210, .src=4, .test=7};
    for (unsigned order = 0; order < 4; ++order) {
        p.layout = order;
        for (unsigned c = 0; c < 65536; ++c) {
            unsigned a = c & (order < 2 ? 0x8000 : 1) ? 255 : 0;
            uint32_t word = c | ((65535u - c) << 16);
            for (unsigned f = 0; f < 3; ++f) {
                uint16_t rgb = lfb_decode16(c, order, f);
                p.format = f;
                ND2LfbSample s = nd2_lfb_decode(&p, c);
                assert(s.alpha == (f == 2 ? a : 73) && s.z == 3210);
                assert(nd2_lfb_blended(&p, s, 0x1234, 7, 8, 0) == rgb);
                p.format = f + 12;
                ND2LfbSample z = nd2_lfb_decode(&p, word);
                assert(z.alpha == s.alpha && z.rgb == s.rgb && z.z == 65535u - c);
            }
            for (unsigned f = 4; f <= 5; ++f) {
                p.format = f;
                ND2LfbSample s = nd2_lfb_decode(&p, word);
                unsigned alpha = order < 2 ? word >> 24 : word & 255;
                assert(s.alpha == (f == 5 ? alpha : 73) && s.z == 3210);
                assert(nd2_lfb_blended(&p, s, 0x1234, 7, 8, 0) == lfb_decode32(word, order));
            }
            p.format = 15;
            assert(nd2_lfb_decode(&p, word).z == c);
        }
    }
    p.fog_color = 0xff0000;
    p.fog = 3;
    ND2LfbSample s = {0xff, 127, 0x7fff};
    assert(nd2_lfb_blended(&p, s, 0, 0, 0, 0) == 0x780f);
    p.fog = 1;
    assert(nd2_lfb_blended(&p, s, 0, 0, 0, 0) == 0x780f);
    p.fog = 1 | ND2_LFB_ADD2;
    assert(nd2_lfb_blended(&p, s, 0, 0, 0, 0) == 0x000f);
    p.fog = 3 | ND2_LFB_MULT2;
    assert(nd2_lfb_blended(&p, s, 0, 0, 0, 0) == 0x7800);
    p.fog |= ND2_LFB_ADD2;
    assert(!nd2_lfb_blended(&p, s, 0, 0, 0, 0));
    p.fog = 2;
    p.fog_table[32] = 254;
    assert(nd2_lfb_fog(&p, s) == 253);
    s.z = 65535;
    p.fog_table[63] = 255;
    assert(nd2_lfb_blended(&p, s, 0, 0, 0, 0) == 0xf800);
    p.src = 0;
    p.dst = 15;
    assert(nd2_lfb_blended(&p, s, 65535, 0, 0, 0) == 31);
}

static void check_alpha(void)
{
    ND2Lfb p = {.mode=ND2_LFB_AUX_ALPHA, .compare=7, .src=3, .dst=7, .test=7};
    ND2LfbSample s = {.rgb=0xff0000};
    for (unsigned d = 0; d < 256; ++d) {
        unsigned stored = d | 0x6700;
        assert(nd2_lfb_blended(&p, s, 31, 0, 0, stored) == (d >> 3) * 2048 + ((255 - d) >> 3));
        for (unsigned a = 0; a < 256; ++a) {
            unsigned sum = a + d;
            assert(v2_aux_alpha(0,a,stored) == a);
            assert(v2_aux_alpha(1,a,stored) == 0);
            assert(v2_aux_alpha(2,a,stored) == (sum < 255 ? sum : 255));
            assert(v2_aux_alpha(3,a,stored) == d);
            // ASATURATE applies the CVG multiplier to each RGB channel.
            unsigned effective = sum > 256 ? 256 - d : a;
            assert(v2_blend_channel(15,0,a,d,255,255,0) == effective);
        }
    }
    // Reuse D16 for depth. Neither its high nor low byte may enter RGB.
    p.mode = 1;
    assert(nd2_lfb_blended(&p,s,31,0,0,0xbe22) == 0xf800);
    puts("Glide: 65536 source and destination alpha pairs OK");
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

static void check_aux(void)
{
    for (unsigned f = 0; f < 256; ++f) {
        int color = f <= 2 || f == 4 || f == 5 || (f >= 12 && f <= 14);
        assert(lfb_write_format(0, f) == color && lfb_write_format(1, f) == color);
        assert(lfb_write_format(2, f) == (f == 15) && !lfb_write_format(3, f));
    }
    static LfbTable table;
    enum { N = 256 };
    uint16_t rgb[N], depth[N];
    uint32_t mapping[N];
    for (unsigned layout = 0; layout < 16; ++layout) for (unsigned f = 0; f < 3; ++f) {
        lfb_prepare(&table, layout & 3, f);
        for (unsigned start = 0; start < 65536; start += N) {
            for (unsigned x = 0; x < N; ++x) {
                rgb[x] = start + x;
                depth[x] = rgb[x] ^ 0xa569;
            }
            assert(!lfb_combined_row(&table, rgb, depth, mapping, N, layout, 0));
            assert(!lfb_combined_row(&table, rgb, depth, mapping, N, layout, 1));
            for (unsigned x = 0; x < N; ++x) {
                uint32_t v = lfb_shuffle32(mapping[x], layout);
                assert((v >> 16) == ((start + x) ^ 0xa569));
                assert((v & 65535) == lfb_encode16(start + x, layout & 3, f));
                if (x & 1) mapping[x] ^= lfb_shuffle32(0x11110000, layout);
            }
            assert(lfb_combined_row(&table, rgb, depth, mapping, N, layout, 1) == LFB_DEPTH_DIRTY);
            for (unsigned x = 0; x < N; ++x) {
                assert(rgb[x] == start + x);
                if (!(x & 1)) mapping[x] ^= lfb_shuffle32(1u << (f && (layout & 2) ? 1 : 0), layout);
            }
            assert(lfb_combined_row(&table, rgb, depth, mapping, N, layout, 1) == LFB_COLOR_DIRTY);
            for (unsigned x = 0; x < N; ++x) {
                assert(depth[x] == ((start + x) ^ (x & 1 ? 0xb478 : 0xa569)));
                unsigned c = start + x;
                if (!(x & 1)) {
                    c ^= layout & 1 ? 0x800 : 1;
                    if (f) c = (c & ~0x7e0u) | ((((c >> 6) & 31) * 63 + 15) / 31 << 5);
                }
                assert(rgb[x] == c);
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
    check_pipeline();
    check_alpha();
    check_rows();
    check_aux();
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
    puts("Glide LFB: 65536 colours and depths, 16 layouts, five colour and three colour+Z formats OK");
    return 0;
}
