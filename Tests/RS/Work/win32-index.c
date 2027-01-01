/* Check Windows 2000 palette expansion and sampling against a software DIB.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-dib.h"

API int StretchBlt(void *, int, int, int, int, void *, int, int, int, int, unsigned);
API int SetStretchBltMode(void *, int);

enum { calls = 512, patterns = 5 };

/* Odd origins cut through packed bytes. Vary every palette, keep the
 * padding nonzero, and let Windows interpret the native scan direction. */
static Canvas source(void *dc, unsigned depth, int bottom)
{
    static unsigned info[10+256];
    info[0] = 40;
    info[1] = width;
    info[2] = bottom ? height : -height;
    info[3] = (depth << 16) | 1;
    if (depth < 32)
        for (unsigned i = 0; i < (1u << depth); ++i)
            info[10+i] = (i*0x9517d3 + depth*0x111711 + bottom*0x785343) & 0xffffff;
    Canvas c;
    c.dc = CreateCompatibleDC(dc);
    c.bitmap = CreateDIBSection(dc, info, 0, &c.bits, 0, 0);
    if (!c.dc || !c.bitmap || !c.bits || !(c.old = SelectObject(c.dc, c.bitmap))) fail(0xc01);
    unsigned stride = ((width*depth+31)/32)*4;
    unsigned char *p = c.bits;
    for (unsigned y = 0; y < height; ++y)
        for (unsigned x = 0; x < stride; ++x)
            *p++ = depth == 32 && x%4 == 3 ? 0 : (x*61 + y*133 + x*y + 35);
    return c;
}

static void draw(void *dc, void *src, unsigned i)
{
    static const int sizes[patterns][8] = {
        {3, 4, 222, 129, 5, 1, 111, 43}, {-13, -9, 267, 167, 7, 4, 148, 85},
        {1, 2, 229, 114, 1, 7, 229, 84}, {17, 0, 190, 141, 3, 2, 33, 141},
        {0, 0, 161, 87, 9, 3, 218, 123}
    };
    const int *v = sizes[i];
    if (!StretchBlt(dc, v[0], v[1], v[2], v[3], src, v[4], v[5], v[6], v[7], srccopy))
        fail(0xc10+i);
}

static void stage(void *dc, void *src, unsigned mode, unsigned i)
{
    int saved = SaveDC(dc);
    if (!saved || !SetStretchBltMode(dc, mode) ||
        !PatBlt(dc, 0, 0, width, height, 0x00ff0062)) fail(0xc02);
    if (i == 1 && !ExcludeClipRect(dc, 45, 41, 132, 97)) fail(0xc03);
    if (i == 3 && !IntersectClipRect(dc, 23, 9, 171, 136)) fail(0xc04);
    draw(dc, src, i);
    if (!RestoreDC(dc, saved)) fail(0xc05);
}

static unsigned compare(void *dc, Canvas expected, Canvas actual, unsigned sum, unsigned test)
{
    if (!BitBlt(actual.dc, 0, 0, width, height, dc, 0, 0, srccopy) || !GdiFlush()) fail(0xc06);
    const unsigned *a = actual.bits, *e = expected.bits;
    unsigned ink = 0;
    for (unsigned i = 0; i < width*height; ++i) {
        if ((a[i] ^ e[i]) & 0xffffff) fail(0xc80+test);
        ink += (a[i] & 0xffffff) != 0xffffff;
        sum = (sum * 33) ^ (a[i] & 0xffffff);
    }
    if (!ink) fail(0xc07);
    return sum;
}

void mainCRTStartup(void)
{
    processor_masks();
    void *window = CreateWindowExA(8, "STATIC", "", 0x90000000u, 16, 16, width, height+gdi_strip, 0, 0, 0, 0);
    if (!window) fail(0xc00);
    UpdateWindow(window);
    void *dc = GetDC(window);
    if (!dc || GetDeviceCaps(dc, 12)*GetDeviceCaps(dc, 14) != 32) fail(0xc08);
    Canvas expected = canvas(dc), actual = canvas(dc);
    static const unsigned depths[] = {1, 4, 8, 32};
    unsigned sum = 5381, test = 0;
    for (unsigned d = 0; d < 4; ++d)
        for (int bottom = 0; bottom < 2; ++bottom) {
            Canvas src = source(dc, depths[d], bottom);
            for (int mode = 1; mode <= 3; ++mode)
                for (unsigned i = 0; i < patterns; ++i) {
                    stage(expected.dc, src.dc, mode, i);
                    stage(dc, src.dc, mode, i);
                    sum = compare(dc, expected, actual, sum, test++);
                }
            release(src);
        }

    Canvas src = source(dc, 8, 1);
    if (!SetStretchBltMode(dc, 1) || !SetStretchBltMode(expected.dc, 1)) fail(0xc09);
    unsigned now = GetTickCount();
    for (int i = 0; i < calls; i++) draw(dc, src.dc, i%4);
    if (!GdiFlush()) fail(0xc0a);
    unsigned elapsed = GetTickCount() - now;
    for (int i = 0; i < calls; i++) draw(expected.dc, src.dc, i%4);
    sum = compare(dc, expected, actual, sum, test++);
    report_gdi(dc, actual, 0x52534958, calls, width*height*test, elapsed, sum);
    release(src);
    release(actual);
    release(expected);
    if (!ReleaseDC(window, dc) || !DestroyWindow(window)) fail(0xc0b);
    ExitProcess(0);
}
