/* Cross-check ROP2 with GDI's memory DIB, including endpoints,
 * lines through clip holes and pairs of writes to the same pixels.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include "win32-shapes.h"

API int SetROP2(void *, int);
API int MoveToEx(void *, int, int, void *);
API int LineTo(void *, int, int);

enum { variants = 3, overview = 16*variants, calls = overview*(8*15 + 8) + 16*8 };
static void line(void *dc, int x, int y, int a, int b, int dir)
{
    int dx = dir & 1 ? b : a;
    int dy = dir & 1 ? a : b;
    int u = x + dx, v = y + dy;
    if (dir & 2) { x = u; u -= dx; }
    if (dir & 4) { y = v; v -= dy; }
    if (!MoveToEx(dc, x, y, 0) || !LineTo(dc, u, v)) fail(0xf21);
}

static void paint(void *dc, unsigned stage)
{
    int saved = SaveDC(dc);
    void *ground = CreateSolidBrush(0x8124ab), *pen = CreatePen(0, 1, 0xf76d23);
    if (!saved || !ground || !pen || !SelectObject(dc, ground) || !SelectObject(dc, pen) ||
        !PatBlt(dc, 0, 0, width, height, patcopy))
        fail(0xf22);
    if (stage == overview) {
        // Left to right, then right to left. Each excludes its last point.
        for (int i = 0; i < 16; ++i) {
            if (!SetROP2(dc, i+1)) fail(0xf23);
            for (int j = 0; j < 8; ++j)
                line(dc, 5+j*28, 6+i*8, 20, 0, (j&1)*2);
        }
    } else {
        if (!SetROP2(dc, 1+stage/variants)) fail(0xf24);
        if (stage%variants == 1 && !IntersectClipRect(dc, 11, 13, 222, 124)) fail(0xf25);
        if (stage%variants == 2 && (ExcludeClipRect(dc, 28, 24, 106, 99) != 3 ||
                                    ExcludeClipRect(dc, 132, 3, 201, 129) != 3)) fail(0xf26);
        for (int d = 0; d < 8; ++d) {
            for (int i = 0; i <= 14; ++i)
                line(dc, 5+15*i, 6+16*d, 14, i, d);
            // Cross the panel at the same slope in both directions.
            line(dc, 118-((d&1) ? 65 : 251), 71-((d&1) ? 251 : 65), 502, 130, d);
        }
    }
    if (!RestoreDC(dc, saved) || !GdiFlush() || !DeleteObject(pen) || !DeleteObject(ground)) fail(0xf27);
}

void mainCRTStartup(void)
{
    check_shapes(0x52534c4d, calls, overview+1, variants, paint);
}
