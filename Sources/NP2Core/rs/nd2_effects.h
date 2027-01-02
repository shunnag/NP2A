// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Selected NPDISP 0.3 GDI operations, included only by nd2.c. All
// clipping uses the same disjoint destination regions as DrvTextOut.
#ifndef NP2A_RS_ND2_EFFECTS_H
#define NP2A_RS_ND2_EFFECTS_H

enum { STRETCH_BLT = 2, STRETCH_ROP = 3, LINE_TO = 4, COLOR_KEY = 6,
       ALPHA_BLEND = 7, GRADIENT = 8 };
typedef struct {
    Point pos;
    uint16_t red, green, blue, alpha;
} Vertex;
_Static_assert(sizeof(Vertex) == 16, "review TRIVERTEX layout");

static bool line_steps(int64_t p, int dir, int low, int high, int64_t *first, int64_t *end)
{
    if (!dir) return p >= low && p < high;
    int64_t a = dir > 0 ? low - p : p - high + 1;
    int64_t b = dir > 0 ? high - p : p - low + 1;
    if (*first < a) *first = a;
    if (*end > b) *end = b;
    return *first < *end;
}

// Each integer coordinate on the longer axis selects one pixel. On the
// Windows 2000 DIB, a tie chooses the smaller coordinate on the other
// axis (above for shallow lines, left for steep ones). Reverse the tie
// bias when walking towards smaller coordinates. Exclude the last point.
static void sloped_line(ND2 *d, unsigned w, Rect r, uint32_t colour, uint32_t keep,
                        int64_t x, int64_t y, int sx, int sy, int64_t ax, int64_t ay)
{
    bool steep = ay > ax;
    int64_t run = steep ? ay : ax, rise = steep ? ax : ay;
    int64_t bias = (run - ((steep ? sx : sy) > 0)) / 2;
    int64_t first = 0, end = run;
    // Clip along the major axis first. Keep the original phase even if
    // the start lies outside the surface or a hole cuts the line in two.
    if (!(steep ? line_steps(y, sy, r.top, r.bottom, &first, &end)
                : line_steps(x, sx, r.left, r.right, &first, &end))) return;
    int64_t low = 0, high = rise + 1;
    if (!(steep ? line_steps(x, sx, r.left, r.right, &low, &high)
                : line_steps(y, sy, r.top, r.bottom, &low, &high))) return;
    // Minor displacement at step n is floor((n*rise + bias) / run).
    // Invert it to intersect the minor clip with [first,end).
    if (low > 0) {
        int64_t a = (low * run - bias + rise - 1) / rise;
        if (first < a) first = a;
    }
    if (high <= rise) {
        int64_t b = (high * run - bias + rise - 1) / rise;
        if (end > b) end = b;
    }
    if (first >= end) return;
    int64_t phase = first * rise + bias;
    int64_t minor = phase / run;
    phase %= run;
    x += sx * (steep ? minor : first);
    y += sy * (steep ? first : minor);
    int pos = (int)(y * w + x);
    int step = steep ? sy * (int)w : sx;
    int carry = steep ? sx : sy * (int)w;
    int a = pos, b = pos;
    for (int64_t n = first; n < end; ++n) {
        d->pixels[pos] = keep ? (d->pixels[pos] & keep) ^ colour : colour;
        if (a > pos) a = pos;
        if (b < pos) b = pos;
        pos += step;
        phase += rise;
        if (phase >= run) {
            phase -= run;
            pos += carry;
        }
    }
    touched(d, (unsigned)a * 4, (unsigned)(b + 1) * 4);
}

