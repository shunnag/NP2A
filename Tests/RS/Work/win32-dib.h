/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32-draw.h"

API void *CreateDIBSection(void *, const void *, unsigned, void **, void *, unsigned);
API void *CreateSolidBrush(unsigned);
API int GetDeviceCaps(void *, int);
API int Ellipse(void *, int, int, int, int);
API int SaveDC(void *);
API int RestoreDC(void *, int);
API int IntersectClipRect(void *, int, int, int, int);
API int ExcludeClipRect(void *, int, int, int, int);

enum { width = 237, height = 143, srccopy = 0xcc0020, patcopy = 0xf00021 };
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

#ifdef RS_GDI_DISPLAY
API void Sleep(unsigned);
enum { gdi_strip = 2 };
/* The ordinary app sees only the display. Keep the final image visible
 * and encode a short receipt below it, after the DIB check and timing.
 * A second row holds the inverted bits to catch partial scanout. */
static void report_gdi(void *dc, Canvas actual, unsigned magic, unsigned count,
                       unsigned checked, unsigned elapsed, unsigned fingerprint)
{
    unsigned *pixels = actual.bits;
    unsigned hash = 2166136261u;
    for (unsigned i = 0; i < width*height; ++i)
        hash = (hash ^ (pixels[i] & 0xffffffu)) * 16777619u;
    unsigned words[] = {magic, count, checked, elapsed, fingerprint, hash};
    for (unsigned bit = 0; bit < 8*sizeof(words); ++bit) {
        unsigned ink = (words[bit/32] >> (bit%32)) & 1 ? 0xffffffu : 0;
        pixels[bit] = ink;
        pixels[bit+width] = ink ^ 0xffffffu;
    }
    if (!BitBlt(dc,0,height,8*sizeof(words),gdi_strip,actual.dc,0,0,srccopy) || !GdiFlush())
        fail(0x632);
    Sleep(120000);
}
#else
enum { gdi_strip = 0 };
#endif
