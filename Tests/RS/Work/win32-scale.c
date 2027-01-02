/* Windows 2000 COLORONCOLOR scaling against an independent software DIB.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32-dib.h"

API int StretchBlt(void *, int, int, int, int, void *, int, int, int, int, unsigned);
API int SetStretchBltMode(void *, int);

#ifdef RS_GDI_DISPLAY
enum { calls = 1024 };
#else
enum { calls = 128 };
#endif
enum { stages = 7, coloroncolor = 3 };

static void scale(void *dc, void *src, unsigned kind)
{
    // Give every source column and row a unique colour. Boundaries halfway
    // between adjacent pixels and negative destination origins are visible.
    static const int rectangles[][8] = {
        {4, 7, 216, 116, 8, 4, 134, 81}, {4, 7, 137, 97, 8, 4, 174, 138},
        {-13, -9, 257, 161, 3, 6, 184, 97}, {27, 9, 173, 31, 8, 4, 212, 91}
    };
    const int *v = rectangles[kind];
    if (!StretchBlt(dc, v[0], v[1], v[2], v[3], src, v[4], v[5], v[6], v[7], srccopy))
        fail(0xb10 + kind);
}

static void paint(void *dc, void *src, unsigned kind)
{
    int saved = SaveDC(dc);
    if (!saved || !PatBlt(dc, 0, 0, width, height, 0x00ff0062)) fail(0xb04);
    if (kind == 1 && !IntersectClipRect(dc, 11, 15, width-17, height-13)) fail(0xb05);
    if ((kind == 2 || kind == 5) && !ExcludeClipRect(dc, 47, 42, 141, 88)) fail(0xb06);
    if (kind < 4) scale(dc, src, kind);
    else if (kind == 5) {
        if (!BitBlt(dc, 0, 0, width, height, src, 0, 0, srccopy) ||
            !StretchBlt(dc, 23, 12, 186, 119, dc, 4, 5, 137, 109, srccopy)) fail(0xb07);
    } else {
        for (int y = 0; y < height; ++y) {
            int sw = kind == 4 ? y+1 : 232-y;
            int dw = kind == 4 ? 237-y : y+1;
            if (!StretchBlt(dc, 0, y, dw, 1, src, 0, y, sw, 1, srccopy)) fail(0xb08);
        }
    }
    if (!RestoreDC(dc, saved)) fail(0xb09);
}

static unsigned check(void *dc, Canvas actual, Canvas expected, unsigned sum, unsigned kind)
{
    if (!BitBlt(actual.dc, 0, 0, width, height, dc, 0, 0, srccopy) || !GdiFlush()) fail(0xb0a);
    const unsigned *a = actual.bits, *e = expected.bits;
    unsigned ink = 0;
    for (unsigned p = 0; p < width*height; ++p) {
        ink += (e[p] & 0xffffff) != 0xffffff;
        if ((e[p] ^ a[p]) & 0xffffff) fail(0xb20 + kind);
        sum = (sum * 33) ^ (a[p] & 0xffffff);
    }
    if (!ink) fail(0xb30 + kind);
    return sum;
}

void mainCRTStartup(void)
{
    processor_masks();
    void *window = CreateWindowExA(8, "STATIC", "", 0x90000000u, 16, 16, width, height+gdi_strip, 0, 0, 0, 0);
    if (!window) fail(0xb00);
    UpdateWindow(window);
    void *dc = GetDC(window);
    if (!dc) fail(0xb01);
    unsigned depth = GetDeviceCaps(dc, 12) * GetDeviceCaps(dc, 14);
    if (depth != 32) fail(0xb02);
    mark(46, depth);
    Canvas expected = canvas(dc), actual = canvas(dc), src = canvas(dc);
    if (!SetStretchBltMode(dc, coloroncolor) || !SetStretchBltMode(expected.dc, coloroncolor))
        fail(0xb03);
    unsigned *s = src.bits, sum = 0;
    for (unsigned i = 0; i < width*height; ++i)
        s[i] = 0x370000 + ((i / width) << 8) + i % width;
    for (unsigned kind = 0; kind < stages; ++kind) {
        paint(expected.dc, src.dc, kind);
        paint(dc, src.dc, kind);
        sum = check(dc, actual, expected, sum, kind);
        mark(47, kind+1);
    }
    unsigned now = GetTickCount();
    mark(48, calls);
    for (int i = 0; i < calls; ++i) scale(dc, src.dc, i % 4);
    if (!GdiFlush()) fail(0xb0b);
    mark(49, calls);
    unsigned elapsed = GetTickCount() - now;
    for (int i = 0; i < calls; ++i) scale(expected.dc, src.dc, i % 4);
    sum = check(dc, actual, expected, sum, stages);
#ifdef RS_GDI_DISPLAY
    report_gdi(dc, actual, 0x52535343, calls, width*height*(stages+1), elapsed, sum);
#endif
    release(src);
    release(actual);
    release(expected);
    if (!ReleaseDC(window, dc) || !DestroyWindow(window)) fail(0xb0c);
    mark(50, sum);
#ifndef RS_GDI_CONSOLE
    show_count("Scaling OK checked=", width*height*(stages + 1));
    show_count(" calls=", calls);
    show_count(" guest ms=", elapsed);
    show_count(" checksum=", sum);
    write_line("\r\n");
#endif
    ExitProcess(0);
}
