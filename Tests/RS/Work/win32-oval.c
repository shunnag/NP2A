/* Windows 2000 GDI ellipses checked on the display and on an independent DIB.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-dib.h"

API void *CreatePen(int, int, unsigned);
API void *GetStockObject(int);

enum { groups = 8, repeats = 6, stages = groups*repeats*2, shapes = 12, large = 4,
       calls = groups*repeats*(shapes+large) };

static void paint(void *dc, unsigned stage)
{
    unsigned style = (stage/repeats)%groups, split = stage%repeats;
    static const int widths[groups] = {1, 0, 1, 3, 8, 1, 1, 2};
    unsigned colour = (0xc38531 + split*0x531197) & 0xffffff;
    void *brush = style == 6 ? GetStockObject(5) : CreateSolidBrush(style == 5 ? colour : 0x235ad6);
    void *pen = CreatePen(style == 2 ? 5 : 0, widths[style], colour);
    int saved = SaveDC(dc);
    if (!pen || !brush || !saved || !SelectObject(dc,brush) || !SelectObject(dc,pen) ||
        !PatBlt(dc,0,0,width,height,0x42)) fail(0xd01);
    if (split == 2 && !IntersectClipRect(dc,27,13,194,124)) fail(0xd02);
    if (split == 3 && (!ExcludeClipRect(dc,19,9,53,105) || !ExcludeClipRect(dc,94,66,221,99))) fail(0xd03);
    // Leave a guard band between shapes so an erroneous edge cannot
    // be covered by the next fill. Repeat sizes at different origins.
    static const int sizes[shapes][2] = {
        {32,32}, {31,31}, {42,28}, {27,36}, {35,33}, {14,9},
        {37,11}, {23,23}, {3,34}, {39,3}, {44,27}, {33,36}
    };
    // The larger cells cover repeated, translated circles and flat
    // ellipses at a scale where a single wrong span is easy to miss.
    static const int wide[large][4] = {
        {11, 9, 80,80}, {127,18,64,64}, {8,109,99,19}, {129,103,89,26}
    };
    int big = stage >= groups*repeats;
    for (int i=0; i<(big ? large : shapes); ++i) {
        int x = big ? wide[i][0] : 7+(i%4)*58;
        int y = big ? wide[i][1] : 6+(i/4)*46;
        int w = big ? wide[i][2] : sizes[i][0];
        int h = big ? wide[i][3] : sizes[i][1];
        if (split == 1) { x += 3; y += 3; }
        if (split == 5) { x -= 18; y -= 11; }
        if (split == 4) { x += 19; y += 20; }
        if (!Ellipse(dc,x,y,x+w,y+h)) fail(0xd04);
    }
    if (!RestoreDC(dc,saved) || !GdiFlush() || !DeleteObject(pen) ||
        (style != 6 && !DeleteObject(brush))) fail(0xd05);
}

void mainCRTStartup(void)
{
    processor_masks();
    void *win = CreateWindowExA(8,"STATIC","",0x90000000u,16,16,width,height+gdi_strip,0,0,0,0);
    if (!win) fail(0xd06);
    UpdateWindow(win);
    void *dc = GetDC(win);
    if (!dc || GetDeviceCaps(dc,12)*GetDeviceCaps(dc,14) != 32) fail(0xd07);
    Canvas expected = canvas(dc), actual = canvas(dc);
    unsigned elapsed = 0, fingerprint = 2166136261u, failed = 0, wrong = 0;
    const unsigned *a = actual.bits, *e = expected.bits;
    for (unsigned stage = 0; stage < stages; ++stage) {
        paint(expected.dc,stage);
        unsigned start = GetTickCount();
        paint(dc,stage);
        elapsed += GetTickCount()-start;
        if (!BitBlt(actual.dc,0,0,width,height,dc,0,0,srccopy) || !GdiFlush()) fail(0xd08);
        unsigned ink = 0;
        for (unsigned i = 0; i < width*height; ++i) {
            if (e[i] & 0xffffff) ++ink;
            if ((e[i]^a[i]) & 0xffffff) {
                failed |= 1u << (stage/repeats);
                ++wrong;
            }
            fingerprint = (fingerprint ^ (a[i] & 0xffffff))*16777619u;
        }
        if (!ink) fail(0xd20+stage);
    }
    if (failed) {
        // A separate record identifies all affected cases. Never return
        // the success marker for a display differing from the DIB.
        report_gdi(dc,actual,0x4552524f,wrong,failed,elapsed,fingerprint);
        fail(0xd09);
    }
    report_gdi(dc,actual,0x52534f56,calls,width*height*stages,elapsed,fingerprint);
    release(actual);
    release(expected);
    if (!ReleaseDC(win,dc) || !DestroyWindow(win)) fail(0xd0a);
    ExitProcess(0);
}