// Restrict the fast path to equal foreground and background mixes.
// ROP2 - 1 is a four-bit table indexed by (pen, destination). Resolve
// both possible results once per primitive, including the high byte.
// The pixel operation becomes (destination & keep) ^ colour.
static bool solid_rop2(uint32_t mix, bool brush, uint32_t *colour, uint32_t *keep)
{
    unsigned mode = mix & 255;
    if (!mode || mode > 16 || (mix >> 8) != mode) return false;
    unsigned op = mode - 1;
    if ((op & 3) != (op >> 2) && !brush) return false;
    uint32_t p = *colour;
    uint32_t zero = (~p & (0u - (op & 1))) | (p & (0u - ((op >> 2) & 1)));
    uint32_t one = (~p & (0u - ((op >> 1) & 1))) | (p & (0u - (op >> 3)));
    *keep = zero ^ one;
    *colour = zero;
    return true;
}

// Keep the constant-stride path for axes and 45-degree lines.
static unsigned solid_line(ND2 *d, const Gdi *q, unsigned w, const Rect *clip, unsigned count)
{
    uint32_t colour = q->value[5], keep = 0;
    if (q->surfaces != 9 || colour > 0xffffff) return UNSUPPORTED;
    if (q->value[4] == 0x0d0d) {
        if (!q->arg[1]) return UNSUPPORTED;
    } else {
        if (!solid_rop2(q->value[4], q->arg[1] != 0, &colour, &keep)) return UNSUPPORTED;
        if (keep == UINT32_MAX && !colour) return OK;
    }
    int64_t x = (int32_t)q->value[0], y = (int32_t)q->value[1];
    int64_t dx = (int32_t)q->value[2] - x, dy = (int32_t)q->value[3] - y;
    x += q->dst_origin.x;
    y += q->dst_origin.y;
    int sx = (dx > 0) - (dx < 0), sy = (dy > 0) - (dy < 0);
    int64_t ax = sx * dx, ay = sy * dy;
    if (ax && ay && ax != ay) {
        // Bound signed products in phase and inverse clipping before any store.
        if (ax > INT32_MAX || ay > INT32_MAX) return UNSUPPORTED;
        for (unsigned i = 0; i < count; ++i)
            sloped_line(d, w, clip[i], colour, keep, x, y, sx, sy, ax, ay);
        return OK;
    }
    int64_t length = dx ? ax : ay;
    if (!length) return OK;
    for (unsigned i = 0; i < count; ++i) {
        Rect r = clip[i];
        int64_t first = 0, end = length;
        if (!line_steps(x, sx, r.left, r.right, &first, &end) ||
            !line_steps(y, sy, r.top, r.bottom, &first, &end)) continue;
        int64_t pos = (y + first * sy) * w + x + first * sx;
        int step = sy * (int)w + sx;
        unsigned a = (unsigned)pos, b = (unsigned)(pos + (end - first - 1) * step);
        if (keep) {
            for (int64_t n = first; n < end; ++n, pos += step)
                d->pixels[pos] = (d->pixels[pos] & keep) ^ colour;
        } else {
            for (int64_t n = first; n < end; ++n, pos += step) d->pixels[pos] = colour;
        }
        touched(d, (a < b ? a : b) * 4, ((a > b ? a : b) + 1) * 4);
    }
    return OK;
}

typedef struct { int64_t start, step; } Ramp;

// Keep all 16 colour bits. The Windows 2000 memory DIB rounds the
// increment down, including a negative, non-integral increment. With
// lengths up to 65535, 32 fraction bits keep the accumulated error
// below 1/length. Only exact colour boundaries can change bin.
static Ramp ramp(unsigned first, unsigned last, int64_t length)
{
    const int64_t scale = INT64_C(1) << 32;
    int64_t delta = ((int64_t)last - first) * scale;
    return (Ramp){first * scale, delta / length - (delta % length < 0)};
}

static inline unsigned channel(Ramp r, int64_t i)
{
    return (unsigned)((r.start + i * r.step) >> 40);
}

