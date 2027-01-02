/* Exercise the Win32 raster operations on the display and on a private
 * 32-bit DIB. Keep disjoint cells for operations that ignore an input.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-shapes.h"

API int SetROP2(void *, int);
API int MoveToEx(void *, int, int, void *);
API int LineTo(void *, int, int);

enum { variants = 3, stages = 16*variants, calls = 20*stages };
static void paint(void *dc, unsigned stage)
{
    // BLACKNESS, WHITENESS, DSTINVERT, PATCOPY, PATINVERT
    static const unsigned fill[] = {0x42, 0xff0062, 0x550009, patcopy, 0x5a0049};
    // SRCCOPY, SRCPAINT, SRCAND, SRCINVERT, SRCERASE, NOTSRCCOPY,
    // NOTSRCERASE, MERGECOPY, MERGEPAINT, PATPAINT
    static const unsigned copy[] = {
        srccopy, 0xee0086, 0x8800c6, 0x660046, 0x440328,
        0x330008, 0x1100a6, 0xc000ca, 0xbb0226, 0xfb0a09
    };
    Canvas src = canvas(dc);
    unsigned *bits = src.bits;
    int saved = SaveDC(dc);
    void *ground = CreateSolidBrush(0x924792);
    void *brush = CreateSolidBrush(0x52da52);
    void *pen = CreatePen(0, 1, 0xd437d4), *wide = CreatePen(0, 4, 0x6db66d);
    if (!saved || !ground || !brush || !pen || !wide || !SelectObject(dc, ground) ||
        !PatBlt(dc, 0, 0, width, height, patcopy) || !SelectObject(dc, brush) || !GdiFlush())
        fail(0xf11);
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < width; ++x)
            bits[y*width+x] = (0x654321u + x*0x114b03u + y*0x6d43d1u + stage*0x210713u) & 0xffffff;
    if (stage % variants == 1 && !IntersectClipRect(dc, 12, 13, 219, 119)) fail(0xf12);
    if (stage % variants == 2 && (ExcludeClipRect(dc, 18, 0, 78, 122) != 3 ||
                                ExcludeClipRect(dc, 147, 8, 198, 140) != 3)) fail(0xf13);
    for (unsigned i = 0; i < 15; ++i) {
        int x = 5+46*(i%5), y = 4+30*(i/5);
        if (i < 5) {
            if (!PatBlt(dc, x, y, 41, 23, fill[i])) fail(0xf14);
        } else if (!BitBlt(dc, x, y, 41, 23, src.dc, x, y, copy[i-5])) fail(0xf15);
    }
    // Exercise each R2 mode on a line, a solid ellipse, a stroke,
    // a fill and a wide stroke with fill.
    if (!SetROP2(dc, 1+stage/variants) || !SelectObject(dc, pen) ||
        !MoveToEx(dc, 5, 96, 0) || !LineTo(dc, 230, 96) ||
        !Ellipse(dc, 5, 103, 52, 138) || !SelectObject(dc, GetStockObject(5)) ||
        !Ellipse(dc, 64, 103, 111, 138) || !SelectObject(dc, brush) ||
        !SelectObject(dc, GetStockObject(8)) || !Ellipse(dc, 123, 103, 170, 138) ||
        !SelectObject(dc, wide) || !Ellipse(dc, 182, 103, 229, 138)) fail(0xf16);
    if (!RestoreDC(dc, saved) || !GdiFlush() || !DeleteObject(wide) || !DeleteObject(pen) ||
        !DeleteObject(brush) || !DeleteObject(ground)) fail(0xf17);
    release(src);
}

void mainCRTStartup(void)
{
    check_shapes(0x52535250, calls, stages, variants, paint);
}
