// Compression with arbitrary row padding, edge blocks and unaligned buffers.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../OpenGL/s3tc.h"

static unsigned check(unsigned kind, unsigned channels, unsigned w, unsigned h)
{
    uint8_t data[10*43], blocks[3*61], rgba[4];
    unsigned n = 0;
    const unsigned size = kind == 1 ? 8 : 16;
    const unsigned row = w*channels+3, stride = (w+3)/4*size+5;
    memset(data, 0xab, sizeof data);
    memset(blocks, 0xcd, sizeof blocks);
    for (unsigned y = 0; y < h; ++y) {
        for (unsigned x = 0; x < w; ++x) {
            uint8_t *p = data + 1 + y*row + x*channels;
            p[0] = ((x/4+y/4) & 1) ? 255 : 0;
            p[1] = (x+y)%2 ? 255 : 0;
            p[2] = 255 - p[0];
            if (channels == 4) p[3] = (uint8_t)(17*(4*(y%4)+x%4));
        }
    }
    rs_s3_compress(kind, channels, w, h, data+1, row, blocks+1, stride);
    assert(blocks[0] == 0xcd);
    for (unsigned y = 0; y < (h+3)/4; ++y)
        for (unsigned i = stride-5; i < stride; ++i)
            assert(blocks[1 + y*stride + i] == 0xcd);
    for (unsigned y = 0; y < h; ++y) {
        for (unsigned x = 0; x < w; ++x) {
            const uint8_t *p = data + 1 + y*row + x*channels;
            rs_s3_fetch(kind, channels, blocks+1+y/4*stride, w, x, y%4, rgba);
            unsigned alpha = channels == 3 ? 255 : kind == 1 ? (p[3] >= 128 ? 255 : 0) : p[3];
            if (kind == 5) assert(alpha+18 >= rgba[3] && rgba[3]+18u >= alpha);
            else assert(rgba[3] == alpha);
            if (kind == 1 && !alpha) assert(!(rgba[0] | rgba[1] | rgba[2]));
            else assert(!memcmp(p, rgba, 3));
            ++n;
        }
    }
    return n;
}

int main(void)
{
    uint8_t blocks[16] = {0}, rgba[4];
    memset(blocks+4, 255, 4);
    rs_s3_fetch(1, 3, blocks, 4, 0, 0, rgba);
    assert(rgba[3] == 255 && !(rgba[0] | rgba[1] | rgba[2]));
    rs_s3_fetch(1, 4, blocks, 4, 0, 0, rgba);
    assert(!rgba[3]);
    unsigned count = 0;
    for (unsigned w = 1; w <= 9; ++w)
        for (unsigned h = 1; h <= 9; ++h)
            count += check(1,3,w,h) + check(1,4,w,h) + check(3,4,w,h) + check(5,4,w,h);
    printf("MesaFX S3TC: %u round-trip samples\n", count);
    return 0;
}
