/* Compare Windows 2000 drawing in screen coordinates and in a software
 * memory DIB, including clipped, premultiplied and colour-keyed copies.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32-dib.h"

typedef struct { int x, y; unsigned short r, g, b, a; } Vertex;
API int GradientFill(void *, const Vertex *, unsigned, const unsigned *, unsigned, unsigned);
API int AlphaBlend(void *, int, int, int, int, void *, int, int, int, int, unsigned);
API int TransparentBlt(void *, int, int, int, int, void *, int, int, int, int, unsigned);
API void *CreatePen(int, int, unsigned);
API int MoveToEx(void *, int, int, void *);
API int LineTo(void *, int, int);

#ifdef RS_GDI_DISPLAY
enum { calls = 1024 };
#else
enum { calls = 128 };
#endif
enum { stages = 7 };

static void effect(void *dc, void *src, unsigned kind)
{
    if (kind < 2) {
        static const Vertex colors[] = {
            {5, 4, 0xb900, 0x0700, 0xca00, 0}, {228, 129, 0x0400, 0xad00, 0x6100, 0}
        };
        static const unsigned pair[] = {0,1};
        if (!GradientFill(dc, colors, 2, pair, 1, kind)) fail(0xa10 + kind);
    } else if (kind == 2) {
        if (!TransparentBlt(dc, 4, 7, 216, 128, src, 11, 8, 216, 128, 0x51335f)) fail(0xa12);
    } else if (kind <= 4) {
        unsigned blend = kind == 3 ? 0x7f0000u : 0x1ff0000u;
        if (!AlphaBlend(dc, 4, 7, 216, 128, src, 11, 8, 216, 128, blend)) fail(0xa10 + kind);
    } else if (kind == 5) {
        for (int dx = -1; dx <= 1; ++dx) for (int dy = -1; dy <= 1; ++dy) {
            int x = 112 + 13*dx, y = 64 + 9*dy;
            if (!MoveToEx(dc, x, y, 0) || !LineTo(dc, x+128*dx, y+128*dy)) fail(0xa15);
        }
        // Exercise ordinary Windows fallback alongside host-drawn lines.
        for (int i = -6; i <= 6; ++i) {
            if (!MoveToEx(dc, 111, 70, 0) || !LineTo(dc, 111+i*16, 70+8*i) ||
                !MoveToEx(dc, 95, 9, 0) || !LineTo(dc, 95+i*11, 138)) fail(0xa15);
        }
    } else {
        // Exercise descending and ascending channels, low bits of
        // COLOR16, negative origins and clipped long ramps.
        static const unsigned pair[] = {0, 1};
        for (int y = 0; y < height; ++y) {
            int w = 3 + y * 13;
            int x = w < width ? 0 : -(y * 367 % w);
            Vertex colors[] = {
                {x, y, 0xe000, 0x0200, 0xf713, 0}, {x+w, y+1, 0, 0xe200, 0x1532, 0}
            };
            if (!GradientFill(dc, colors, 2, pair, 1, 0)) fail(0xa16);
        }
    }
}

static void paint(void *dc, void *src, unsigned kind)
{
    int saved = SaveDC(dc);
    if (!saved || !PatBlt(dc, 0, 0, width, height, 0x00ff0062)) fail(0xa04);
    if (kind >= 2) {
        void *brush = CreateSolidBrush(0x1d8957), *old = SelectObject(dc, brush);
        if (!old || !PatBlt(dc, 0, 0, width, height, patcopy) ||
            !SelectObject(dc, old) || !DeleteObject(brush)) fail(0xa05);
    }
    if ((kind == 1 || kind == 5) && !IntersectClipRect(dc, 11, 15, width-17, height-13)) fail(0xa05);
    if (kind == 4 && !ExcludeClipRect(dc, 47, 42, 141, 88)) fail(0xa06);
    effect(dc, src, kind);
    if (!RestoreDC(dc, saved)) fail(0xa07);
}

void mainCRTStartup(void)
{
    processor_masks();
    void *window = CreateWindowExA(8, "STATIC", "", 0x90000000u, 16, 16, width, height+gdi_strip, 0, 0, 0, 0);
    if (!window) fail(0xa00);
    UpdateWindow(window);
    void *dc = GetDC(window);
    if (!dc) fail(0xa01);
    unsigned depth = GetDeviceCaps(dc, 12) * GetDeviceCaps(dc, 14);
    if (depth != 32) fail(0xa02);
    mark(41, depth);
    Canvas expected = canvas(dc), actual = canvas(dc), src = canvas(dc);
    void *pen = CreatePen(0,1,0x752b67);
    void *old = SelectObject(dc, pen), *memory = SelectObject(expected.dc, pen);
    if (!pen || !old || !memory) fail(0xa03);
    const unsigned *a = actual.bits, *e = expected.bits;
    unsigned *s = src.bits;
    for (unsigned i = 0; i < width*height; ++i) {
        unsigned alpha = (i & 255);
        s[i] = !(i % 7) ? 0xff5f3351 : (alpha << 24) | ((alpha / 2) << 16) |
                                      ((alpha / 3) << 8) | (alpha / 5);
    }
    unsigned fingerprint = 0;
    for (unsigned kind = 0; kind < stages; ++kind) {
        paint(expected.dc, src.dc, kind);
        paint(dc, src.dc, kind);
        if (!BitBlt(actual.dc, 0, 0, width, height, dc, 0, 0, srccopy) || !GdiFlush()) fail(0xa08);
        unsigned ink = 0, wrong = 0;
        for (unsigned p = 0; p < width*height; ++p) {
            ink += (e[p] & 0xffffff) != 0xffffff;
            wrong += !!((e[p] ^ a[p]) & 0xffffff);
            fingerprint = (fingerprint * 33) ^ (a[p] & 0xffffff);
        }
        if (!ink || wrong) fail((wrong ? 0xa20 : 0xa30) + kind);
        mark(42, kind+1);
    }
    unsigned now = GetTickCount();
    mark(43, calls);
    for (int i = 0; i < calls; ++i) effect(dc, src.dc, (unsigned)i % 5);
    if (!GdiFlush()) fail(0xa09);
    mark(44, calls);
    unsigned elapsed = GetTickCount() - now;
    for (int i = 0; i < calls; ++i) effect(expected.dc, src.dc, (unsigned)i % 5);
    if (!BitBlt(actual.dc, 0, 0, width, height, dc, 0, 0, srccopy) || !GdiFlush()) fail(0xa0a);
    for (unsigned p = 0; p < width*height; ++p) {
        if ((e[p] ^ a[p]) & 0xffffff) fail(0xa0b);
        fingerprint = (fingerprint * 33) ^ (a[p] & 0xffffff);
    }
#ifdef RS_GDI_DISPLAY
    report_gdi(dc, actual, 0x52534658, calls, width*height*(stages+1), elapsed, fingerprint);
#endif
    if (!SelectObject(dc, old) || !SelectObject(expected.dc, memory) || !DeleteObject(pen)) fail(0xa0c);
    release(src);
    release(actual);
    release(expected);
    if (!ReleaseDC(window, dc) || !DestroyWindow(window)) fail(0xa0d);
    mark(45, fingerprint);
#ifndef RS_GDI_CONSOLE
    show_count("Effects OK checked=", width*height*(stages + 1));
    show_count(" calls=", calls);
    show_count(" guest ms=", elapsed);
    show_count(" checksum=", fingerprint);
    write_line("\r\n");
#endif
    ExitProcess(0);
}
