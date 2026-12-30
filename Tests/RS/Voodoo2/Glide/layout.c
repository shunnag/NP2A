/* Check the Win32 adapter's packed download versus its virtual TMU.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define RS_GLIDE3 1
#include "layout.h"
#include "ncc.h"
#include "palette.h"
#include "fog.h"
#include "gamma.h"
#include "lod.h"
#include "fifo.h"
#include <limits.h>

static void test_fifo(void)
{
    for (unsigned i = 0; i <= 65535; ++i) {
        uint32_t status = glide_fifo_status(i);
        assert((status & 63) == 63 && !(status & ~0x0ffff23fu));
        assert(!!(status & 512) == (i != 0));
        assert(((status >> 12) & 65535) == 65535 - i);
        assert(glide_fifo_used(status | 0xf0000dc0u) == i);
        assert(glide_fifo_expanded(i) == i * 256 + i / 256);
        assert(!glide_fifo_needs_room(i, -1) && !glide_fifo_needs_room(i, INT_MIN));
        assert(glide_fifo_needs_room(i, INT_MAX));
        assert(glide_fifo_needs_room(i, 0) == (i < 4));
        if (i >= 4) {
            assert(!glide_fifo_needs_room(i, (int)i - 4));
            assert(glide_fifo_needs_room(i, (int)i - 3));
        }
    }
    puts("Glide: 65536 FIFO levels, packet headers and signed reservations OK");
}

static void test_palette6(void)
{
    for (unsigned n = 0; n < 256; ++n) for (unsigned channel = 0; channel < 4; ++channel) {
        unsigned value = n / 4;
        unsigned word = value << (6 * channel);
        unsigned expected = value * 4 + value / 16;
        assert(palette_pack6(n << (8 * channel)) == word);
        assert(palette_expand6(word) == expected << (8 * channel));
    }
    assert(palette_pack6(0xff834323) == 0xfe0408);
    assert(palette_expand6(0xfe0408) == 0xff824120);
    assert(palette_expand6(0xffffff) == 0xffffffffu);
}

static void test_ncc_tables(void)
{
    static const int delta[8][3] = {
        {-256, 255, -1}, {91, -125, 200}, {-9, 40, -203}, {37, 0, 12},
        {255, -256, 1}, {-63, 68, 78}, {26, -25, 5}, {-32, 21, -9}
    };
    NccTable table = {0};
    for (unsigned n = 0; n < 16; ++n) table.packed[n/4] |= (n * 17u) << (8 * (n%4));
    for (unsigned k = 0; k < 8; ++k) for (unsigned c = 0; c < 3; ++c)
        table.packed[k+4] |= ((unsigned)delta[k][c] & 511) << (18 - c*9);
    unsigned char raw[1 + sizeof table];
    memcpy(raw+1, &table, sizeof table);
    NccLookup lut = {0}, half = {0};
    assert(ncc_update(&lut, raw+1, 0, 11));
    assert(ncc_update(&half, raw+1, 5, 11));
    assert(ncc_update(&half, raw+1, 0, 4));
    assert(!memcmp(&half, &lut, sizeof lut));
    for (unsigned n = 0; n < 256; ++n) {
        uint32_t color = 0;
        for (unsigned c = 0; c < 3; ++c) {
            int a = (int)(n/16) * 17 + delta[n/4%4][c] + delta[4 + n%4][c];
            color = color * 256 + (a < 0 ? 0 : a > 255 ? 255 : a);
        }
        assert(ncc_texel(&lut, n, 0) == (0xff000000 | color));
        for (unsigned a = 0; a < 256; ++a)
            assert(ncc_texel(&lut, a*256+n, 1) == ((a << 24) | color));
    }
    memset(&table, 0, sizeof table);
    assert(!ncc_update(&lut, NULL, 0, 11));
    assert(!ncc_update(&lut, &table, -1, 0));
    assert(!ncc_update(&lut, &table, 3, 2));
    assert(!ncc_update(&lut, &table, 0, 12));
    assert(!memcmp(&half, &lut, sizeof lut));
    assert(ncc_update(&lut, &table, 0, 11));
    assert(!ncc_texel(&lut, 0xef, 1));
    puts("Glide NCC: all 256 YIQ and 65536 AYIQ texels, signed deltas and split downloads OK");
}

static void test_resolutions(void)
{
    // Check the published Glide numbers independently of the miniport table.
    static const unsigned sizes[][2] = {
        {320, 200}, {320, 240}, {400, 256}, {512, 384},
        {640, 200}, {640, 350}, {640, 400}, {640, 480},
        {800, 600}, {960, 720}, {856, 480}, {512, 256},
        {1024, 768}, {0, 0}, {0, 0}, {400, 300}
    };
    unsigned w, h;
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; ++i) {
        w = h = 0;
        assert(resolution(i, &w, &h) == (sizes[i][0] != 0));
        assert(w == sizes[i][0] && h == sizes[i][1]);
    }
    assert(!resolution(16, &w, &h) && !resolution(0xff, &w, &h));
    assert(!resolution(~0u, &w, &h));
}

static void test_lod_state(void)
{
    unsigned stored = glide_detail(0xe2, -1, 3, .5f);
    assert(stored == 0xff7fe2);
    assert(glide_detail(stored, -33, 0, 1) == stored);
    assert(glide_detail(stored, 32, 0, 1) == stored);
    assert(glide_detail(stored, 1, 8, 1) == stored);
    assert(glide_detail(stored, 1, 0, -1) == stored);
    assert(glide_detail(stored, 1, 0, NAN) == stored);
    assert(glide_detail(stored, 1, 0, INFINITY) == stored);
    assert(glide_detail(stored, -32, 7, 1) == 0x1e0ffe2);
    assert(glide_bias(stored, .25f) == 0xff7f06);
    assert(glide_detail(stored, 0, 0, 0) == 0xe2);
    for (unsigned mode = 0; mode < 4; ++mode) {
        assert(glide_bias(mode, NAN) == mode);
        assert(glide_lod(glide_bias(mode, -10000.f)) == -8.f);
        assert(glide_lod(glide_bias(mode, 10000.f)) == 7.75f);
        for (int q = -32; q < 32; ++q) {
            unsigned word = glide_bias(mode, .25f * q);
            assert(glide_lod(word) == .25f * q && (word & 3) == mode);
            assert(glide_bias(word, .25f * q - .12f) == word);
            assert(glide_bias(word, .25f * q + .12f) == word);
            assert(glide_selector(word) == (mode == 1 ? 1u : mode == 3 ? 2u : 0u));
        }
    }
    puts("Glide 2/3: 64 signed TMU offsets, four filter modes and quarter-level rounding OK");
}

static void test_gamma_tables(void)
{
    assert(!gamma_valid(NAN) && !gamma_valid(INFINITY) && !gamma_valid(0) && !gamma_valid(-1));
    for (unsigned k = 1; k <= 512; ++k) {
        float value = k / 64.f;
        uint8_t points[32];
        uint16_t table[256];
        assert(gamma_valid(value));
        gamma_curve(points, value);
        gamma_expand(table, points);
        for (unsigned i = 0; i < 32; ++i) {
            unsigned sample = (unsigned)(255 * pow(8*i/255., 1./value) + .5);
            assert(sample == points[i] && table[i*8] == 257*sample);
        }
        for (unsigned i = 1; i < 256; ++i) {
            assert(table[i] >= table[i-1] && !(table[i]%257));
            if (value == 1.f) assert(table[i] == i*257);
        }
        assert(table[0] == 0 && table[255] == 65535);
    }
    puts("Glide 2/3: 16384 gamma control points and 512 interpolated tables OK");
}

static void test_fog_tables(void)
{
    uint8_t storage[66] = {31}, *ramp = storage + 1;
    storage[65] = 87;
    fog_linear(ramp, 1, 3);
    assert(ramp[0] == 0 && ramp[4] == 127 && ramp[8] == 255);
    // Compare the freestanding guest implementation with the host
    // math library from well below visible density through saturation.
    for (int power = -160; power <= 24; ++power) {
        float density = exp2f(power * .25f);
        for (int squared = 0; squared <= 1; ++squared) {
            fog_exp(ramp, density, squared);
            double end = (double)density * 52428.8f;
            double limit = -expm1(squared ? -end*end : -end);
            for (int i = 0; i < 64; ++i) {
                float w = ldexpf(8.f, i / 4) / (8 - i % 4);
                double d = (double)density * w;
                double value = -expm1(squared ? -d*d : -d);
                assert(fabs(value - fog_coverage(d, squared)) <= value * 1e-13);
                float scaled = (float)(value / limit);
                assert(ramp[i] == (uint8_t)(scaled * 255.f));
                if (i) assert(ramp[i] >= ramp[i - 1]);
            }
            assert(ramp[63] == 255);
        }
    }
    fog_exp(ramp, 0, 0);
    fog_exp(ramp, NAN, 1);
    fog_exp(ramp, -1, 1);
    fog_linear(ramp, 1, 1);
    for (int i = 0; i < 64; ++i) assert(!ramp[i]);
    assert(storage[0] == 31 && storage[65] == 87);
}

static void chain(int a, int begin, int end, int format, unsigned stride, unsigned mask)
{
    Texture2 t = {end, begin, a, format, NULL};
    Layout l = {0};
    unsigned actual = mip_layout(&l, &t, mask);
    unsigned host = 0, ram = 0;
    for (int i = begin; i <= end; ++i) {
        unsigned size = 256u >> i;
        unsigned ratio = (a >= 3) ? (1u << (a - 3)) : (1u << (3 - a));
        unsigned short_axis = size < ratio ? 1 : size / ratio;
        unsigned w = a > 3 ? short_axis : size;
        unsigned h = a < 3 ? short_axis : size;
        Mip m = l.level[i - begin];
        assert(m.input == host && m.row == w * stride && m.rows == h && m.height == h && m.width == w);
        host += w * h * stride;
        if (((i % 2) ? 2 : 1) & mask) {
            assert(m.offset == ram);
            unsigned span = size == 1 ? 4 : short_axis < 2 ? 2 * size : short_axis * size;
            assert(m.footprint == span * stride);
            ram += span * stride;
        } else assert(m.offset == ABSENT_MIP);
        if (actual) {
            const Mip *s = sampled_mip(&l, i - begin);
            int chosen = i;
            if (!(mask & (i % 2 ? 2u : 1u))) chosen += i == end ? -1 : 1;
            assert(s == &l.level[chosen - begin]);
            assert(s->offset != ABSENT_MIP && s->offset + s->row * s->height <= actual);
            assert(mip_coordinate(w - 1, s->width, w) < s->width);
            assert(mip_coordinate(h - 1, s->height, h) < s->height);
        }
    }
    assert(actual == ((ram + 7u) / 8u) * 8u && actual <= MEM_BYTES);
}

int main(void)
{
    test_fifo();
    test_resolutions();
    test_ncc_tables();
    test_palette6();
    test_fog_tables();
    test_gamma_tables();
    test_lod_state();
    static const int formats[] = {RGB332, YIQ422, A8, I8, AI44, PAL8, ARGB8332, AYIQ8422, RGB565,
                                  ARGB1555, ARGB4444, AI88, AP88, ARGB8888};
    unsigned cases = 0;
    for (unsigned f = 0; f < sizeof formats / sizeof *formats; ++f)
        for (int a = 0; a <= 6; ++a)
            for (int first = 0; first < 9; ++first)
                for (int last = first; last < 9; ++last)
                    for (unsigned mask = 1; mask <= 3; ++mask) {
                        unsigned bytes = formats[f] == ARGB8888 ? 4 : formats[f] < 8 ? 1 : 2;
                        chain(a, first, last, formats[f], bytes, mask);
                        ++cases;
                    }
    Layout l;
    Texture2 t = {8, 0, 3, RGB565, NULL};
    assert(mip_layout(&l, &t, 3) == 174768);
    assert(!mip_layout(NULL, &t, 3) && !mip_layout(&l, NULL, 3));
    assert(!mip_layout(&l, &t, 0) && !mip_layout(&l, &t, 4));
    t.format = ARGB8888;
    assert(mip_layout(&l, &t, 3) == 349536);
    assert(!color_bytes(ARGB_CMP_FXT1) && !color_bytes(0x1b));
    t.format = 0x1b;
    assert(!mip_layout(&l, &t, 3));
    t.format = 15;
    assert(!mip_layout(&l, &t, 3));
    t.format = RGB565;
    t.large = -1;
    assert(!mip_layout(&l, &t, 3));
    t.large = 7;
    t.small = 6;
    assert(!mip_layout(&l, &t, 3));
    t.small = 9;
    assert(!mip_layout(&l, &t, 3));
    t.small = 8;
    t.aspect = -1;
    assert(!mip_layout(&l, &t, 3));
    assert(pack_color(0, 0xab123456) == 0xab123456);
    assert(pack_color(1, 0xab563412) == 0xab123456);
    assert(pack_color(2, 0x123456ab) == 0xab123456);
    assert(pack_color(3, 0x563412ab) == 0xab123456);
    assert(pixel565(0xff8000) == 0xfc00);
    assert(!component(NAN) && component(INFINITY) == 255 && component(-INFINITY) == 0);
    assert(!depth_w(1.f) && depth_w(.5f) == 4096 && depth_w(.25f) == 8192);
    assert(depth_w(0.f) == 65535 && depth_w(1.f / 65536.f) == 65535);
    uint8_t table[64];
    for (unsigned i = 0; i < 64; ++i) table[i] = (uint8_t)(4 * i);
    for (unsigned i = 0; i < 64; ++i) {
        assert(fog_w(i) < fog_w(i+1));
        assert(table_fog(table, 1.f / fog_w(i)) == i * 4);
    }
    assert(table_fog(table, NAN) == 252 && table_fog(table, INFINITY) == 0);
    assert(table_fog(table, 0.9375f) == 2);
    printf("Glide: %u mip layouts, format conversion, W and fog tables OK\n", cases);
}
