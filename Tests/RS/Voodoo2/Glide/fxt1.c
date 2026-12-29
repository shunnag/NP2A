/* Fixed 3DFX_texture_compression_FXT1 bit patterns, including odd
 * endpoints and both values of the first selector's high bit.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RS_GLIDE3 1
#include "fxt1.h"
#include "multibase.h"

static const uint8_t blocks[][16] = {
    {0x88,0xc6,0xfa,0x88,0xc6,0xfa,0x88,0xc6,0xfa,0x88,0xc6,0xfa,0x00,0xfc,0x0f,0x00}, // HI forward
    {0x77,0x39,0x05,0x77,0x39,0x05,0x77,0x39,0x05,0x77,0x39,0x05,0xe0,0x83,0xff,0x3f}, // HI reverse, bit 125 set
    {0xe4,0x39,0x4e,0x93,0xe4,0x39,0x4e,0x93,0x00,0x7c,0xf0,0xc1,0x07,0xe0,0xff,0x5f}, // CHROMA
    {0xe4,0x39,0x4e,0x93,0xe4,0x39,0x4e,0x93,0xeb,0x0c,0x7d,0x67,0x00,0x5f,0x3c,0x6c}, // ALPHA
    {0xe4,0x39,0x4e,0x93,0xe4,0x39,0x4e,0x93,0x00,0xfc,0xff,0xff,0x07,0xe0,0x43,0x70}, // ALPHA, interpolate
    {0xc6,0xc6,0xc6,0xc6,0xc6,0xc6,0xc6,0xc6,0x00,0x7c,0xf0,0x01,0xf8,0xff,0x03,0xa0}, // MIXED, selectors 2 1 0 3
    {0xe4,0x39,0x4e,0x93,0xe4,0x39,0x4e,0x93,0xe0,0x83,0x0f,0x00,0x00,0xff,0xff,0xdf}, // MIXED, transparent
    {0xe4,0x39,0x4e,0x93,0xe4,0x39,0x4e,0x93,0x82,0x48,0x90,0x13,0xf2,0xe1,0x47,0x81}, // MIXED, low bits 00
    {0xe4,0x39,0x4e,0x93,0xe4,0x39,0x4e,0x93,0x82,0x48,0x90,0x13,0xf2,0xe1,0x47,0xe1}, // MIXED, low bits 11
};

// HI has one eight-entry palette. All other entries list the left
// half followed by the right half, in selector order.
static const uint32_t colors[][8] = {
    {0xffff0000,0xffd5002b,0xffaa0055,0xff800080, 0xff5500aa,0xff2b00d5,0xff0000ff,0x00000000},
    {0xff00ff00,0xff2bff2b,0xff55ff55,0xff80ff80, 0xffaaffaa,0xffd5ffd5,0xffffffff,0x00000000},
    {0xffff0000,0xff00ff00,0xff0000ff,0xffffffff, 0xffff0000,0xff00ff00,0xff0000ff,0xffffffff},
    {0x1018395a,0x7b9cbdd6,0xc6ff0008,0x00000000, 0x1018395a,0x7b9cbdd6,0xc6ff0008,0x00000000},
    {0xffff0000,0xd6ff5555,0xadffaaaa,0x84ffffff, 0x000000ff,0x2c5555ff,0x58aaaaff,0x84ffffff},
    {0xffff0000,0xffaa5500,0xff55aa00,0xff00ff00, 0xffffff00,0xffaaaa55,0xff5555aa,0xff0000ff},
    {0xff00ff00,0xff007f7f,0xff0000ff,0x00000000, 0xffff0000,0xffff7f7f,0xffffffff,0x00000000},
    {0xff942010,0xff7b590b,0xff639205,0xff4acb00, 0xff08f342,0xff0bd081,0xff0dadc0,0xff108aff},
    {0xff942410,0xff7b5d0b,0xff639605,0xff4acf00, 0xff08f742,0xff0bd481,0xff0db1c0,0xff108eff},
};
enum { COUNT = sizeof blocks / sizeof *blocks };

static uint32_t expected(unsigned mode, unsigned x, unsigned y)
{
    unsigned slot = x % 4, half = x / 4;
    static const unsigned swapped[] = {2,1,0,3};
    if (mode < 2) {
        unsigned j = slot + (y % 2) * 4;
        return colors[mode][mode ? 7-j : j];
    }
    unsigned index = mode == 5 ? swapped[slot] : (slot + y) % 4;
    return colors[mode][4*half + index];
}

static void decode(void)
{
    uint32_t out[32];
    for (unsigned m = 0; m < COUNT; ++m) {
        // End each block at the allocation boundary under ASan.
        for (unsigned pad = 0; pad < 16; ++pad) {
            uint8_t *p = malloc(pad + 16);
            assert(p);
            memcpy(p + pad, blocks[m], 16);
            fxt1_decode(p + pad, out);
            for (unsigned j = 0; j < 32; ++j) assert(out[j] == expected(m, j % 8, j / 8));
            free(p);
        }
    }
}

static void upload(const Mip *src, const Mip *dst, unsigned key)
{
    unsigned bw = (src->width + 7) / 8, bh = (src->height + 3) / 4;
    unsigned pitch = dst->width + 3;
    uint8_t *p = malloc(src->footprint + 1);
    uint32_t *pixels = malloc(4 * pitch * dst->height);
    assert(p && pixels);
    for (unsigned n = 0; n < bw * bh; ++n)
        memcpy(p + 1 + n*16, blocks[(n + 2) % COUNT], 16);
    TexChroma red = {tex_chroma_range(0, 0xff0000, 0xff0000), key};
    memset(pixels, 0x55, 4 * pitch * dst->height);
    fxt1_upload(p + 1, src, dst, pixels, pitch, red);
    for (unsigned y = 0; y < dst->height; ++y) {
        unsigned v = y * src->height / dst->height;
        for (unsigned x = 0; x < dst->width; ++x) {
            unsigned u = x * src->width / dst->width;
            unsigned m = ((v/4)*bw + u/8 + 2) % COUNT;
            uint32_t c = expected(m, u % 8, v % 4);
            if (key && (c & 0xffffff) == 0xff0000) c = 0;
            assert(pixels[y*pitch+x] == c);
        }
        for (unsigned x = dst->width; x < pitch; ++x)
            assert(pixels[y*pitch+x] == 0x55555555);
    }
    free(pixels);
    free(p);
}

static void chain(int aspect, int first, int last, unsigned mask)
{
    Texture2 t = {last, first, aspect, ARGB_CMP_FXT1, NULL};
    Layout l;
    unsigned total = mip_layout(&l, &t, mask);
    unsigned host = 0, ram = 0;
    for (int i = first; i <= last; ++i) {
        unsigned size = 256u >> i;
        unsigned small = size >> abs(aspect - 3);
        if (!small) small = 1;
        unsigned w = aspect > 3 ? small : size, h = aspect < 3 ? small : size;
        const Mip *m = &l.level[i-first];
        unsigned bw = (w+7)/8, bh = (h+3)/4;
        assert(m->width == w && m->height == h && m->row == bw*4 && m->rows == bh*4);
        assert(m->input == host && m->footprint == bw*bh*16);
        host += bw * bh * 16;
        if (mask & (i % 2 ? 2 : 1)) {
            assert(m->offset == ram);
            ram += bw * bh * 16;
        } else assert(m->offset == ABSENT_MIP);
        if (first == 0 && last == 8)
            for (unsigned key = 0; key < 2; ++key)
                upload(sampled_mip(&l, i), m, key);
    }
    assert(total == ram);
    TexSpan local = texture_window(0, 0);
    TexMap map;
    TexBases bases = {0};
    assert(texture_map(local, &map, &l, MEM_BYTES - total, &bases) == (total != 0));
    if (!total) return;
    assert(mip_memory_address(&map, total-1) == MEM_BYTES-1);
    assert(!texture_map(local, &map, &l, MEM_BYTES - total + 1, &bases));
    bases = (TexBases){{0x10001, 0x20001, 0x30001}, 1};
    assert(texture_map(local, &map, &l, 0, &bases));
    unsigned tail = 0;
    for (unsigned i = 0; i < l.count; ++i) {
        const Mip *m = &l.level[i];
        if (m->offset == ABSENT_MIP) continue;
        unsigned lod = first + i;
        unsigned start = lod < 3 ? lod * 0x10000 : 0x30000 + tail;
        if (lod >= 3) tail += m->footprint;
        assert(mip_memory_address(&map, m->offset) == start);
        assert(mip_memory_address(&map, m->offset + m->footprint - 1) == start + m->footprint - 1);
    }
    assert(mip_memory_address(&map, total) == ABSENT_MIP);
    assert(fragment_address(local, &l, 3, MEM_BYTES - tail) == (tail != 0));
    if (tail) assert(!fragment_address(local, &l, 3, MEM_BYTES - tail + 8));
}

int main(void)
{
    decode();
    for (int aspect = 0; aspect <= 6; ++aspect)
        for (int i = 0; i <= 8; ++i)
            for (int j = i; j <= 8; ++j)
                for (unsigned mask = 1; mask <= 3; ++mask)
                    chain(aspect, i, j, mask);
    puts("Glide 3 FXT1: 9 blocks, 945 mip layouts, cropped and keyed uploads OK");
    return 0;
}
