/* Check Glide 3 log2 input, hardware parity and 25-bit virtual TMU registers.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define RS_GLIDE3 1
#include "multibase.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>

static unsigned at_least(unsigned n, unsigned low) { return n < low ? low : n; }

static void check_chain(int top, int end, int aspect, int fmt, unsigned mask)
{
    Texture2 t = {end, top, aspect, fmt, NULL};
    Layout l = {0};
    unsigned actual = mip_layout3(&l, &t, mask);
    assert(l.count == (unsigned)(top - end + 1) && l.count <= 12);
    assert(l.mask == mask && l.format == (unsigned)fmt && l.aspect == (unsigned)(3 - aspect));
    unsigned packed = 0, ram = 0;
    for (int exp = top; exp >= end; --exp) {
        unsigned i = top - exp, edge = 1u << exp;
        unsigned w = aspect < 0 ? at_least(edge >> -aspect, 1) : edge;
        unsigned h = aspect > 0 ? at_least(edge >> aspect, 1) : edge;
        const Mip *m = l.level + i;
        assert(m->width == w && m->height == h && m->input == packed);
        unsigned row, rows, bytes;
        if (fmt == ARGB_CMP_FXT1 || fmt == ARGB_CMP_DXT1 || fmt == ARGB_CMP_DXT5) {
            unsigned bx = fmt == ARGB_CMP_FXT1 ? 8 : 4;
            unsigned size = fmt == ARGB_CMP_DXT1 ? 8 : 16;
            row = ((w + bx - 1) / bx) * (size / 4);
            rows = ((h + 3) / 4) * 4;
            bytes = at_least(row, 4) * rows;
        } else {
            unsigned stride = fmt == PAL8 ? 1 : fmt == ARGB8888 || fmt == AYUV_444 ? 4 : 2;
            row = (fmt == YUYV_422 ? at_least(w, 2) : w) * stride;
            rows = h;
            bytes = at_least(w, 2) * at_least(h, 2) * stride;
        }
        assert(m->row == row && m->rows == rows && m->footprint == bytes);
        packed += row * rows;
        unsigned lod = (top > 8 ? 11 : 8) - exp;
        assert(((l.large & 15) + i) == lod);
        assert(texture_fragment(l.large + i) == (lod < 3 ? lod : 3));
        int selected = !!(mask & (exp % 2 ? 2u : 1u));
        assert(selected == !!(mip_parity3(&l) & (lod % 2 ? 2u : 1u)));
        if (selected) {
            assert(m->offset == ram);
            ram += bytes;
        } else assert(m->offset == ABSENT_MIP);
        if (actual) {
            const Mip *s = sampled_mip(&l, i);
            int chosen = selected ? exp : exp > end ? exp-1 : exp+1;
            assert(s == l.level + (top-chosen));
            assert(s->offset != ABSENT_MIP && s->offset + s->footprint <= actual);
            assert(mip_coordinate(w-1, s->width, w) < s->width);
            assert(mip_coordinate(h-1, s->height, h) < s->height);
        }
    }
    assert(actual == (ram + 7) / 8 * 8 && actual <= 2 * MEM_BYTES);
    if (!actual) return;
    TexSpan shared = texture_window(1, 1);
    TexBases bases = {0};
    TexMap map;
    unsigned last = shared.bytes - actual;
    assert(texture_map(shared, &map, &l, last, &bases));
    assert(mip_memory_address(&map, actual-1) == shared.bytes-1);
    assert(!texture_map(shared, &map, &l, last+1, &bases));
    assert(texture_map(texture_window(0, 0), &map, &l, 0, &bases) == (actual <= MEM_BYTES));
}

static void split(void)
{
    enum { MB = 1u << 20 };
    TexSpan joined = texture_window(1, 1), local = texture_window(1, 0);
    assert(joined.bytes == 32 * MB && local.bytes == 16 * MB);
    Texture2 info = {0, 11, 0, ARGB8888, NULL};
    Layout l;
    assert(mip_layout3(&l, &info, 3) == 22369632u);
    TexBases b = {{26*MB+1, 31*MB+1, 18*MB+1}, 1}, copy;
    TexMap map;
    SavedBases encoded;
    assert(save_bases(&encoded, &b) && encoded.enabled == 15);
    assert(!restore_bases(local, &copy, &encoded));
    assert(restore_bases(joined, &copy, &encoded));
    assert(texture_map(joined, &map, &l, 0, &copy) && map.count == 4);
    assert(mip_memory_address(&map, 16*MB-1) == 16*MB-1);
    assert(mip_memory_address(&map, 16*MB) == 26*MB);
    assert(mip_memory_address(&map, 20*MB) == 31*MB);
    assert(mip_memory_address(&map, 21*MB) == 18*MB);
    for (unsigned i = 0; i < 4; ++i) {
        unsigned end = joined.bytes - map.span[i].bytes;
        assert(fragment_address(joined, &l, i, end));
        assert(!fragment_address(joined, &l, i, end+8));
        assert(!fragment_address(joined, &l, i, end-1));
        assert(!fragment_address(joined, &l, i, UINT_MAX-7));
    }
    encoded.enabled |= 16;
    assert(!restore_bases(joined, &copy, &encoded));
    for (unsigned bits = 0; bits < 16; ++bits) {
        b.enabled = bits & 1;
        for (unsigned i = 0; i < 3; ++i)
            b.next[i] = bits & (2u << i) ? 32*MB-7 : i*8+1;
        assert(save_bases(&encoded, &b) && encoded.enabled == bits);
        assert(restore_bases(joined, &copy, &encoded) && copy.enabled == b.enabled);
        for (unsigned i = 0; i < 3; ++i) assert(copy.next[i] == b.next[i]);
    }
}

static void check_extents(void)
{
    // Build the bounding box from the tail back up to the root.
    static const unsigned sizes[] = {8, 8, 8, 8, 8, 8, 8, 0, 16, 16, 16, 16, 16, 16, 16, 0, 0, 4, 32};
    unsigned cases = 0;
    for (int f = 0; f < (int)(sizeof sizes / sizeof *sizes); ++f) {
        if (!sizes[f]) continue;
        for (int a = -3; a <= 3; ++a)
            for (int s = 0; s <= 11; ++s) {
                unsigned w = 0, h = 0;
                for (int l = s; l <= 11; ++l) {
                    unsigned edge = 1u << l;
                    unsigned wi = at_least(a < 0 ? edge >> -a : edge, f == ARGB_CMP_FXT1 ? 8 : 1);
                    unsigned hi = at_least(a > 0 ? edge >> a : edge, f == ARGB_CMP_FXT1 ? 4 : 1);
                    if (edge <= 16 || edge == 128 || edge == 1024) {
                        w = at_least(w, wi);
                        h += hi;
                    } else {
                        w += wi;
                        h = at_least(h, hi);
                    }
                    Texture2 t = {s, l, a, f, NULL};
                    unsigned x = 0, y = 0, d = 0;
                    assert(surface_extent3(&t, &x, &y, &d));
                    assert(x == w && y == h && d == sizes[f]);
                    ++cases;
                }
            }
    }
    unsigned w = 1, h = 2, d = 3;
    Texture2 bad[] = {
        {-1, 2, 0, A8, NULL}, {0, 12, 0, A8, NULL}, {4, 3, 0, A8, NULL},
        {0, 8, INT_MIN, A8, NULL}, {0, 8, 4, A8, NULL}, {0, 8, 0, -1, NULL},
        {0, 8, 0, 7, NULL}, {0, 8, 0, 15, NULL}, {0, 8, 0, 16, NULL},
        {0, 8, 0, ARGB_CMP_DXT1, NULL}, {0, 8, 0, YUYV_422, NULL},
        {0, 8, 0, INT_MAX, NULL}
    };
    assert(!surface_extent3(NULL, &w, &h, &d));
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; ++i)
        assert(!surface_extent3(&bad[i], &w, &h, &d));
    Texture2 ok = {0, 11, 0, ARGB8888, NULL};
    assert(!surface_extent3(&ok, &w, &h, NULL));
    assert(w == 1 && h == 2 && d == 3);
    assert(surface_extent3(&ok, NULL, NULL, &d) && d == 32);
    assert(cases == 8736);
    printf("Glide 3 tiled surfaces: %u extents\n", cases);
}

int main(void)
{
    check_extents();
    unsigned count = 0;
    int formats[] = {RGB565, PAL8, ARGB8888, YUYV_422, AYUV_444, ARGB_CMP_FXT1,
                     ARGB_CMP_DXT1, ARGB_CMP_DXT5};
    for (unsigned f = 0; f < sizeof formats / sizeof *formats; ++f)
        for (int a = -3; a <= 3; ++a)
            for (int top = 0; top <= 11; ++top)
                for (int end = 0; end <= top; ++end)
                    for (unsigned mask = 1; mask <= 3; ++mask) {
                        check_chain(top, end, a, formats[f], mask);
                        ++count;
                    }
    Layout l;
    int bad[] = {-1, 12, 16, 27, INT_MAX, INT_MIN};
    for (unsigned i = 0; i < sizeof bad / sizeof *bad; ++i) {
        Texture2 t = {0, bad[i], 0, RGB565, NULL};
        assert(!mip_layout3(&l, &t, 3));
        t.large = 11;
        t.small = bad[i];
        assert(!mip_layout3(&l, &t, 3));
    }
    for (int k = 0; k <= 32; ++k) {
        Texture2 t = {k, k, 3, RGB565, NULL};
        assert(!!mip_layout(&l, &t, 3) == (k <= 8 || (k >= 16 && k <= 18)));
    }
    Texture2 t = {11, 10, 3, RGB565, NULL};
    assert(!mip_layout3(&l, &t, 3));
    t.small = 0;
    t.aspect = -4;
    assert(!mip_layout3(&l, &t, 3));
    assert(!mip_layout3(&l, NULL, 3));
    split();
    printf("Glide 3: %u log2 chains to 2048, parity, high TEXUMA registers OK\n", count);
    return 0;
}
