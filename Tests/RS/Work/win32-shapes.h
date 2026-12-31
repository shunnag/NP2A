/* Compare the complete panel after every stage, then keep its final
 * contents visible for an independent scanout check.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-dib.h"

API void *CreatePen(int, int, unsigned);
API void *GetStockObject(int);

static void check_shapes(unsigned tag, unsigned calls, unsigned stages, unsigned repeats,
                         void (*paint)(void *, unsigned))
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
    report_gdi(dc,actual,tag,calls,width*height*stages,elapsed,fingerprint);
    release(actual);
    release(expected);
    if (!ReleaseDC(win,dc) || !DestroyWindow(win)) fail(0xd0a);
    ExitProcess(0);
}
