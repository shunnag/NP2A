/* Windows 2000 GDI ellipses checked on the display and on an independent DIB.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-shapes.h"

typedef struct { unsigned style, colour, hatch; } PenBrush;
API void *ExtCreatePen(unsigned, unsigned, const PenBrush *, unsigned, const unsigned *);
API int SetROP2(void *, int);
API int SetGraphicsMode(void *, int);
API int SetArcDirection(void *, int);
API int SetWorldTransform(void *, const float *);

enum { groups = 16, repeats = 24, stages = groups*repeats*2, shapes = 12, large = 4,
       calls = groups*repeats*(shapes+large) };

_Static_assert(stages / repeats <= 32, "one bit per failing style and size group");

static void paint(void *dc, unsigned stage)
{
    unsigned style = (stage/repeats)%groups, split = stage%6, mode = (stage%repeats)/6;
    static const int widths[groups] = {1, 0, 1, 3, 8, 1, 1, 2, 2, 3, 8, 3, 3, 1, 1, 1};
    unsigned colour = (0xc38531 + split*0x531197) & 0xffffff;
    // Revisit the same bounds with a hollow brush, a geometric pen,
    // a non-copy mix, then the original solid pen and fill.
    int hollow = style == 6 || (style >= 8 && style <= 11) || style == 13;
    void *brush = hollow ? GetStockObject(5) : CreateSolidBrush(style == 5 ? colour : 0x235ad6);
    PenBrush solid = {0, colour, 0};
    void *pen = style == 11 || style == 12
              ? ExtCreatePen(0x10000, widths[style], &solid, 0, 0)
              : CreatePen(style == 2 ? 5 : 0, widths[style], colour);
    int saved = SaveDC(dc);
    if (!pen || !brush || !saved || !SelectObject(dc,brush) || !SelectObject(dc,pen) ||
        !PatBlt(dc,0,0,width,height,0x42)) fail(0xd01);
    if ((style == 13 || style == 14) && !SetROP2(dc,7)) fail(0xd0b);
    if (split == 2 && !IntersectClipRect(dc,27,13,194,124)) fail(0xd02);
    if (split == 3 && (!ExcludeClipRect(dc,19,9,53,105) || !ExcludeClipRect(dc,94,66,221,99))) fail(0xd03);
    // Keep the window clip fixed in device space. Reuse the bounds
    // first with a different path direction, then with mirrored axes.
    if (mode == 1 && !SetArcDirection(dc,2)) fail(0xd0c);
    if (mode >= 2) {
        static const float mirror[2][6] = {
            {-1,0,0,1,width-1,0}, {1,0,0,-1,0,height-1}
        };
        if (!SetGraphicsMode(dc,2) || !SetWorldTransform(dc,mirror[mode-2])) fail(0xd0d);
    }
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
        // GM_ADVANCED includes both edges.
        if (mode >= 2) { --w; --h; }
        if (!Ellipse(dc,x,y,x+w,y+h)) fail(0xd04);
    }
    if (!RestoreDC(dc,saved) || !GdiFlush() || !DeleteObject(pen) ||
        (!hollow && !DeleteObject(brush))) fail(0xd05);
}

void mainCRTStartup(void)
{
    check_shapes(0x52534f56,calls,stages,repeats,paint);
}
