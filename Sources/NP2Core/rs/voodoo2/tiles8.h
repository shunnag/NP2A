// Stable screen-space buckets. Each triangle appears at most once in
// each tile. Input coordinates have already passed rs8_face and are on
// the same 1/256-pixel grid as the CPU rasterizer.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

// Half-open bounds in 8-pixel cells include endpoint 256 at 2048.
typedef struct {
    uint16_t left, top, right, bottom;
} RS8Tiles;

static inline RS8Tiles rs8_coarse(RS8Tiles t)
{
    return (RS8Tiles){t.left / 2, t.top / 2, (t.right + 1) / 2, (t.bottom + 1) / 2};
}

typedef struct {
    RS8Tiles tiles;
    RS8Edges edges;
    uint64_t area;
} RS8Bounds;

// At integer sample centres the variable part of every edge equation
// is a multiple of 256. Split the constant once on the CPU so Metal can
// test the sign with 32-bit arithmetic. On an exclusive edge store 256
// instead of a zero remainder: E == 0 then has quotient -1, yet the
// weights of all covered samples still use the exact, unbiased E.
static inline RS8Edges rs8_edges(const V2Point *p, bool line)
{
    RS8Edges edges = {.remainder = line ? RS8_LINE_TIES : 0};
    for (unsigned j = 0; j < 3; ++j) {
        V2Point a = p[(j + 1) % 3], b = p[(j + 2) % 3];
        int64_t c = (int64_t)a.x * b.y - (int64_t)a.y * b.x;
        unsigned lo = (uint64_t)c & (RS8_GRID - 1);
        bool open = a.y < b.y || (a.y == b.y && a.x >= b.x);
        if (!lo && (open != (line && v2_line_tie(a, b)))) lo = RS8_GRID;
        edges.offset[j] = (int32_t)((c - lo) / RS8_GRID);
        edges.remainder |= lo << (9 * j);
    }
    return edges;
}

// The machine thread validates an entire packet before appending any
// faces. Keep the scratch separate from the list of uncommitted draws.
static RS8Bounds rs8_batch[RS8_GROUP];
static RS8Tiles rs8_tiles[RS8_GROUP];

// Less than 3584 * 3584 * 256^2 units of area in this guard band.
// A nonzero barycentric weight is greater than 2^-40. Allow 24 more
// exponent bits for cancellation between float terms, and room for
// rounding. Avoid subnormal intermediate inputs even when the GPU
// flushes them. A tightly grouped reciprocal W permits much smaller
// texture coordinates than the global 2^40 worst-case ratio.
static bool rs8_small_coordinates(const RS8Vertex *v, uint64_t area)
{
    float hi = fmaxf(1.f, fmaxf(v[0].rw, fmaxf(v[1].rw, v[2].rw)));
    // Small faces retain the previous minimum even on the finer grid.
    float limit = fmaxf(0x1p-68f, (float)area * 0x1p-97f);
    for (unsigned i = 0; i < 3; ++i) {
        float floor = limit * (hi / fminf(v[i].rw, 1.f));
        const float uv[] = {v[i].u, v[i].v, v[i].u1, v[i].v1, v[i].u2, v[i].v2};
        for (unsigned k = 0; k < 6; ++k)
            if (uv[k] && fabsf(uv[k]) < floor) return false;
    }
    return true;
}

