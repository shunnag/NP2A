/* Independent layout checks for write-only Glide LFB mappings.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "lfb.h"
#include "rgba.h"
#include "nd2_lfb_math.h"

static void check_mapping(void)
{
    enum { BASE = 0x10000000, COLOR = BASE + 0x300000, WINDOW = BASE + 0x42f680, END = BASE + LFB_LIMIT };
    LfbMapping m = {0};
    assert(!lfb_contains(&m, COLOR, 2));
    // The first query begins on the page containing a locked texture.
    uint32_t page = WINDOW & ~4095u;
    assert(lfb_mapping(&m, BASE, page, END - page, WINDOW, 2048*480));
    assert(lfb_contains(&m, page, 2) && !lfb_contains(&m, COLOR, 1280*480));
    assert(!lfb_mapping(&m, BASE, COLOR, END - COLOR - 4096, COLOR, 1280*480));
    assert(!lfb_mapping(&m, END, END, LFB_LIMIT, END, 1280*480));
    assert(m.base == BASE && m.first == page);
    assert(lfb_mapping(&m, BASE, COLOR, END - COLOR, COLOR, 1280*480));
    assert(lfb_contains(&m, WINDOW, 2048*480) && !lfb_contains(&m, BASE, 1280*480));
    assert(lfb_mapping(&m, BASE, BASE, LFB_LIMIT, BASE, 1280*480));
    assert(lfb_contains(&m, BASE, LFB_LIMIT) && lfb_contains(&m, END-2, 2));
    assert(!lfb_contains(&m, BASE-1, 1) && !lfb_contains(&m, END-1, 2));
    assert(!lfb_contains(&m, BASE, 0) && !lfb_contains(&m, BASE, UINT32_MAX));
    m = (LfbMapping){0};
    assert(!lfb_mapping(&m, 0, 0, LFB_LIMIT, 0, 2));
    assert(!lfb_mapping(&m, BASE, BASE-1, LFB_LIMIT+1, BASE, 2));
    assert(!lfb_mapping(&m, BASE, COLOR, END - COLOR, COLOR-1, 2));
    assert(!lfb_mapping(&m, BASE, BASE, LFB_LIMIT, END-2, 4));
    assert(!lfb_mapping(&m, 0xff000000, 0xff000000, LFB_LIMIT, 0xff000000, 4));
    assert(!m.base && !m.first);
    enum { TOP = BASE + LFB_EXTENDED };
    assert(!lfb_mapping(&m, BASE, END, TOP - END - 4096, END, 4096));
    assert(!lfb_mapping(&m, BASE, END, UINT32_MAX, END, 4096));
    assert(lfb_mapping(&m, BASE, END, TOP - END, TOP - 4096, 4096));
    assert(!lfb_contains(&m, COLOR, 4) && !lfb_contains(&m, TOP-3, 4));
    assert(!lfb_mapping(&m, BASE, COLOR, END - COLOR, COLOR, 4));
    assert(lfb_mapping(&m, BASE, COLOR, TOP - COLOR, COLOR, 4));
    assert(lfb_contains(&m, END, 4) && lfb_contains(&m, TOP-4, 4));
    m = (LfbMapping){0};
    assert(!lfb_mapping(&m, 0xf5000000, 0xf5000000, LFB_EXTENDED, 0xf5000000, 4));
}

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
// Each 16-bit half traverses every value. The paired write path
// must not apply the lane swaps a second time to either half.
static void check_pair32(void)
{
    const LfbPair32 old = {0x98765432u, 0x132547a9u};
    for (unsigned layout = 0; layout < 16; ++layout) {
        for (unsigned format = 12; format <= 14; ++format) {
            ND2Lfb p = {.format = format, .layout = layout & 3, .alpha = 0x56};
            uint32_t initial = lfb_pair32_encode(old, layout, format);
            LfbPair32 out = lfb_pair32_decode(old, initial, layout, format, 0xcc, 1);
            assert(out.color == old.color && out.depth == old.depth);
            for (unsigned i = 0; i <= 65535; ++i) {
                unsigned z = 65535 - i;
                uint32_t both = i | (z << 16);
                ND2LfbSample s = nd2_lfb_decode(&p, both);
                uint32_t word = lfb_shuffle32(both, layout);
                out = lfb_pair32_decode(old, word, layout, format, p.alpha, 0);
                assert(out.color == (s.rgb | (s.alpha << 24)));
                assert(s.z == z && out.depth == (z << 16 | (z / 256) * 256 | 0xa9));
                uint32_t encoded = lfb_shuffle32(lfb_pair32_encode(out, layout, format), layout);
                unsigned unused = format == 13 ? (layout & 2 ? 1u : 0x8000u) : 0;
                assert(encoded == (both & ~unused));
                uint32_t raw = lfb_shuffle32(initial, layout);
                word = lfb_shuffle32((raw & 65535) | (z << 16), layout);
                out = lfb_pair32_decode(old, word, layout, format, p.alpha, 1);
                assert(out.color == old.color);
                assert(out.depth == (z == old.depth >> 16 ? old.depth : lfb_depth24(z) | 0xa9u));
                word = lfb_shuffle32((raw & ~65535u) | i, layout);
                out = lfb_pair32_decode(old, word, layout, format, p.alpha, 1);
                assert(out.depth == old.depth);
                if (!((raw ^ i) & 65535 & ~unused)) assert(out.color == old.color);
                else assert(out.color == (s.rgb | (s.alpha << 24)));
            }
        }
    }
    puts("Glide 3: simultaneous ARGB and Z24, stencil and independent half writes OK");
}

// Compare all 16-bit streams with the MMIO decoder. For the two
// wider formats also check lane order and both byte/word swaps.
static void check_rgba(void)
{
    ND2Lfb p = {.alpha = 0x39};
    assert(lfb_rgba_decode(0x0200, 0, 1, 0x39) == 0x39008400);
    assert(lfb_rgba_decode(0x8200, 0, 2, 0x39) == 0xff008400);
    for (unsigned layout = 0; layout < 16; ++layout) {
        p.layout = layout & 3;
        for (unsigned v = 0; v <= 65535; ++v) {
            unsigned stream = layout & LFB_BYTES ? __builtin_bswap16((uint16_t)v) : v;
            for (unsigned format = 0; format <= 2; ++format) {
                p.format = format;
                ND2LfbSample s = nd2_lfb_decode(&p, v);
                unsigned value = s.rgb | (s.alpha << 24);
                assert(lfb_rgba_decode(stream, layout, format, p.alpha) == value);
                unsigned encoded = lfb_rgba_encode(value, layout, format);
                if (format == 1) {
                    unsigned unused = layout & 2 ? 1u : 0x8000u;
                    if (layout & LFB_BYTES) unused = __builtin_bswap16((uint16_t)unused);
                    assert(encoded == (stream & ~unused));
                } else assert(encoded == stream);
            }
            unsigned word = v | ((65535u-v) << 16);
            stream = lfb_shuffle32(word, layout);
            for (unsigned format = 4; format <= 5; ++format) {
                p.format = format;
                ND2LfbSample s = nd2_lfb_decode(&p, word);
                unsigned value = s.rgb | (s.alpha << 24);
                assert(lfb_rgba_decode(stream, layout, format, p.alpha) == value);
                unsigned significant = format == 5 ? ~0u : layout & 2 ? 0xffffff00u : 0xffffffu;
                assert(lfb_rgba_encode(value, layout, format) == lfb_shuffle32(word & significant, layout));
            }
        }
    }
    puts("Glide 3: all 16 LFB layouts with 565, 555, 1555, 888 and 8888 on ARGB pages OK");
}

static void check_aux32_read(void)
{
    uint32_t src[256], v;
    unsigned char buf[4 * 256 + 2] = { 0xb5 };
    buf[sizeof buf - 1] = 0x9e;
    for (uint32_t i = 0; i < 65536; ++i) {
        for (unsigned s = 0; s < 256; ++s)
            src[s] = (i << 16) | ((255 - s) << 8) | s;
        lfb_aux32_read(buf + 1, src, 256);
        for (unsigned s = 0; s < 256; ++s) {
            memcpy(&v, buf + 1 + s * 4, 4);
            assert((v & 0xffffff) == (i * 256 + 255 - s) && (v >> 24) == s);
        }
        assert(buf[0] == 0xb5 && buf[sizeof buf - 1] == 0x9e);
    }
    puts("Glide 3: all 24-bit depths and 256 stencil values on unaligned AUX reads OK");
}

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

static void check_rle(void)
{
    // The second run crosses the row boundary. Red and white have
    // their high bit set, which must not spill into the count word.
    const uint16_t input[] = {0xf800,0xf800,0x001f,0x001f,0x001f,0xffff};
    const uint32_t packets[] = {0x0002f800,0x0003001f,0x0001ffff};
    uint8_t raw[sizeof input+4], encoded[sizeof packets+8];
    uint16_t restored[6];
    for (unsigned a = 0; a < 4; ++a) {
        memcpy(raw+a, input, sizeof input);
        memset(encoded, 0x77, sizeof encoded);
        uint8_t *data = encoded+1+a;
        assert(lfb_encode_rle16(NULL, raw+a, 3, 2) == (int)sizeof packets);
        assert(lfb_encode_rle16(data, raw+a, 3, 2) == (int)sizeof packets);
        assert(data[-1] == 0x77 && data[sizeof packets] == 0x77);
        assert(!memcmp(data, packets, sizeof packets));
        assert(!lfb_expand_rle16(restored, 6, data, 2));
        assert(lfb_expand_rle16(restored, 6, data, 3));
        assert(!memcmp(input, restored, sizeof input));
    }
    assert(!lfb_encode_rle16(NULL, raw, 0, 1));
    assert(!lfb_encode_rle16(NULL, NULL, 1, 1));
    assert(!lfb_encode_rle16(NULL, raw, UINT32_MAX, UINT32_MAX));
    assert(!lfb_encode_rle16(NULL, raw, 1, INT32_MAX/4+1));
    // The caller supplies a record limit, not an encoded size.
    // Stop at five pixels without reading the next complete run.
    restored[5] = 0x1234;
    assert(lfb_expand_rle16(restored, 5, packets, 3) && restored[5] == 0x1234);
    assert(!lfb_expand_rle16(restored, 4, packets, 3));
    const uint32_t ignored[] = {0xffff0823,0x80000000,0x0006fffe};
    assert(!lfb_expand_rle16(restored, 6, ignored, 2));
    assert(lfb_expand_rle16(restored, 6, ignored, 3));
    for (unsigned i = 0; i < 6; ++i) assert(restored[i] == 0xfffe);
    assert(!lfb_expand_rle16(restored, 6, (uint32_t[]){0,0x0006f800}, 2));

    enum { COUNT = 65536 };
    static uint16_t pixels[COUNT], copy[COUNT];
    static uint32_t pairs[COUNT];
    for (unsigned i = 0; i < COUNT; ++i) pixels[i] = 0x8001;
    assert(lfb_encode_rle16(pairs, pixels, 256, 256) == 12);
    assert(pairs[0] == 0x7fff8001 && pairs[1] == 0x7fff8001 && pairs[2] == 0x00028001);
    assert(lfb_expand_rle16(copy, COUNT, pairs, 3) && !memcmp(copy, pixels, sizeof copy));
    for (unsigned i = 0; i < COUNT; ++i) pixels[i] = (uint16_t)i;
    assert(lfb_encode_rle16(NULL, pixels, 256, 256) == 4 * COUNT);
    assert(lfb_encode_rle16(pairs, pixels, 256, 256) == 4 * COUNT);
    for (unsigned i = 0; i < COUNT; ++i) assert(pairs[i] == 65536+i);
    assert(lfb_expand_rle16(copy, COUNT, pairs, COUNT) && !memcmp(copy, pixels, sizeof copy));
    puts("Glide RLE16: all 65536 colours, unaligned rows, signed runs and size queries OK");
}

int main(void)
{
    check_rle();
    check_mapping();
    check_channels();
    check_rgba();
    check_pair32();
    check_aux32_read();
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