static unsigned gradient(ND2 *d, const Gdi *q, unsigned w, unsigned h,
                         const Rect *clip, unsigned count)
{
    // One rectangle. Let GDI handle triangle meshes and colour conversion.
    if (q->surfaces != 9 || q->value[0] != 2 || q->value[1] != 1 || q->value[2] > 1)
        return UNSUPPORTED;
    Vertex v[2];
    uint32_t pair[2];
    if (!fetch(d, q->arg[2], v, sizeof v) || !fetch(d, q->arg[3], pair, sizeof pair))
        return INVALID;
    if (pair[0] > 1 || pair[1] > 1 || pair[0] == pair[1]) return UNSUPPORTED;
    Vertex a = v[pair[0]], b = v[pair[1]];
    if (b.pos.x <= a.pos.x || b.pos.y <= a.pos.y) return UNSUPPORTED;
    bool vertical = q->value[2] == 1;
    int64_t length = vertical ? (int64_t)b.pos.y - a.pos.y : (int64_t)b.pos.x - a.pos.x;
    if (length > 65535) return UNSUPPORTED;
    Rect bounds = visible((Rect){a.pos.x, a.pos.y, b.pos.x, b.pos.y}, q->dst_origin, w, h);
    if (bounds.left >= bounds.right || bounds.top >= bounds.bottom) return OK;
    int64_t start = vertical ? (int64_t)a.pos.y + q->dst_origin.y : (int64_t)a.pos.x + q->dst_origin.x;
    Ramp r = ramp(a.red, b.red, length), g = ramp(a.green, b.green, length);
    Ramp blue = ramp(a.blue, b.blue, length);
    if (!reserve(d, vertical ? h : w)) return UNSUPPORTED;
    int end = vertical ? bounds.bottom : bounds.right;
    for (int i = vertical ? bounds.top : bounds.left; i < end; ++i) {
        int64_t t = i - start;
        d->scratch[i] = (channel(r, t) << 16) | (channel(g, t) << 8) | channel(blue, t);
    }
    for (unsigned n = 0; n < count; ++n) {
        Rect box;
        if (!intersect(bounds, clip[n], &box)) continue;
        for (int y = box.top; y < box.bottom; ++y) {
            uint32_t *row = d->pixels + y * w;
            if (vertical) {
                uint32_t color = d->scratch[y];
                for (int x = box.left; x < box.right; ++x) row[x] = color;
            } else {
                memcpy(row + box.left, d->scratch + box.left, (box.right - box.left) * 4);
            }
        }
        touched(d, box.top * w * 4, box.bottom * w * 4);
    }
    return OK;
}

// A constant-opacity blend rounds once, after summing both products.
// AC_SRC_ALPHA supplies the source already multiplied by per-pixel alpha.
static inline uint32_t blend_pixel(uint32_t src, uint32_t dst, unsigned opacity, bool premultiplied)
{
    unsigned inverse = 255 - (premultiplied ? src >> 24 : opacity);
    uint32_t result = 0;
    for (unsigned shift = 0; shift < 32; shift += 8) {
        unsigned a = (src >> shift) & 255, b = (dst >> shift) & 255;
        unsigned v = (a * opacity + b * inverse + 127) / 255;
        result |= (v > 255 ? 255 : v) << shift;
    }
    return result;
}

#if defined(__aarch64__) && !defined(RS_NO_NEON)
#include <arm_neon.h>

// Products fit in 0..65025. (p + 128 + ((p + 128) >> 8)) >> 8
// equals (p + 127) / 255 throughout that range.
static inline uint8x8_t divide_255(uint16x8_t p)
{
    return vraddhn_u16(p, vrshrq_n_u16(p, 8));
}

static inline uint8x16_t blend_four(uint8x16_t s, uint8x16_t d,
                                    unsigned opacity, bool per_pixel)
{
    uint8x16_t scale = vdupq_n_u8((uint8_t)opacity);
    if (per_pixel) {
        const uint8x16_t indices = {3,3,3,3,7,7,7,7,11,11,11,11,15,15,15,15};
        scale = vqtbl1q_u8(s, indices);
    }
    uint8x16_t inverse = vmvnq_u8(scale);
    uint16x8_t lo = vmull_u8(vget_low_u8(d), vget_low_u8(inverse));
    uint16x8_t hi = vmull_high_u8(d, inverse);
    if (!per_pixel) {
        lo = vmlal_u8(lo, vget_low_u8(s), vget_low_u8(scale));
        hi = vmlal_high_u8(hi, s, scale);
    }
    uint8x16_t mixed = vcombine_u8(divide_255(lo), divide_255(hi));
    return per_pixel ? vqaddq_u8(mixed, s) : mixed;
}
#endif

