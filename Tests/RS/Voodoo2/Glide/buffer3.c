/* Texture render targets share bytes with ordinary Glide 3 uploads.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define RS_GLIDE3 1
#include "buffer3.h"
#include <assert.h>
#include <stdio.h>

static unsigned trials;

static void series(unsigned unit, unsigned uma, unsigned mask, int top, int aspect, int format)
{
    unsigned bytes = format == ARGB8888 ? 4 : 2, offset = 0;
    TexSpan window = texture_window(unit, uma);
    for (int lod = top; lod >= 0; --lod) {
        unsigned w = (1u << lod) >> (aspect < 0 ? -aspect : 0);
        unsigned h = (1u << lod) >> (aspect > 0 ? aspect : 0);
        if (!w) w = 1;
        if (!h) h = 1;
        unsigned step = bytes * (w < 2 ? 2 : w) * (h < 2 ? 2 : h);
        int selected = !!(mask & (1u << (lod & 1)));
        unsigned used = offset + (selected ? step : 0);
        Texture2 info = {lod, top, aspect, format, NULL};
        TextureBuffer3 view = {0};
        int ok = selected && w <= 1024 && h <= 1024 && used <= window.bytes;
        assert(texture_buffer3(&view, window, 0, &info, mask, bytes == 4) == ok);
        assert(!texture_buffer3(&view, window, 0, &info, mask, bytes != 4));
        if (ok) {
            unsigned start = window.bytes - used;
            assert(view.base == window.start + offset && view.width == w && view.height == h);
            assert(view.pitch == w * bytes);
            assert(texture_buffer3(&view, window, start, &info, mask, bytes == 4));
            unsigned base = window.start + start + offset;
            assert(view.base == base && texture_buffer_end3(view) == base + bytes * w * h);
            assert(!texture_buffer3(&view, window, start + 1, &info, mask, bytes == 4));
            assert(!texture_buffer3(&view, window, UINT32_MAX, &info, mask, bytes == 4));
            assert(view.base == base);
            assert(!texture_buffer_hit3(view, 0, base));
            assert(texture_buffer_hit3(view, base + bytes*w*h - 1, base + bytes*w*h));
            assert(!texture_buffer_hit3(view, base + bytes*w*h, UINT32_MAX));
        }
        offset = used;
        ++trials;
    }
}

int main(void)
{
    int formats[] = {RGB565, ARGB1555, ARGB8888};
    for (unsigned f = 0; f < 3; ++f)
        for (int a = -3; a <= 3; ++a)
            for (int top = 0; top <= 11; ++top)
                for (unsigned bank = 0; bank < 4; ++bank)
                    for (unsigned mask = 1; mask <= 3; ++mask)
                        series(bank & 1, bank >> 1, mask, top, a, formats[f]);
    Texture2 info = {6, 6, 0, RGB565, NULL};
    TextureBuffer3 x, y;
    assert(texture_buffer3(&x, texture_window(0, 0), 4096, &info, 3, 0));
    assert(texture_buffer3(&y, texture_window(1, 1), 4096, &info, 3, 0));
    assert(!texture_buffer_pair3(x, y));
    y.base = texture_buffer_end3(x);
    assert(texture_buffer_pair3(x, y));
    y.base--;
    assert(!texture_buffer_pair3(x, y) && !texture_buffer_pair3(y, x));
    assert(texture_buffer3(&y, texture_window(1, 0), 4096, &info, 3, 0));
    assert(texture_buffer_pair3(x, y));
    y.height--;
    assert(!texture_buffer_pair3(x, y));
    info.format = ARGB_CMP_DXT1;
    assert(!texture_buffer3(&x, texture_window(0, 1), 0, &info, 3, 0));
    assert(!texture_buffer3(&x, texture_window(0, 1), 0, NULL, 3, 0));
    printf("Glide 3: %u texture buffer selections, auxiliary overlap and TMU ends OK\n", trials);
    return 0;
}
