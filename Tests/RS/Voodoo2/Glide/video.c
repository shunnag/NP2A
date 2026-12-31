/* Packed video transfers, odd-sized tails and split mip sampling.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define RS_GLIDE3 1
#include "video.h"

static void chain(unsigned format, int a, int first, int last, unsigned mask)
{
    Texture2 t = {last,first,a,(int)format,NULL};
    Layout l;
    unsigned bytes = mip_layout(&l,&t,mask), offset = 0, input = 0;
    for (int i = first; i <= last; ++i) {
        unsigned w = (256u >> i) >> (a > 3 ? a-3 : 0);
        unsigned h = (256u >> i) >> (a < 3 ? 3-a : 0);
        if (!w) w = 1;
        if (!h) h = 1;
        unsigned row = 4 * (format == AYUV_444 ? w : (w+1)/2);
        unsigned alloc = (h < 2 ? 2 : h) * (w < 2 ? 2 : w) * (format == AYUV_444 ? 4 : 2);
        const Mip *m = l.level + i-first;
        assert(m->width == w && m->height == h && m->rows == h && m->row == row);
        assert(m->input == input && m->footprint == alloc && row*h <= alloc);
        input += row*h;
        if (mask & (1u << (i%2))) {
            assert(m->offset == offset);
            offset += alloc;
        } else assert(m->offset == ABSENT_MIP);
    }
    assert(bytes == offset && bytes == l.bytes);
}

static void pairs(unsigned format)
{
    uint8_t tiles[2][9] = {
        {0, 16,128,235,128, 81,90,145,240},
        {0, 128,16,128,235, 90,81,240,145}
    };
    const uint8_t *p = tiles[format == UYVY_422] + 1;
    Mip wide = {.width=4,.height=1,.row=8}, thin = {.width=1,.height=2,.row=4};
    Mip big = {.width=8,.height=2}, small = {.width=2,.height=1};
    uint32_t dst[18] = {0};
    static const uint32_t colors[] = {0xff000000,0xffffffff,0xffff0000,0xffff4a4a};
    dst[8] = dst[17] = 0x12345678;
    video_upload(format,p,&wide,&big,dst,9,(TexChroma){0});
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 8; ++x) assert(dst[y*9+x] == colors[x/2]);
        assert(dst[y*9+8] == 0x12345678);
    }
    video_upload(format,p,&wide,&small,dst,2,(TexChroma){0});
    assert(dst[0] == colors[0] && dst[1] == colors[2]);
    video_upload(format,p,&thin,&thin,dst,2,(TexChroma){.enabled=1,.rgb={0,0}});
    assert(dst[0] == 0 && dst[2] == colors[2]);
}

int main(void)
{
    for (unsigned f = YUYV_422; f <= AYUV_444; ++f) {
        assert(packed_video(f) && color_bytes(f) == (f == AYUV_444 ? 4 : 2));
        for (int a = 0; a < 7; ++a)
            for (int i = 0; i < 9; ++i)
                for (int j = i; j < 9; ++j)
                    for (unsigned m = 1; m <= 3; ++m) chain(f,a,i,j,m);
        if (f != AYUV_444) pairs(f);
    }
    assert(!packed_video(ARGB8888) && !packed_video(ARGB_CMP_DXT1) && !packed_video(~0u));
    const uint8_t a[] = {0, 240,90,81,127, 34,54,145,128, 110,240,41,255};
    assert(video_sample(AYUV_444,a+1,0) == 0x7fff0000);
    assert(video_sample(AYUV_444,a+1,1) == 0x8000ff01);
    assert(video_sample(AYUV_444,a+1,2) == 0xff0000ff);
    puts("Glide 3 packed video: 2835 layouts, chroma pairs, alpha, split levels and 1-wide tails OK");
    return 0;
}
