/* Compare integer GDI lines on the desktop and on a software DIB in
 * Windows 2000. Every short segment gets its own cell.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-dib.h"

API void *CreatePen(int, int, unsigned);
API int MoveToEx(void *, int, int, void *);
API int LineTo(void *, int, int);

enum { stages = 18, operations = 16*120 + 2*64 };

static void line(void *dc, int x, int y, int major, int minor, int octant)
{
    int dx = (octant & 1) ? minor : major;
    int dy = (octant & 1) ? major : minor;
    int u = x + dx, v = y + dy;
    if (octant & 2) { x = u; u -= dx; }
    if (octant & 4) { y = v; v -= dy; }
    if (!MoveToEx(dc,x,y,0) || !LineTo(dc,u,v)) fail(0xc01);
}

static void paint(void *dc, int stage)
{
    int saved = SaveDC(dc);
    if (!saved || !PatBlt(dc, 0, 0, width, height, 0x00000042)) fail(0xc02);
    if (stage >= 8 && stage <= 16) {
        if (!IntersectClipRect(dc,9,14,225,128) || !ExcludeClipRect(dc,46,30,64,116) ||
            !ExcludeClipRect(dc,122,11,163,63) || !ExcludeClipRect(dc,101,91,202,104))
            fail(0xc03);
    }
    if (stage < 16) {
        // One octant per pass. Include the empty, axis-aligned and 45-degree cases.
        int n = 0;
        for (int i = 0; i <= 14; ++i) for (int j = 0; j <= i; ++j) {
            line(dc, 5+(n%15)*15, 10+(n/15)*15, i,j,stage & 7);
            ++n;
        }
    } else if (stage == 16) {
        for (int d = 0; d < 8; ++d) for (int i = 0; i < 8; ++i) {
            int a = 511 + i*331, b = 44 + i*43;
            line(dc, 116-((d&1) ? b : a)/2, 44+i*8-((d&1) ? a : b)/2, a,b,d);
        }
    } else {
        // 1/2-pixel ties in every direction, visible on the last screen.
        for (int d = 0; d < 8; ++d) for (int i = 0; i < 8; ++i)
            line(dc, 7+d*28, 4+i*17, 14,i,d);
    }
    if (!RestoreDC(dc,saved) || !GdiFlush()) fail(0xc04);
}

void mainCRTStartup(void)
{
    processor_masks();
    void *win = CreateWindowExA(8,"STATIC","",0x90000000u,16,16,width,height+gdi_strip,0,0,0,0);
    if (!win) fail(0xc05);
    UpdateWindow(win);
    void *dc = GetDC(win);
    if (!dc || GetDeviceCaps(dc,12)*GetDeviceCaps(dc,14) != 32) fail(0xc06);
    Canvas expected = canvas(dc), actual = canvas(dc);
    void *pen = CreatePen(0,1,0x35e4b7);
    void *old = SelectObject(dc,pen), *memory = SelectObject(expected.dc,pen);
    if (!pen || !old || !memory) fail(0xc07);

    unsigned elapsed = 0, fingerprint = 2166136261u;
    const unsigned *a = actual.bits, *e = expected.bits;
    for (int stage = 0; stage < stages; ++stage) {
        paint(expected.dc,stage);
        unsigned start = GetTickCount();
        paint(dc,stage);
        elapsed += GetTickCount()-start;
        if (!BitBlt(actual.dc,0,0,width,height,dc,0,0,srccopy) || !GdiFlush()) fail(0xc08);
        unsigned ink = 0, wrong = 0;
        for (unsigned i = 0; i < width*height; ++i) {
            if (e[i] & 0xffffff) ++ink;
            if ((e[i]^a[i]) & 0xffffff) ++wrong;
            fingerprint = (fingerprint ^ (a[i] & 0xffffff))*16777619u;
        }
        if (wrong || !ink) fail((wrong ? 0xc20 : 0xc40) + stage);
    }
    report_gdi(dc, actual, 0x52534c4e, operations, width*height*stages, elapsed, fingerprint);
    if (!SelectObject(dc,old) || !SelectObject(expected.dc,memory) || !DeleteObject(pen)) fail(0xc60);
    release(actual);
    release(expected);
    if (!ReleaseDC(win,dc) || !DestroyWindow(win)) fail(0xc61);
    ExitProcess(0);
}
