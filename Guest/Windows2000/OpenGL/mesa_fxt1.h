/* MesaFX supplies the quantizer. Keep partial tiles in their original
 * positions, and use the Glide decoder for readback and software spans.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "../Glide/fxt1block.h"

int fxt1_encode(GLcontext *ctx, unsigned width, unsigned height, int format,
                const void *source, int row, void *dest, int stride)
{
    const unsigned components = format == GL_RGB ? 3 : 4;
    (void)ctx;
    for (unsigned y = 0; y < height; y += 4) {
        for (unsigned x = 0; x < width; x += 8) {
            unsigned char tile[4][8*4];
            const unsigned char *lines[4];
            for (unsigned j = 0; j < 4; ++j) {
                unsigned sy = y+j < height ? y+j : height-1;
                const unsigned char *p = (const unsigned char *)source + (int)sy*row + x*components;
                unsigned n = width-x < 8 ? width-x : 8;
                if (n < 8) {
                    memcpy(tile[j], p, n*components);
                    for (unsigned i = n; i < 8; ++i)
                        memcpy(tile[j]+i*components, p+(n-1)*components, components);
                    p = tile[j];
                }
                lines[j] = p;
            }
            unsigned char *block = (unsigned char *)dest + y/4*stride + x/8*16;
            fxt1_quantize((unsigned long *)block, lines, components);
        }
    }
    return 0;
}

void fxt1_decode_1(const void *image, int width, int x, int y, unsigned char *rgba)
{
    const uint8_t *p = (const uint8_t *)image + ((y/4)*((width+7)/8) + x/8)*16;
    uint32_t out[32];
    fxt1_decode(p, out);
    unsigned c = out[(y & 3)*8 + (x & 7)];
    rgba[0] = (uint8_t)(c >> 16);
    rgba[1] = (uint8_t)(c >> 8);
    rgba[2] = (uint8_t)c;
    rgba[3] = (uint8_t)(c >> 24);
}
