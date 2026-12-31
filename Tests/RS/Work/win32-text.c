/* Compare guest GDI's memory bitmap with the actual visible screen,
 * then time just the same fixed set of Japanese and Latin text runs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32-dib.h"

API void *CreateFontW(int, int, int, int, int, unsigned, unsigned, unsigned,
                      unsigned, unsigned, unsigned, unsigned, unsigned, const unsigned short *);
API unsigned SetTextColor(void *, unsigned);
API unsigned SetBkColor(void *, unsigned);
API int SetBkMode(void *, int);
API int TextOutW(void *, int, int, const unsigned short *, int);
API int ExtTextOutW(void *, int, int, unsigned, const int *, const unsigned short *, unsigned, const int *);

#ifdef RS_TEXT_DISPLAY
API void Sleep(unsigned);
enum { lines = 8192, strip = 2 };
#else
enum { lines = 512, strip = 0 };
#endif
enum { stages = 6 };
static const unsigned short sample[] = L"PC-9821  日本語の表示  Windows 2000";
enum { chars = sizeof(sample)/sizeof(sample[0]) - 1 };

static void paint(void *dc, unsigned step)
{
    int saved = SaveDC(dc);
    const int clip[] = {17, 21, width - 29, height - 26};
    if (!saved || !PatBlt(dc, 0, 0, width, height, 0x42) ||
        SetTextColor(dc, 0x00ffff) == ~0u || SetBkColor(dc, 0xff0000) == ~0u ||
        !SetBkMode(dc, step & 1 ? 1 : 2)) fail(0x601);
    if (step == 2 && !IntersectClipRect(dc, 15, 8, width-17, height-23)) fail(0x602);
    if (step == 3 && !ExcludeClipRect(dc, 47, 42, 141, 88)) fail(0x603);
    for (int i = 0; i < 9; ++i) {
        int x = i * 5 - 17, y = 17*i - 7;
        int advance[chars];
        for (int j = 0; j < (int)chars; ++j) advance[j] = 6 + ((i+j) % 10);
        if (step == 4 || step == 5) {
            // ETO_OPAQUE clears the whole rectangle, even on a line
            // outside it. Clear once and keep ETO_CLIPPED for every line.
            unsigned flags = 4u | (step == 4 && !i ? 2u : 0u);
            if (!ExtTextOutW(dc, x, y, flags, clip, sample, chars,
                            step == 5 ? advance : 0)) fail(0x604);
        } else if (!TextOutW(dc, x, y, sample, chars)) fail(0x605);
    }
    if (!RestoreDC(dc, saved)) fail(0x606);
}

static void prepare_lines(void *dc)
{
    if (SetTextColor(dc, 0xffffff) == ~0u || SetBkColor(dc, 0) == ~0u ||
        !SetBkMode(dc, 2) || !GdiFlush()) fail(0x61a);
}

static void draw_lines(void *dc)
{
    for (int i = 0; i < lines; ++i)
        if (!TextOutW(dc, i % 11 - 5, 17 * (i % 8), sample, chars)) fail(0x61b);
    if (!GdiFlush()) fail(0x61c);
}

#ifdef RS_TEXT_DISPLAY
/* The ordinary app sees only the display. Keep the final text visible
 * and encode a short receipt below it, after the DIB check and timing.
 * A second row holds the inverted bits to catch partial scanout. */
static void report_text(void *dc, Canvas actual, unsigned elapsed, unsigned fingerprint)
{
    unsigned *pixels = actual.bits;
    unsigned hash = 2166136261u;
    for (unsigned i = 0; i < width*height; ++i)
        hash = (hash ^ (pixels[i] & 0xffffffu)) * 16777619u;
    unsigned words[] = {0x52535458, lines, width*height*(stages+1), elapsed, fingerprint, hash};
    for (unsigned bit = 0; bit < 8*sizeof(words); ++bit) {
        unsigned ink = (words[bit/32] >> (bit%32)) & 1 ? 0xffffffu : 0;
        pixels[bit] = ink;
        pixels[bit+width] = ink ^ 0xffffffu;
    }
    if (!BitBlt(dc,0,height,8*sizeof(words),strip,actual.dc,0,0,srccopy) || !GdiFlush())
        fail(0x632);
    Sleep(120000);
}
#endif

void mainCRTStartup(void)
{
    processor_masks();
    void *window = CreateWindowExA(8, "STATIC", "", 0x90000000u, 16, 16, width, height+strip, 0, 0, 0, 0);
    if (!window) fail(0x607);
    UpdateWindow(window);
    void *dc = GetDC(window);
    if (!dc) fail(0x608);
    int depth = GetDeviceCaps(dc, 12) * GetDeviceCaps(dc, 14);
    if (depth != 16 && depth != 24 && depth != 32) fail(0x609);
    mark(36, (unsigned)depth);
    Canvas expected = canvas(dc), actual = canvas(dc);
    void *font = CreateFontW(-16, 0, 0, 0, 400, 0, 0, 0, 128, 0, 0, 3, 0, L"ＭＳ ゴシック");
    if (!font) fail(0x60a);
    void *old = SelectObject(dc, font), *memory = SelectObject(expected.dc, font);
    if (!old || !memory) fail(0x60b);
    unsigned mask = depth == 16 ? 0xf8f8f8u : 0xffffffu;
    const unsigned *a = actual.bits, *e = expected.bits;
    unsigned fingerprint = 0;
    for (unsigned step = 0; step < stages; ++step) {
        paint(expected.dc, step);
        paint(dc, step);
        if (!BitBlt(actual.dc, 0, 0, width, height, dc, 0, 0, srccopy) || !GdiFlush()) fail(0x60c);
        unsigned ink = 0, wrong = 0;
        for (unsigned p = 0; p < width*height; ++p) {
            ink += !!(e[p] & 0xff0000);
            wrong += !!((e[p] ^ a[p]) & mask);
            fingerprint = (fingerprint * 33) ^ (a[p] & mask);
        }
        if (!ink || wrong) {
            show_count("stage=", step);
            show_count(" mismatches=", wrong);
            show_count(" ink=", ink);
            write_line("\r\n");
            fail((wrong ? 0x610 : 0x620)+step);
        }
        mark(37, step+1);
    }
    prepare_lines(dc);
    unsigned now = GetTickCount();
    mark(38, lines);
    draw_lines(dc);
    mark(39, lines);
    unsigned elapsed = GetTickCount() - now;
    // Keep the reference rendering and readback outside the timed interval.
    // Both DCs still contain the same image from the final clipping check.
    prepare_lines(expected.dc);
    draw_lines(expected.dc);
    if (!BitBlt(actual.dc, 0, 0, width, height, dc, 0, 0, srccopy) || !GdiFlush()) fail(0x630);
    for (unsigned p = 0; p < width*height; ++p) {
        if ((e[p] ^ a[p]) & mask) fail(0x631);
        fingerprint = (fingerprint * 33) ^ (a[p] & mask);
    }
#ifdef RS_TEXT_DISPLAY
    if (depth != 32) fail(0x633);
    report_text(dc,actual,elapsed,fingerprint);
#endif
    if (!SelectObject(dc, old) || !SelectObject(expected.dc, memory) || !DeleteObject(font)) fail(0x61d);
    release(actual);
    release(expected);
    if (!ReleaseDC(window, dc) || !DestroyWindow(window)) fail(0x61e);
    mark(40, fingerprint);
    show_count("Text OK checked=", width*height*(stages + 1));
    show_count(" lines=", lines);
    show_count(" guest ms=", elapsed);
    show_count(" checksum=", fingerprint);
    write_line("\r\n");
    ExitProcess(0);
}
