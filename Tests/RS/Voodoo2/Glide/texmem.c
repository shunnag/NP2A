/* Utility texture allocation, register mirrors and address bounds.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "texmem.h"

static GuMemory mem;

static GuMipMap square(int lod)
{
    return (GuMipMap){.valid=1, .width=256 >> lod, .height=256 >> lod, .aspect=3,
                      .format=RGB565, .small=lod, .large=lod, .mask=3};
}

static void color_mips(void)
{
    static const uint16_t color[] = {0xf800, 2016, 31, 65535, 0, 0xf800, 2016, 31, 65535};
    static uint16_t dst[87383];
    assert(!gu_color_mips(NULL) && GU_COLOR_TEXELS == 87381);
    dst[0] = dst[87382] = 0x7ad9;
    assert(gu_color_mips(dst + 1) == dst + 1);
    assert(dst[0] == 0x7ad9 && dst[87382] == 0x7ad9);
    Texture2 spec = {8, 0, 3, RGB565, dst + 1};
    Layout l;
    assert(mip_layout(&l, &spec, 3) == 174768 && l.count == 9);
    unsigned pos = 0;
    for (unsigned i = 0; i < 9; ++i) {
        assert(l.level[i].input == pos * 2);
        unsigned side = 256u >> i;
        for (unsigned j = 0; j < side * side; ++j)
            assert(dst[1 + pos++] == color[i]);
    }
    assert(pos == GU_COLOR_TEXELS);
}

static void layouts(void)
{
    static const unsigned shape[] = {7, 5, 3, 0, 2, 4, 6};
    static const unsigned formats[] = {0,1,2,3,4,5,8,9,10,11,12,13,14};
    unsigned runs = 0, empty = 0;
    for (unsigned f = 0; f < sizeof formats / sizeof *formats; ++f)
    for (int a = 0; a <= 6; ++a)
    for (int top = 0; top <= 8; ++top)
    for (int end = top; end <= 8; ++end)
    for (unsigned mask = 1; mask <= 3; ++mask) {
        unsigned w = 256, h = 256;
        if (a < 3) h >>= 3 - a;
        if (a > 3) w >>= a - 3;
        GuMipMap m = square(top);
        m.mask = mask;
        m.aspect = a;
        m.width = (w >> top) ? w >> top : 1;
        m.height = (h >> top) ? h >> top : 1;
        m.small = end;
        m.format = formats[f];
        m.mode = 2;
        m.wrap_s = m.mag = 1;
        m.blend = (top + end) & 1;
        m.bias = 61;
        unsigned before = 0, total = 0;
        for (int i = 0; i <= end; ++i) {
            if (mask & (i & 1 ? 2 : 1)) {
                unsigned bytes = w * h * (m.format >= 8 ? 2 : 1);
                if (i < top) before += bytes;
                else total += bytes;
            }
            if (w > 2) w /= 2;
            if (h > 2) h /= 2;
        }
        mem.count = 0;
        mem.used[0] = 8;
        unsigned id = gu_allocate(&mem, m);
        if (!total) {
            assert(id == GU_NONE && !mem.count && mem.used[0] == 8);
            ++empty;
            continue;
        }
        total = (total + 7) & ~7u;
        assert(id == 0 && mem.count == 1 && mem.used[0] == 8 + total);
        assert(mem.slot[id].start == 8 && mem.slot[id].capacity == total);
        const GuMipMap *p = mem.info + id;
        assert(p->base == 8 - before);
        unsigned split = mask == 3 ? (unsigned)m.blend : mask + 1;
        unsigned lod = (unsigned)top * 4 + end * 256 + 61 * 4096;
        assert(p->lod_word == lod + (shape[a] << 20) + (split << 18));
        assert(p->texture_word == 0x5du + (formats[f] << 8) + ((unsigned)m.blend << 30));
        ++runs;
    }
    assert(runs == 11466 && empty == 819);
}

static void limits(void)
{
    memset(&mem, 0, sizeof mem);
    GuMipMap tiny = square(8), large = square(0);
    for (unsigned i = 0; i < 32; ++i) {
        assert(gu_allocate(&mem, large) == i);
        assert(mem.slot[i].start == i * 131072);
    }
    assert(mem.used[0] == MEM_BYTES && gu_allocate(&mem, tiny) == GU_NONE);
    tiny.unit = 1;
    assert(gu_allocate(&mem, tiny) == 32 && mem.used[1] == 8);
    large.unit = 1;
    for (unsigned i = 33; i < 49; ++i) assert(gu_allocate(&mem, large) == i);
    assert(mem.slot[48].start == GU_BANK && mem.used[1] == GU_BANK + 131072);
    Layout l;
    assert(gu_fits(mem.slot + 32, &tiny, &l));
    assert(!gu_fits(mem.slot + 32, &large, &l));
    tiny.mask = 1;
    assert(!gu_fits(mem.slot + 32, &tiny, &l));
    tiny = square(8);
    assert(!gu_fits(mem.slot + 32, &tiny, &l));
    tiny.unit = 1;
    tiny.large = -1;
    assert(!gu_fits(mem.slot + 32, &tiny, &l));
    memset(&mem, 0, sizeof mem);
    tiny = square(8);
    for (unsigned i = 0; i < 1024; ++i) {
        tiny.unit = i % 2;
        assert(gu_allocate(&mem, tiny) == i);
    }
    assert(gu_allocate(&mem, tiny) == GU_NONE);
    assert(mem.count == 1024 && mem.used[0] == 4096 && mem.used[1] == 4096);
}

int main(void)
{
    Texture2 compressed = {8, 0, 3, ARGB_CMP_FXT1, NULL};
    Layout rejected;
    assert(!mip_layout(&rejected, &compressed, 3));
    assert(!color_bytes(ARGB8888)); // Glide 2.x does not accept the H5 format.
    color_mips();
    layouts();
    limits();
    puts("Glide guTex: 87381 RGB565 texels, 11466 layouts, 819 empty masks, two TMUs, bank, handle and size bounds OK");
    return 0;
}
