// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// NPDISP 0.4 OUTPUT (0x11), screen rectangles in a 32-bit GDI mode.
// See npdisp_w2k.h in NP21/W rev108 beta 8 for the wire layout.
#ifndef NP2A_RS_ND2_OUTPUT_H
#define NP2A_RS_ND2_OUTPUT_H

typedef struct {
    uint32_t version, size, command, operation, surfaces;
    Point origin;
    uint32_t clip_type, count;
    Rect clip;
    uint32_t flags, records, points;
    Rect path;
    uint32_t stroke, fill, pen_mix, fill_mix, width, pen_brush, fill_brush;
    Point brush_origin;
} ND2Output;
_Static_assert(sizeof(ND2Output) == 116, "review NPDISP output ABI");

static bool output_enabled(const ND2 *d)
{
    return d->shapes && d->effects && d->page && !nd2_paged(d->state.active);
}

static inline void output_span(ND2 *d, unsigned row, Rect clip, int x, int end,
                               uint32_t color, uint32_t keep)
{
    if (x < clip.left) x = clip.left;
    if (end > clip.right) end = clip.right;
    if (x >= end) return;
    if (keep) {
        for (int i = x; i < end; ++i) d->pixels[row+i] = (d->pixels[row+i] & keep) ^ color;
    } else {
        for (int i = x; i < end; ++i) d->pixels[row+i] = color;
    }
    touched(d, (row+x)*4, (row+end)*4);
}

// RS-GPU only. The Windows driver reduced an unhooked GDI bitmap
// to four half-open endpoints per scanline. Snapshot and check all
// rows before the first write so a rejected packet can be replayed.
enum { OVAL_ROWS = 9, OVAL_MIX = 10, OVAL_LIMIT = 512 };
typedef struct { uint16_t a, b, c, d; } OvalRow;
_Static_assert(sizeof(OvalRow) == 8, "review RS-GPU scanline ABI");

static bool oval_enabled(const ND2 *d)
{
    // EnablePDEV queries capabilities before setting the mode. Like
    // other GDI draws, the command gate rejects RGB565 and page flips
    // away from the base of an XRGB framebuffer.
    return d->gpu && d->effects && d->page;
}

static unsigned oval(ND2 *d, const Gdi *q, unsigned w, const Rect *clip, unsigned count)
{
    unsigned width = q->value[2], height = q->value[3];
    uint32_t pen = q->value[4], fill = q->value[5], keep = 0;
    int x = (int32_t)q->value[0], y = (int32_t)q->value[1];
    if (!oval_enabled(d) || q->surfaces != 9 || !q->arg[1] ||
        q->dst_origin.x || q->dst_origin.y || !width || !height ||
        width > OVAL_LIMIT || height > OVAL_LIMIT ||
        x > INT32_MAX - OVAL_LIMIT || y > INT32_MAX - OVAL_LIMIT ||
        pen > 0xffffff || (fill > 0xffffff && fill != UINT32_MAX))
        return UNSUPPORTED;
    // Operation 10 carries one colour and its MIX. The presence bit
    // for the brush is enough. Never fetch a Windows BRUSHOBJ here.
    if (q->operation == OVAL_MIX) {
        if (!nd2_solid_rop2(q->value[5], q->arg[2] != 0, &pen, &keep)) return UNSUPPORTED;
        fill = UINT32_MAX;
    }
    OvalRow rows[OVAL_LIMIT];
    if (!fetch(d, q->arg[1], rows, height * sizeof(*rows))) return INVALID;
    for (unsigned i = 0; i < height; ++i) {
        OvalRow r = rows[i];
        if (r.a > r.b || r.b > r.c || r.c > r.d || r.d > width) return INVALID;
    }
    if (keep == UINT32_MAX && !pen) return OK;
    Rect box = {x, y, x + (int)width, y + (int)height};
    for (unsigned i = 0; i < count; ++i) {
        Rect c;
        if (!intersect(box, clip[i], &c)) continue;
        for (int j = c.top; j < c.bottom; ++j) {
            OvalRow r = rows[j - y];
            unsigned row = j * w;
            output_span(d, row, c, x+r.a, x+r.b, pen, keep);
            if (fill != UINT32_MAX) output_span(d, row, c, x+r.b, x+r.c, fill, 0);
            output_span(d, row, c, x+r.c, x+r.d, pen, keep);
        }
    }
    return OK;
}

// PS_JOIN_ROUND widens the path to a polygon. A circle evaluated at
// pixel centres is not equivalent. NPDISP 0.4 drops end cap, winding
// and start corner. Only use widths with identical DIB coverage across
// those choices on Windows 2000 SP4. Entry [width][dy] gives the last
// covered offset to the left at distance dy from the horizontal edge.
static const uint8_t *output_round(unsigned width)
{
    static const uint8_t radius[32][16] = {
        [ 1] = {0},
        [ 5] = {2, 2, 1},
        [ 7] = {3, 3, 2, 1},
        [ 8] = {4, 3, 3, 2, 0},
        [ 9] = {4, 4, 3, 3, 1},
        [11] = {5, 5, 4, 4, 3, 1},
        [13] = {6, 6, 6, 5, 4, 3, 2},
        [15] = {7, 7, 7, 6, 6, 5, 4, 2},
        [17] = {8, 8, 8, 7, 7, 6, 5, 4, 2},
        [19] = {9, 9, 9, 8, 8, 7, 7, 6, 4, 2},
        [21] = {10, 10, 10, 9, 9, 8, 8, 7, 6, 4, 2},
        [23] = {11, 11, 11, 10, 10, 10, 9, 8, 8, 6, 5, 2},
        [25] = {12, 12, 12, 11, 11, 11, 10, 9, 9, 8, 6, 5, 2},
        [27] = {13, 13, 13, 12, 12, 12, 11, 11, 10, 9, 8, 7, 5, 2},
        [29] = {14, 14, 14, 13, 13, 13, 13, 12, 11, 10, 10, 9, 7, 6, 2},
        [31] = {15, 15, 15, 14, 14, 14, 14, 13, 12, 12, 11, 10, 9, 7, 6, 2},
    };
    if (width >= 32 || (!radius[width][0] && width != 1)) return NULL;
    return radius[width];
}