static inline void blend_row(uint32_t *row, const uint32_t *samples, unsigned length,
                             unsigned opacity, bool per_pixel)
{
    unsigned x = 0;
#if defined(__aarch64__) && !defined(RS_NO_NEON)
    for (; x + 4 <= length; x += 4) {
        uint8x16_t s = vld1q_u8((const uint8_t *)(samples + x));
        uint8x16_t d = vld1q_u8((const uint8_t *)(row + x));
        vst1q_u8((uint8_t *)(row + x), blend_four(s, d, opacity, per_pixel));
    }
#endif
    for (; x < length; ++x) row[x] = blend_pixel(samples[x], row[x], opacity, per_pixel);
}

// Snapshot before the first write. The same screen may be both source
// and destination, and the first clip may overwrite a later clip's input.
static bool snapshot(ND2 *d, const Gdi *q, unsigned w, unsigned h,
                     Rect src, unsigned width, unsigned height)
{
    if (!(q->surfaces & 2))
        return bitmap(d, q->arg[1], src.left, src.top, width, height, 0, false, 0);
    int64_t sx = (int64_t)src.left + q->src_origin.x, sy = (int64_t)src.top + q->src_origin.y;
    if (sx < 0 || sy < 0 || sx + width > w || sy + height > h || !reserve(d, width * height))
        return false;
    for (unsigned y = 0; y < height; ++y)
        memcpy(d->scratch + y * width, d->pixels + (y + sy) * w + sx, 4 * width);
    return true;
}

// A 32-bit XLATEOBJ with XO_TABLE maps each packed index directly to
// one destination pixel. Copy the complete table before sampling rows.
typedef struct {
    uint32_t unique, flags;
    uint16_t source, destination;
    uint32_t entries, table;
} ColourTable;
_Static_assert(sizeof(ColourTable) == 20, "review 32-bit XLATEOBJ layout");

enum { MAX_SCALE_EDGE = 8192 };

static bool indexed_snapshot(ND2 *d, const Gdi *q, Rect src, unsigned width, unsigned height)
{
    Bitmap b;
    ColourTable t;
    if (!fetch(d, q->arg[1], &b, sizeof b) || b.type || b.format < 1 || b.format > 3 ||
        !b.scan0 || !b.stride || src.left < 0 || src.top < 0 ||
        src.right > b.width || src.bottom > b.height ||
        !fetch(d, q->arg[3], &t, sizeof t) || t.flags != 2) return false;
    unsigned bits = b.format == 1 ? 1 : b.format == 2 ? 4 : 8;
    unsigned per_byte = 8 / bits, mask = (1u << bits) - 1;
    int64_t pitch = b.stride < 0 ? -(int64_t)b.stride : b.stride;
    uint32_t palette[256];
    if (pitch * per_byte < b.width || t.entries != mask + 1 ||
        !fetch(d, t.table, palette, t.entries * sizeof(*palette)) ||
        !reserve(d, width * height)) return false;

    // DIB scanlines start at pvScan0 even for a negative lDelta. Keep
    // the left sub-byte offset and ignore padding past the last index.
    unsigned start = src.left / per_byte, skip = src.left % per_byte;
    unsigned bytes = (skip + width + per_byte - 1) / per_byte;
    uint8_t row[MAX_SCALE_EDGE];
    for (unsigned y = 0; y < height; ++y) {
        int64_t p = (int64_t)b.scan0 + ((int64_t)src.top + y) * b.stride + start;
        if (p <= 0 || p > UINT32_MAX - (bytes - 1)) return false;
        for (unsigned offset = 0; offset < bytes; offset += ND2_PAGE) {
            unsigned n = bytes - offset;
            if (n > ND2_PAGE) n = ND2_PAGE;
            if (!fetch(d, (uint32_t)p + offset, row + offset, n)) return false;
        }
        uint32_t *out = d->scratch + y * width;
        if (bits == 8) {
            for (unsigned x = 0; x < width; ++x) out[x] = palette[row[x]];
        } else {
            for (unsigned x = 0; x < width; ++x) {
                unsigned i = skip + x;
                unsigned shift = 8 - bits - (i * bits % 8);
                out[x] = palette[(row[i / per_byte] >> shift) & mask];
            }
        }
    }
    return true;
}