static bool rs8_bounds(const RS8Packet *q, const RS8Vertex *v, int radius, RS8Bounds *out,
                       unsigned *refs, int *left, int *top, int *right, int *bottom)
{
    int min_x = (int)q->width * RS8_GRID, min_y = (int)q->height * RS8_GRID, x1 = 0, y1 = 0;
    V2Point p[3];
    bool line = rs8_is_line(q->primitive) && !(q->preserve_winding & 6);
    bool small = false;
    for (unsigned j = 0; j < 3; ++j) {
        // Projected triangles use a 4096-pixel Metal viewport centred
        // at 511.5. With sample shifts included, both endpoints stay
        // in [-1280.5,2303.5]. The determinant of an edge and a visible
        // sample is largest at corners of the square (linear in each
        // coordinate). Divide by the side. An axis-aligned edge leaves
        // at most 2304, a diagonal at most |x-y| or |x+y-1023| <= 1023.
        // Thus 3584*2304*256+1 fits int32, including an open edge.
        // The variable part alone is bounded by 3584*(1023+1023)*256.
        if (v[j].x < -1280 || v[j].y < -1280 || v[j].x > 2303 || v[j].y > 2303) return false;
        // Large targets have no sample shift. Bound the variable part
        // by 2049*4094*256 < INT32_MAX, the determinant by 2049^2*256.
        // More distant vertices retain the full CPU edge precision.
        if ((q->width > 1024 || q->height > RS8_ROWS) &&
            (v[j].x < -1 || v[j].y < -1 || v[j].x > RS8_LARGE || v[j].y > RS8_LARGE)) return false;
        if (line && (v[j].x < -256 || v[j].y < -256 || v[j].x > 1280 || v[j].y > 1280)) return false;
        if (rs8_active(&q->image)) {
            if (v[j].rw < 0x1p-20f || v[j].rw > 0x1p20f) return false;
            // area * 2^-97 times the largest possible W ratio
            // (2^40) stays below 2^-17 on the widest faces.
            small |=
            (v[j].u && fabsf(v[j].u) < 0x1p-17f) || (v[j].v && fabsf(v[j].v) < 0x1p-17f) ||
            (v[j].u2 && fabsf(v[j].u2) < 0x1p-17f) || (v[j].v2 && fabsf(v[j].v2) < 0x1p-17f) ||
            (v[j].u1 && fabsf(v[j].u1) < 0x1p-17f) || (v[j].v1 && fabsf(v[j].v1) < 0x1p-17f);
        }
        p[j] = (V2Point){(int)(v[j].x * RS8_GRID), (int)(v[j].y * RS8_GRID)};
        if (p[j].x < min_x) min_x = p[j].x;
        if (p[j].y < min_y) min_y = p[j].y;
        int right_x = (p[j].x + radius + RS8_GRID - 1) / RS8_GRID;
        int bottom_y = (p[j].y + radius + RS8_GRID - 1) / RS8_GRID;
        if (right_x > x1) x1 = right_x;
        if (bottom_y > y1) y1 = bottom_y;
    }
    // One list serves all sample positions. Keep even a one-pixel tile
    // if a corner sample can pass while the centre misses.
    min_x -= radius;
    min_y -= radius;
    int64_t signed_area = v2_side(p[0], p[1], p[2]);
    if (signed_area < 0) {
        V2Point swap = p[1];
        p[1] = p[2];
        p[2] = swap;
    }
    uint64_t area = (uint64_t)(signed_area < 0 ? -signed_area : signed_area);
    if (small && !rs8_small_coordinates(v, area)) return false;
    if (min_x < 0) min_x = 0;
    if (min_y < 0) min_y = 0;
    int x0 = min_x / RS8_GRID, y0 = min_y / RS8_GRID;
    if (x1 > (int)q->width) x1 = (int)q->width;
    if (y1 > (int)q->height) y1 = (int)q->height;
    if (x1 <= x0 || y1 <= y0) return false;
    if (x0 < *left) *left = x0;
    if (y0 < *top) *top = y0;
    if (x1 > *right) *right = x1;
    if (y1 > *bottom) *bottom = y1;
    // Integer sample points and half-open bounds. A subpixel face
    // can cross a tile without covering even one sample. Remove its
    // references only. Replay and geometry counters retain the face.
    x0 = (min_x + RS8_GRID - 1) / RS8_GRID;
    y0 = (min_y + RS8_GRID - 1) / RS8_GRID;
    RS8Tiles t = {x0 / 8, y0 / 8, (x1 + 7) / 8, (y1 + 7) / 8};
    if (x0 >= x1 || y0 >= y1) t = (RS8Tiles){0};
    else if (!radius && x1 == x0 + 1 && y1 == y0 + 1) {
        V2Point sample = {x0 * RS8_GRID, y0 * RS8_GRID};
        for (int i = 0; i < 3; ++i) {
            V2Point a = p[i], b = p[(i + 1) % 3];
            int64_t side = v2_side(a, b, sample);
            bool open = a.y < b.y || (a.y == b.y && a.x >= b.x);
            if (side < 0 || (!side && (open != (line && v2_line_tie(a, b))))) {
                t = (RS8Tiles){0};
                break;
            }
        }
    }
    RS8Tiles coarse = rs8_coarse(t);
    *refs += (coarse.right - coarse.left) * (coarse.bottom - coarse.top);
    out->tiles = t;
    out->edges = rs8_edges(p, line);
    if (signed_area < 0) out->edges.remainder |= RS8_BACK_FACE;
    out->area = area;
    return *refs <= RS8_REFS;
}

// Start with counts, then the exclusive end of each list. Walking
// faces backwards changes those ends to starts and preserves blend,
// depth, alpha-test and counter order without sorting by material.
static void rs8_bin(uint32_t *bins, unsigned faces, bool fine, bool large)
{
    unsigned columns = RS8_COLUMNS * (fine ? 2 : 1) * (large ? 2 : 1);
    unsigned count = columns * columns;
    memset(bins, 0, count * sizeof(*bins));
    for (unsigned i = 0; i < faces; ++i) {
        RS8Tiles t = fine ? rs8_tiles[i] : rs8_coarse(rs8_tiles[i]);
        for (unsigned y = t.top; y < t.bottom; ++y)
            for (unsigned x = t.left; x < t.right; ++x) ++bins[y * columns + x];
    }
    unsigned end = count + 1;
    for (unsigned i = 0; i < count; ++i) {
        end += bins[i];
        bins[i] = end;
    }
    bins[count] = end;
    for (unsigned i = faces; i-- > 0;) {
        RS8Tiles t = fine ? rs8_tiles[i] : rs8_coarse(rs8_tiles[i]);
        for (unsigned y = t.top; y < t.bottom; ++y)
            for (unsigned x = t.left; x < t.right; ++x) bins[--bins[y * columns + x]] = i;
    }
}
