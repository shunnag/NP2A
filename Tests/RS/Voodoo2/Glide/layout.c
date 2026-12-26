/* Check the Win32 adapter's packed download versus its virtual TMU.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "layout.h"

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
        assert(m.input == host && m.row == w * stride && m.height == h && m.width == w);
        host += w * h * stride;
        if (((i % 2) ? 2 : 1) & mask) {
            assert(m.offset == ram);
            unsigned span = size == 1 ? 4 : short_axis < 2 ? 2 * size : short_axis * size;
            ram += span * stride;
        } else assert(m.offset == ABSENT_MIP);
        if (actual) {
            const Mip *s = sampled_mip(&l, i - begin);
            assert(s->offset != ABSENT_MIP && s->offset + s->row * s->height <= actual);
            assert(mip_coordinate(w - 1, s->width, w) < s->width);
            assert(mip_coordinate(h - 1, s->height, h) < s->height);
        }
    }
    assert(actual == ((ram + 7u) / 8u) * 8u && actual <= MEM_BYTES);
}

int main(void)
{
    static const int formats[] = {RGB332, A8, I8, AI44, PAL8, ARGB8332, RGB565,
                                  ARGB1555, ARGB4444, AI88, AP88};
    unsigned cases = 0;
    for (unsigned f = 0; f < sizeof formats / sizeof *formats; ++f)
        for (int a = 0; a <= 6; ++a)
            for (int first = 0; first < 9; ++first)
                for (int last = first; last < 9; ++last)
                    for (unsigned mask = 1; mask <= 3; ++mask) {
                        chain(a, first, last, formats[f], f < 5 ? 1 : 2, mask);
                        ++cases;
                    }
    Layout l;
    Texture2 t = {8, 0, 3, RGB565, NULL};
    assert(mip_layout(&l, &t, 3) == 174768);
    assert(!mip_layout(NULL, &t, 3) && !mip_layout(&l, NULL, 3));
    assert(!mip_layout(&l, &t, 0) && !mip_layout(&l, &t, 4));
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
