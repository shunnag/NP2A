/* PC-98 Win32 display regression. Paint the same operations into a
 * memory DIB and our visible window, then compare after each phase.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32-draw.h"

API void *CreateDIBSection(void *, const void *, unsigned, void **, void *, unsigned);
API void *CreateSolidBrush(unsigned);
API int GetDeviceCaps(void *, int);
API int Ellipse(void *, int, int, int, int);
API int SaveDC(void *);
API int RestoreDC(void *, int);
API int IntersectClipRect(void *, int, int, int, int);
API int ExcludeClipRect(void *, int, int, int, int);

enum { width = 237, height = 143, stages = 9, srccopy = 0xcc0020, patcopy = 0xf00021 };
typedef struct {
    void *dc, *bitmap, *old, *bits;
} Canvas;

static Canvas canvas(void *dc)
{
    // BITMAPINFOHEADER for a top-down, uncompressed, 32-bit RGB DIB.
    static const int info[10] = {40, width, -height, (32 << 16) | 1};
    Canvas c;
    c.dc = CreateCompatibleDC(dc);
    c.bitmap = CreateDIBSection(dc, info, 0, &c.bits, 0, 0);
    if (!c.dc || !c.bitmap || !c.bits) fail(0x502);
    c.old = SelectObject(c.dc, c.bitmap);
    if (!c.old) fail(0x503);
    return c;
}

static void release(Canvas c)
{
    if (!SelectObject(c.dc, c.old) || !DeleteObject(c.bitmap) || !DeleteDC(c.dc)) fail(0x504);
}

static void paint(void *dc, unsigned step)
{
    int saved = SaveDC(dc);
    if (!saved) fail(0x505);
    // Channel extrema survive both 16-bit and True Color display conversion.
    const unsigned rgb[] = {0x00ffff, 0xff0000, 0xff00ff, 0x00ff00, 0x0000ff};
    void *brush = CreateSolidBrush(rgb[step % 5]);
    if (!brush || !SelectObject(dc, brush)) fail(0x506);
    int ok = 0;
    switch (step) {
    case 0:
        ok = PatBlt(dc, 0, 0, width, height, 0x42) &&
             PatBlt(dc, 4, 12, 47, 19, patcopy);
        break;
    case 1: ok = Ellipse(dc, 12, 16, 95, 99) && Ellipse(dc, 115, 5, 143, 33); break;
    case 2: ok = Ellipse(dc, 78, 59, 220, 128); break;
    case 3: // Source and destination overlap. Copy down/right then up/left.
        ok = BitBlt(dc, 23, 11, 208, 125, dc, 7, 1, srccopy);
        break;
    case 4: ok = BitBlt(dc, 3, 3, 206, 108, dc, 14, 28, srccopy); break;
    case 5:
        ok = IntersectClipRect(dc, 16, 5, 200, 128) &&
             BitBlt(dc, 8, 2, 215, 134, dc, 1, 5, srccopy);
        break;
    case 6:
        ok = ExcludeClipRect(dc, 31, 18, 175, 90) &&
             PatBlt(dc, 17, 7, 174, 92, 0x005a0049); // PATINVERT
        break;
    case 7: ok = BitBlt(dc, 19, 2, 205, 113, dc, 13, 21, 0x00660046); break; // SRCINVERT
    case 8: ok = PatBlt(dc, -7, -8, width + 16, height + 19, 0x00550009); break;
    }
    if (!ok || !RestoreDC(dc, saved) || !DeleteObject(brush)) fail(0x510 + step);
}

void mainCRTStartup(void)
{
    processor_masks();
    // WS_EX_TOPMOST keeps a late console activation out of the test area.
    void *window = CreateWindowExA(8, "STATIC", "", 0x90000000u, 16, 16, width, height, 0, 0, 0, 0);
    if (!window) fail(0x500);
    UpdateWindow(window);
    void *dc = GetDC(window);
    if (!dc) fail(0x501);
    int depth = GetDeviceCaps(dc, 12) * GetDeviceCaps(dc, 14);
    show_count("GDI bits/pixel=", depth);
    write_line("\r\n");
    if (depth != 16 && depth != 24 && depth != 32) fail(0x507);
    mark(33, (unsigned)depth);
    unsigned mask = depth == 16 ? 0xf8f8f8u : 0xffffffu;
    Canvas expected = canvas(dc), actual = canvas(dc);
    const unsigned *a = actual.bits, *e = expected.bits;
    static unsigned before[width * height];
    for (unsigned i = 0; i < stages; ++i) {
        if (i == 7) {
            for (unsigned p = 0; p < width * height; ++p) before[p] = e[p];
        }
        paint(expected.dc, i);
        paint(dc, i);
        if (!BitBlt(actual.dc, 0, 0, width, height, dc, 0, 0, srccopy) || !GdiFlush()) fail(0x508);
        unsigned bad = 0, first = 0, dib = 0, screen = 0;
        for (unsigned p = 0; p < width * height; ++p) {
            if ((a[p] ^ e[p]) & mask) {
                if (!bad) first = p;
                ++bad;
            }
            if (i == 7) {
                unsigned x = p % width, y = p / width;
                unsigned result = before[p];
                if (x >= 19 && x < 224 && y >= 2 && y < 115)
                    result ^= before[p + 19 * width - 6];
                dib += !!((result ^ e[p]) & mask);
                screen += !!((result ^ a[p]) & mask);
            }
        }
        if (dib || screen) {
            show_count("XOR mismatches vs snapshot: DIB=", dib);
            show_count(" screen=", screen);
            write_line("\r\n");
        }
        // Windows 2000 can also change the overlapping source in the
        // memory DC. Judge both results against independent old pixels.
        if (i == 7) {
            if (screen) fail(0x50a);
            for (unsigned y = 2; y < 115; ++y)
                for (unsigned x = 19; x < 224; ++x) {
                    unsigned p = y * width + x;
                    ((unsigned *)expected.bits)[p] = before[p] ^ before[p + 19 * width - 6];
                }
            mark(34, i + 1);
            continue;
        }
        if (bad) {
            show_count("stage=", i);
            show_count(" mismatch=", bad);
            show_count(" x=", first % width);
            show_count(" y=", first / width);
            show_count(" DIB=", e[first] & 0xffffff);
            show_count(" screen=", a[first] & 0xffffff);
            write_line("\r\n");
            fail(0x520 + i);
        }
        mark(34, i + 1);
    }
    release(actual);
    release(expected);
    if (!ReleaseDC(window, dc) || !DestroyWindow(window)) fail(0x509);
    show_count("GDI pixels OK stages=", stages);
    show_count(" checked=", stages * width * height);
    write_line("\r\n");
    mark(35, stages * width * height);
    ExitProcess(0);
}
