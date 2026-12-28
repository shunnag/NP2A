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

static void output_span(ND2 *d, unsigned row, Rect clip, int x, int end, uint32_t color)
{
    if (x < clip.left) x = clip.left;
    if (end > clip.right) end = clip.right;
    if (x >= end) return;
    for (int i = x; i < end; ++i) d->pixels[row+i] = color;
    touched(d, (row+x)*4, (row+end)*4);
}

static unsigned output_rect(ND2 *d)
{
    enum { STROKE = 1, FILL = 2, RECT = 4, GEOMETRIC = 8, BEVEL = 32, COPY = 0x0d0d };
    unsigned w, h;
    if (!nd2_geometry(d, &w, &h)) return UNSUPPORTED;
    uint32_t address = d->state.address;
    ND2Output q;
    if (!fetch(d, address, &q, sizeof q) || q.version != COMMAND_VERSION || q.command != OUTPUT ||
        q.size < sizeof q || q.size-1 > UINT32_MAX-address) return INVALID;
    // Defer paths, patterned brushes, round joins and raster operations
    // other than copy to Windows. No partial work before a fallback.
    bool fill = (q.operation & FILL) != 0;
    if (q.surfaces != DST_SCREEN || (q.operation != STROKE && q.operation != (STROKE | FILL)) ||
        q.clip_type > 2 || q.records || q.points ||
        (q.flags != RECT && q.flags != (RECT|GEOMETRIC) && q.flags != (RECT|GEOMETRIC|BEVEL)) ||
        !q.width || q.width > 256 || (q.flags == RECT && q.width != 1) ||
        q.stroke > 0xffffff || q.pen_mix != COPY ||
        (fill && (q.fill > 0xffffff || q.fill_mix != COPY))) return UNSUPPORTED;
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
    for (unsigned i = 0; i < n; ++i) {
        Rect c = clip[i];
        for (int y = c.top; y < c.bottom; ++y) {
            unsigned row = (unsigned)y*w;
            if (y < inner.top || y >= inner.bottom) {
                int inset = !(q.flags & BEVEL) ? 0 : y < top ? top-y : y > bottom ? y-bottom : 0;
                output_span(d, row, c, outer.left+inset, outer.right-inset, q.stroke);
            } else {
                output_span(d, row, c, outer.left, inner.left, q.stroke);
                if (fill) output_span(d, row, c, inner.left, inner.right, q.fill);
                output_span(d, row, c, inner.right, outer.right, q.stroke);
            }
        }
    }
    return OK;
}

#endif