// Windows 2000 COLORONCOLOR samples floor((2*i+1)*src / (2*dst)).
// Round a 32.32 step *up* to preserve exact ties. For dst <= 32768
// the total error is < dst/2^32, smaller than 1/(2*dst). Starting
// with step/2 drops at most half of one fixed-point unit.
static uint64_t scale_step(unsigned src, unsigned dst)
{
    return (((uint64_t)src << 32) + dst - 1) / dst;
}

// Count constraints independently. One declined request can e.g. need both
// colour translation and halftoning. Never include addresses or pixel data.
static void scale_limits(ND2 *d, const Gdi *q)
{
    if (!(q->surfaces & TRIVIAL_XLATE)) ++d->scale_limits.xlate;
    if ((q->surfaces & ~TRIVIAL_XLATE) != DST_SCREEN &&
        (q->surfaces & ~TRIVIAL_XLATE) != (DST_SCREEN | SRC_SCREEN))
        ++d->scale_limits.surface;
    if (!q->arg[1]) ++d->scale_limits.source;
    if (q->arg[2]) ++d->scale_limits.mask;
    if (q->arg[4]) ++d->scale_limits.adjustment;
    if (q->operation == STRETCH_ROP && q->value[1] != 0xcccc) ++d->scale_limits.rop;
    switch (q->value[0]) {
    case 1: ++d->scale_limits.blackonwhite; break;
    case 2: ++d->scale_limits.whiteonblack; break;
    case 3: break;
    case 4: ++d->scale_limits.halftone; break;
    default: ++d->scale_limits.other; break;
    }
}

static unsigned stretch(ND2 *d, const Gdi *q, unsigned w, unsigned h,
                        const Rect *clip, unsigned count)
{
    // Either identity translation or an indexed bitmap with its own table.
    bool indexed = q->surfaces == DST_SCREEN && q->arg[3];
    unsigned mode = q->value[0];
    if ((!indexed && q->surfaces != 9 && q->surfaces != 11) ||
        !q->arg[1] || q->arg[2] || q->arg[4] || mode < 1 || mode > 3 ||
        (q->operation == STRETCH_ROP && q->value[1] != 0xcccc)) {
        if (d->track_gdi) scale_limits(d, q);
        return UNSUPPORTED;
    }
    Rect dst, src;
    if (!fetch(d, q->arg[6], &dst, sizeof dst) || !fetch(d, q->arg[7], &src, sizeof src))
        return INVALID;
    int64_t dw = (int64_t)dst.right - dst.left, dh = (int64_t)dst.bottom - dst.top;
    int64_t sw = (int64_t)src.right - src.left, sh = (int64_t)src.bottom - src.top;
    if (dw <= 0 || dh <= 0 || dw > 32768 || dh > 32768 ||
        sw <= 0 || sh <= 0 || sw > MAX_SCALE_EDGE || sh > MAX_SCALE_EDGE || sw*sh > ND2_SIZE / 4) {
        if (d->track_gdi) ++d->scale_limits.extent;
        return UNSUPPORTED;
    }
    // BLACKONWHITE and WHITEONBLACK replicate on expansion. Leave
    // reductions, including mixed-axis stretches, to Windows' AND/OR.
    if (mode != 3 && (sw > dw || sh > dh)) {
        if (d->track_gdi) scale_limits(d, q);
        return UNSUPPORTED;
    }
    Rect bounds = visible(dst, q->dst_origin, w, h);
    if (bounds.left >= bounds.right || bounds.top >= bounds.bottom) return OK;
    bool ready = indexed ? indexed_snapshot(d, q, src, sw, sh) : snapshot(d, q, w, h, src, sw, sh);
    if (!ready) {
        if (d->track_gdi) ++d->scale_limits.snapshot;
        return UNSUPPORTED;
    }
    int64_t dx = (int64_t)dst.left + q->dst_origin.x, dy = (int64_t)dst.top + q->dst_origin.y;
    uint64_t step_x = scale_step(sw, dw), step_y = scale_step(sh, dh);
    for (unsigned n = 0; n < count; ++n) {
        Rect box;
        if (!intersect(bounds, clip[n], &box)) continue;
        // Clipping never resets the sampling phase.
        uint64_t first = step_x/2 + (box.left - dx) * step_x;
        uint64_t v = step_y/2 + (box.top - dy) * step_y;
        for (int y = box.top; y < box.bottom; ++y, v += step_y) {
            uint32_t *out = d->pixels + y * w;
            const uint32_t *in = d->scratch + (v >> 32) * sw;
            if (sw == dw) {
                memcpy(out + box.left, in + (first >> 32), 4 * (box.right - box.left));
            } else {
                uint64_t u = first;
                for (int x = box.left; x < box.right; ++x, u += step_x)
                    out[x] = in[u >> 32];
            }
        }
        touched(d, box.top * w * 4, box.bottom * w * 4);
    }
    return OK;
}

