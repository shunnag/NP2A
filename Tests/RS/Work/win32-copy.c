/* Compare GDI copies across disjoint visible rectangles with a software DIB.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32-dib.h"

enum { stages = 7, calls = 128 };

static void holes(void *dc)
{
    // COMPLEXREGION (3). A narrow gap makes the source of a visible
    // pixel land in a neighbouring rectangle even on horizontal moves.
    if (!IntersectClipRect(dc, 4, 5, width-3, height-2) ||
        ExcludeClipRect(dc, 70, 0, 71, height) != 3 ||
        !ExcludeClipRect(dc, 42, 62, 93, 131) ||
        !ExcludeClipRect(dc, 114, 53, 209, 86)) fail(0xc03);
}

static void islands(void *dc)
{
    // Also leave four small islands with a large empty centre. Preserve
    // the one-pixel gap in the left islands to expose ordering bugs.
    if (ExcludeClipRect(dc, 76, 0, 173, height) != 3 ||
        ExcludeClipRect(dc, 0, 48, width, 95) != 3) fail(0xc0d);
}

static void transfer(void *dc, void *src, unsigned kind)
{
    // Each visible band may overwrite part of another band's source.
    static const int delta[][2] = {{13, 10}, {-15, -17}, {17, 0}, {-9, 0}};
    if (kind < 4) {
        int dx = delta[kind][0], dy = delta[kind][1];
        if (!BitBlt(dc, 19+dx, 19+dy, width-38, height-38, dc, 19, 19,
                    kind < 2 ? srccopy : 0x660046)) fail(0xc04);
    } else if (kind == 4 || kind == 5) {
        if (!BitBlt(dc, -9, -5, width-7, height-9, src, 6, 4,
                    kind == 4 ? srccopy : 0x660046)) fail(0xc05);
    } else if (!PatBlt(dc, 0, 0, width, height, 0x550009)) fail(0xc06);
}

static void paint(void *dc, void *src, unsigned kind)
{
    int saved = SaveDC(dc);
    if (!saved || !BitBlt(dc, 0, 0, width, height, src, 0, 0, srccopy)) fail(0xc07);
    holes(dc);
    if (kind & 1) islands(dc);
    transfer(dc, src, kind);
    if (!RestoreDC(dc, saved)) fail(0xc08);
}

static void batch(void *dc, void *src)
{
    int saved = SaveDC(dc);
    if (!saved) fail(0xc09);
    holes(dc);
    for (unsigned i = 0; i < calls; ++i) {
        if (i == calls/2) islands(dc);
        transfer(dc, src, i%stages);
    }
    if (!RestoreDC(dc, saved) || !GdiFlush()) fail(0xc0a);
}

static unsigned check(void *dc, Canvas actual, Canvas expected, unsigned sum, unsigned kind)
{
    if (!BitBlt(actual.dc, 0, 0, width, height, dc, 0, 0, srccopy) || !GdiFlush()) fail(0xc0b);
    const unsigned *a = actual.bits, *e = expected.bits;
    unsigned ink = 0;
    for (unsigned p = 0; p < width*height; ++p) {
        ink += (e[p] & 0xffffff) != 0xffffff;
        if ((e[p] ^ a[p]) & 0xffffff) fail(0xc20 + kind);
        sum = (sum * 33) ^ (a[p] & 0xffffff);
    }
    if (!ink) fail(0xc30 + kind);
    return sum;
}

void mainCRTStartup(void)
{
    processor_masks();
    void *window = CreateWindowExA(8, "STATIC", "", 0x90000000u, 16, 16, width, height, 0, 0, 0, 0);
    if (!window) fail(0xc00);
    UpdateWindow(window);
    void *dc = GetDC(window);
    if (!dc) fail(0xc01);
    unsigned depth = GetDeviceCaps(dc, 12) * GetDeviceCaps(dc, 14);
    if (depth != 32) fail(0xc02);
    mark(51, depth);
    Canvas expected = canvas(dc), actual = canvas(dc), src = canvas(dc);
    unsigned *s = src.bits, sum = 0;
    for (unsigned i = 0; i < width*height; ++i)
        s[i] = 0x370000 + ((i / width) << 8) + i % width;
    for (unsigned kind = 0; kind < stages; ++kind) {
        paint(expected.dc, src.dc, kind);
        paint(dc, src.dc, kind);
        sum = check(dc, actual, expected, sum, kind);
        mark(52, kind+1);
    }
    unsigned now = GetTickCount();
    mark(53, calls);
    batch(dc, src.dc);
    mark(54, calls);
    unsigned elapsed = GetTickCount() - now;
    batch(expected.dc, src.dc);
    sum = check(dc, actual, expected, sum, stages);
    release(src);
    release(actual);
    release(expected);
    if (!ReleaseDC(window, dc) || !DestroyWindow(window)) fail(0xc0c);
    mark(55, sum);
    show_count("Copy OK checked=", width*height*(stages + 1));
    show_count(" calls=", calls);
    show_count(" guest ms=", elapsed);
    show_count(" checksum=", sum);
    write_line("\r\n");
    ExitProcess(0);
}
