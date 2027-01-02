/* Compare memory-to-screen SRCCOPY with the same operation on a DIB.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-shapes.h"

enum { variants = 4, rows = height + 3 };
// The third pitch is 4096 bytes. The last three full-width copies
// leave gaps of 4092, 4096 and 4100 bytes between the visible rows.
static const int extra[] = {0, 3, 1024 - width, 1023, 1024, 1025};

static void paint(void *dc, unsigned stage)
{
    unsigned group = stage / variants, mode = stage % variants;
    int bottom = group & 1, pad = extra[group / 2];
    int pitch = width + pad, sx = mode ? pad : 0, sy = 2;
    int info[10] = {40, pitch, bottom ? rows : -rows, (32 << 16) | 1};
    Canvas src;
    src.dc = CreateCompatibleDC(dc);
    src.bitmap = CreateDIBSection(dc, info, 0, &src.bits, 0, 0);
    if (!src.dc || !src.bitmap || !src.bits) fail(0xf01);
    src.old = SelectObject(src.dc, src.bitmap);
    if (!src.old || !GdiFlush()) fail(0xf02);

    unsigned *bits = src.bits;
    for (int y = 0; y < height; ++y) {
        int line = bottom ? rows - 1 - (sy + y) : sy + y;
        unsigned *pixel = bits + line * pitch + sx;
        for (int x = 0; x < width; ++x)
            pixel[x] = (0x123457u + x*0x070921u + y*0x319317u + stage*0xd12107u) & 0xffffff;
    }

    int saved = SaveDC(dc);
    if (!saved || !PatBlt(dc, 0, 0, width, height, 0x42)) fail(0xf03);
    if (mode == 2 && !IntersectClipRect(dc, 11, 9, width-7, height-3)) fail(0xf04);
    if (mode == 3 && (ExcludeClipRect(dc, 17, 19, 83, 117) != 3 ||
                      ExcludeClipRect(dc, 109, 0, 110, height) != 3)) fail(0xf05);
    if (!BitBlt(dc, 0, 0, width, height, src.dc, sx, sy, srccopy) ||
        !RestoreDC(dc, saved) || !GdiFlush()) fail(0xf06);
    release(src);
}

void mainCRTStartup(void)
{
    unsigned stages = sizeof extra / sizeof *extra * 2 * variants;
    check_shapes(0x52535550, stages, stages, variants, paint);
}
