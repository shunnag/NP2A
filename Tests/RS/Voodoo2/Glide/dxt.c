/* Glide 3 DXT block packing, coverage, alpha codes and split chains.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define RS_GLIDE3 1
#include "dxt.h"

static void layout(unsigned kind, int aspect, int large, int small, unsigned mask)
{
    Texture2 t = {small, large, aspect, ARGB_CMP_DXT1 + kind-1, NULL};
    Layout l;
    unsigned total = mip_layout(&l, &t, mask), input = 0, memory = 0;
    assert(dxt_kind(t.format) == kind);
    for (int i = large; i <= small; ++i) {
        unsigned w = 256 >> (i + (aspect > 3 ? aspect-3 : 0));
        unsigned h = 256 >> (i + (aspect < 3 ? 3-aspect : 0));
        if (!w) w = 1;
        if (!h) h = 1;
        unsigned bx = (w+3)/4, by = (h+3)/4;
        unsigned packed = bx * by * (kind == 1 ? 8 : 16);
        unsigned bytes = (kind == 1 ? (w+7)/8 : bx) * by * 16;
        const Mip *m = l.level + (i-large);
        assert(m->width == w && m->height == h && m->input == input);
        assert(m->row * m->rows == packed && m->footprint == bytes && m->rows == by * 4);
        input += packed;
        if (mask & (1u << (i&1))) {
            assert(m->offset == memory);
            memory += bytes;
        } else assert(m->offset == ABSENT_MIP);
    }
    assert(total == memory);
}

static void pixels(unsigned kind, unsigned w, unsigned h, int ratio)
{
    // The row gap in narrow DXT1 levels and the destination padding
    // have a distinct colour. Allocate no extra bytes after either.
    unsigned bw = (w+3)/4, bh = (h+3)/4;
    unsigned pitch = (kind == 1 ? (w+7)/8 : bw) * 16;
    unsigned width = ratio < 0 ? w/2 : ratio > 0 ? w*2 : w;
    unsigned height = ratio < 0 ? h/2 : ratio > 0 ? h*2 : h;
    if (!width) width = 1;
    if (!height) height = 1;
    Mip src = {.width=w, .height=h, .row=bw*(kind == 1 ? 2 : 4)};
    Mip dst = {.width=width, .height=height};
    unsigned size = pitch * bh;
    uint8_t *raw = malloc(size+1);
    uint32_t *out = malloc(4*(width+1)*height);
    assert(raw && out);
    memset(raw, 0xcd, size+1);
    static const uint32_t rgb[] = {0xff0000,0xff,0xaa0055,0x5500aa};
    static const unsigned alpha[2][8] = {{255,0,219,182,146,109,73,36}, {0,255,51,102,153,204,0,255}};
    for (unsigned y = 0; y < bh; ++y) for (unsigned x = 0; x < bw; ++x) {
        uint32_t block[4] = {0,0,0x001ff800,0};
        unsigned d = (x+y)&1;
        uint64_t bits = d ? 0xff00 : 0xff;
        for (unsigned i = 0; i < 16; ++i) {
            block[3] |= ((i + 2*y + x) & 3u) << (2*i);
            bits |= (uint64_t)(i&7) << (16 + 3*i);
        }
        if (kind > 3) memcpy(block, &bits, 8);
        else { block[0] = 0x76543210; block[1] = 0xfedcba98; }
        unsigned bytes = kind == 1 ? 8 : 16;
        if (kind == 1 && w <= 4) {
            assert(dxt_offset(&src, 4*y) == y*pitch);
            assert(dxt_offset(&src, 4*y+3) == y*pitch+6);
        }
        memcpy(raw + 1 + y*pitch + x*bytes, block + (kind == 1 ? 2 : 0), bytes);
    }
    for (unsigned keyed = 0; keyed < 2; ++keyed) {
        memset(out, 0x42, 4*(width+1)*height);
        TexChroma red = {tex_chroma_range(0,0xff0000,0xff0000),keyed};
        dxt_upload(kind, raw+1, &src, &dst, out, width+1, red);
        for (unsigned j = 0; j < height; ++j) {
            for (unsigned i = 0; i < width; ++i) {
                unsigned x = i*w/width, y = j*h/height;
                unsigned k = (y%4)*4 + x%4;
                unsigned index = (k + 2*(y/4) + x/4) & 3;
                unsigned a = kind == 1 ? 255 : kind <= 3 ? 17*k : alpha[((x/4)+(y/4))&1][k&7];
                unsigned expected = keyed && !index ? 0 : (a<<24) | rgb[index];
                assert(out[j*(width+1)+i] == expected);
            }
            assert(out[j*(width+1)+width] == 0x42424242);
        }
    }
    free(raw);
    free(out);
}

int main(void)
{
    assert(!dxt_kind(0x15) && !dxt_kind(0x1b) && !dxt_kind(~0u));
    for (unsigned kind = 1; kind <= 5; ++kind) {
        for (int a = 0; a <= 6; ++a)
            for (int i = 0; i < 9; ++i)
                for (int j = i; j < 9; ++j)
                    for (unsigned mask = 1; mask <= 3; ++mask)
                        layout(kind,a,i,j,mask);
        for (unsigned w = 1; w <= 32; w *= 2)
            for (unsigned h = 1; h <= 32; h *= 2)
                for (int ratio = -1; ratio <= 1; ++ratio)
                    pixels(kind,w,h,ratio);
    }
    // Reversed endpoints select transparent black only in DXT1.
    assert(rs8_decode_block(1,0,0,0xffff0000,3,0) == 0);
    assert(rs8_decode_block(1,0,0,0xffff0000,2,0) == 0xff7f7f7f);
    assert(rs8_decode_block(3,15,0,0xffff0000,3,0) == 0xffaaaaaa);
    puts("Glide 3 DXT1-5: 4725 layouts, 1080 cropped and keyed uploads OK");
    return 0;
}