static unsigned composite(ND2 *d, const Gdi *q, unsigned w, unsigned h,
                          const Rect *clip, unsigned count)
{
    // Screen destination, trivial XLATEOBJ, memory or screen source.
    if ((q->surfaces != 9 && q->surfaces != 11) || !q->arg[1]) return UNSUPPORTED;
    bool keyed = q->operation == COLOR_KEY, per_pixel = false;
    unsigned opacity = 0, key = q->value[0];
    if (keyed) {
        if (key > 0xffffff || q->value[1]) return UNSUPPORTED;
    } else {
        uint32_t blend;
        if (!fetch(d, q->arg[5], &blend, 4)) return INVALID;
        opacity = (blend >> 16) & 255;
        per_pixel = (blend >> 24) == 1;
        // AC_SRC_OVER, no flags, no second scale on premultiplied data.
        if ((blend & 65535) || (blend >> 24) > 1 || (per_pixel && opacity != 255))
            return UNSUPPORTED;
    }
    Rect dst, src;
    if (!fetch(d, q->arg[3], &dst, sizeof dst) || !fetch(d, q->arg[4], &src, sizeof src))
        return INVALID;
    int64_t dx = (int64_t)dst.left + q->dst_origin.x, dy = (int64_t)dst.top + q->dst_origin.y;
    int64_t width = (int64_t)dst.right - dst.left, height = (int64_t)dst.bottom - dst.top;
    if (width <= 0 || height <= 0 || width > w || height > h ||
        width != (int64_t)src.right - src.left || height != (int64_t)src.bottom - src.top)
        return UNSUPPORTED;
    Rect bounds = visible(dst, q->dst_origin, w, h);
    if (bounds.left >= bounds.right || bounds.top >= bounds.bottom) return OK;
    if (!snapshot(d, q, w, h, src, width, height)) return UNSUPPORTED;
    for (unsigned n = 0; n < count; ++n) {
        Rect box;
        if (!intersect(bounds, clip[n], &box)) continue;
        for (int y = box.top; y < box.bottom; ++y) {
            uint32_t *row = d->pixels + y * w + box.left;
            const uint32_t *samples = d->scratch + (y - dy) * width + (box.left - dx);
            unsigned length = box.right - box.left;
            if (keyed) {
                for (unsigned x = 0; x < length; ++x) {
                    uint32_t color = samples[x] & 0xffffff;
                    if (color != key) row[x] = color;
                }
            } else {
                blend_row(row, samples, length, opacity, per_pixel);
            }
        }
        touched(d, box.top * w * 4, box.bottom * w * 4);
    }
    return OK;
}
#endif