// Private RS-GPU capability. Use the existing NPDISP 0.4 OUTPUT
// layout on the desktop page, without changing NPDISP's feature bits.
static bool box_enabled(const ND2 *d)
{
    return oval_enabled(d) && d->state.active == ND2_XRGB && !d->scan_base;
}

static unsigned output_rect(ND2 *d)
{
    enum { STROKE = 1, FILL = 2, RECT = 4, GEOMETRIC = 8, ROUND = 16, BEVEL = 32, COPY = 0x0d0d };
    unsigned w, h;
    if (!nd2_geometry(d, &w, &h)) return UNSUPPORTED;
    uint32_t address = d->state.address;
    ND2Output q;
    if (!fetch(d, address, &q, sizeof q) || q.version != COMMAND_VERSION || q.command != OUTPUT ||
        q.size < sizeof q || q.size-1 > UINT32_MAX-address) return INVALID;
    // Only a cosmetic outline covers each corner exactly once here.
    // Keep geometric and filled shapes on their existing copy paths.
    if (nd2_paged(d->state.active) && (q.operation != STROKE || q.flags != RECT ||
        q.origin.x || q.origin.y)) return UNSUPPORTED;
    bool fill = (q.operation & FILL) != 0;
    if (q.surfaces != DST_SCREEN || (q.operation != STROKE && q.operation != (STROKE | FILL)) ||
        q.clip_type > 2 || q.records || q.points ||
        (q.flags != RECT && q.flags != (RECT|GEOMETRIC) &&
         q.flags != (RECT|GEOMETRIC|BEVEL) && q.flags != (RECT|GEOMETRIC|ROUND)) ||
        !q.width || q.width > 256 || (q.flags == RECT && q.width != 1) ||
        q.stroke > 0xffffff || (fill && (q.fill > 0xffffff || q.fill_mix != COPY))) return UNSUPPORTED;
    uint32_t keep = 0;
    if (q.pen_mix != COPY && (fill || q.flags != RECT ||
        !nd2_solid_rop2(q.pen_mix, q.pen_brush != 0, &q.stroke, &keep))) return UNSUPPORTED;
    const uint8_t *radius = q.flags & ROUND ? output_round(q.width) : NULL;
    if ((q.flags & ROUND) && !radius) return UNSUPPORTED;
    // The path is 28.4 fixed point. Use device pixel centres for
    // integral rectangles. Keep translated positions wide until bounded.
    if ((q.path.left | q.path.top | q.path.right | q.path.bottom) & 15) return UNSUPPORTED;
    int64_t l = q.path.left/16 + (int64_t)q.origin.x, r = q.path.right/16 + (int64_t)q.origin.x;
    int64_t t = q.path.top/16 + (int64_t)q.origin.y, b = q.path.bottom/16 + (int64_t)q.origin.y;
    if (l < -32768 || t < -32768 || r > 32768 || b > 32768 ||
        r-l <= q.width || b-t <= q.width) return UNSUPPORTED;
    int left = (int)l, right = (int)r, top = (int)t, bottom = (int)b;
    // A width of three straddles the integer centre by one pixel
    // on either side. The span beyond the last pixel is exclusive.
    int low = (int)q.width/2, high = (int)(q.width+1)/2;
    Rect outer = {left-low, top-low, right+high, bottom+high};
    Rect inner = {left+high, top+high, right-low, bottom-low};
    Rect clip[MAX_CLIPS];
    unsigned n = 1;
    if (!q.clip_type) clip[0] = (Rect){0, 0, (int)w, (int)h};
    else if (q.clip_type == 1) clip[0] = q.clip;
    else {
        n = q.count;
        if (!n) return OK;
        if (n > MAX_CLIPS) return UNSUPPORTED;
        unsigned bytes = n * sizeof(Rect);
        if (bytes > q.size - sizeof q || !fetch(d, address + sizeof q, clip, bytes)) return INVALID;
    }
    Point offset = q.clip_type ? q.origin : (Point){0,0};
    if (!regions(clip, &n, offset, outer, w, h)) return UNSUPPORTED;
    if (keep == UINT32_MAX && !q.stroke) return OK;
    for (unsigned i = 0; i < n; ++i) {
        Rect c = clip[i];
        for (int y = c.top; y < c.bottom; ++y) {
            unsigned row = (unsigned)y*w;
            if (y < inner.top || y >= inner.bottom) {
                int edge = y < top ? top-y : y > bottom ? y-bottom : 0;
                int x0 = outer.left, x1 = outer.right;
                if (radius && edge) {
                    // At the tip of an even-width arc both offsets are
                    // zero. Otherwise the rightmost point is included.
                    int dx = radius[edge];
                    x0 = left - dx;
                    x1 = right + dx + (dx != 0);
                } else if (q.flags & BEVEL) {
                    x0 += edge;
                    x1 -= edge;
                }
                output_span(d, row, c, x0, x1, q.stroke, keep);
            } else {
                output_span(d, row, c, outer.left, inner.left, q.stroke, keep);
                if (fill) output_span(d, row, c, inner.left, inner.right, q.fill, 0);
                output_span(d, row, c, inner.right, outer.right, q.stroke, keep);
            }
        }
    }
    return OK;
}

#endif
