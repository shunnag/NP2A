/* Pair-preserving mipmaps and software spans for MesaFX YCbCr.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../../../Guest/Windows2000/OpenGL/ycbcr.h"

static void reduce(unsigned w, unsigned h)
{
    unsigned width = w > 1 ? w/2 : 1, height = h > 1 ? h/2 : 1;
    uint8_t *input = malloc(w*h*2+1), *output = malloc(width*height*2+1);
    assert(input && output);
    output[0] = 43;
    // Start one byte into the allocation. Every right and bottom edge
    // touches the end of the object for at least one size.
    for (unsigned i = 0; i < w*h; ++i) {
        unsigned x = i%w, y = i/w;
        input[2*i+1] = (uint8_t)((x & 1 ? 180 : 14) + 8*(x/2%4) + 2*(y%4));
        input[2*i+2] = (uint8_t)(3*x+5*y);
    }
    rs_ycbcr_mip(w,h,input+1,width,height,output+1);
    assert(output[0] == 43);
    for (unsigned j = 0; j < height; ++j) {
        for (unsigned i = 0; i < width; ++i) {
            unsigned luma = 0, chroma = 0, ny = 0, nc = 0;
            // Each two output pixels share a chroma footprint in the source.
            unsigned start = (i/2)*4;
            for (unsigned y = 2*j; y < h && y < 2*j+2; ++y)
                for (unsigned x = start; x < w && x < start+4; ++x) {
                    if (x/2 == i) {
                        luma += input[2*(w*y+x)+2];
                        ++ny;
                    }
                    if ((x%2) == (i%2)) {
                        chroma += input[2*(w*y+x)+1];
                        ++nc;
                    }
                }
            unsigned at = 2*(j*width+i);
            assert(ny && nc);
            assert(output[at+1] == (chroma+nc/2)/nc);
            assert(output[at+2] == (luma+ny/2)/ny);
        }
    }
    free(input);
    free(output);
}

int main(void)
{
    uint8_t raw[] = {42, 90,81,240,145, 128,235};
    assert(rs_ycbcr_color(raw+1,3,0) == 0xffff0000);
    assert(rs_ycbcr_color(raw+1,3,1) == 0xffff4a4a);
    assert(rs_ycbcr_color(raw+1,3,2) == 0xffffffff);
    assert(rs_ycbcr_color(raw+5,1,0) == 0xffffffff);
    for (unsigned h = 1; h <= 16; ++h)
        for (unsigned w = 1; w <= 64; ++w) reduce(w,h);
    puts("MesaFX YCbCr: 1024 reductions, luma lanes and unpaired columns OK");
    return 0;
}
