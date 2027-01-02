// RS-GPU and optional virtual PCI boards share the command decoder.
// No guest code or shader text is passed to a host compiler.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "stream.h"
#include "profile8.h"
#include "transform8.h"
#include "shade8.h"
#include "smooth_line8.h"
#include "glide8.h"
#include "depth9.h"
#include "pixel_state8.h"
#include <float.h>
#include <stdlib.h>

#include "gpu8.h"
#include "mrt9.h"

typedef struct {
    uint16_t *color, *depth;
    unsigned stride;
    uint32_t *xrgb;
    uint32_t *d24s8;
} RS8View;

// A clipped corner can extrapolate a screen-linear color beyond [0,1]
// when an original vertex is behind the eye. Retain the plane until
// shading without widening the vertex format shared with Metal.
typedef struct {
    RS8Color diffuse[3], secondary[3];
    unsigned face;
} RS8ClipColors;

typedef struct {
    V2Card *chip;
    RS8View view[2];
    const uint8_t *ram;
    uint64_t epoch;
    const RS8Packet *q;
    RS8Rect scissor;
    const RS8Planes9 *planes;
    const uint8_t *fog_table;
    RS8PixelFog pixel_fog;
    RS8Output9 output;
    RS8Depth9 depth;
    RS8Layer next, third;
    float bump[6];
    RS8Multiple9 *multiple;
    bool counting, clip_tl, sprite;
    ND2Stipple *stipple;
    ND2PixelStats *perf; // optional Glide counters, independent of a D3D occlusion query
    const RS8ClipColors *colors;
    const uint16_t *origins; // optional legacy mip group per triangle
    const uint8_t *skip_last; // line endpoint exclusion, one byte per face
    unsigned samples;
    unsigned pass; // sample position and enabled mask for interpolation
    unsigned aa; // draw modifiers, zero for a single sample
    RS8Offset offset; // selected sample during object-space replay
} RS8Target;

static unsigned rs8_sample_count(unsigned aa)
{
    if ((aa & RS8_H5_AA8) == RS8_H5_AA8) return 8;
    return aa & RS8_AA9 ? 9 : aa & RS8_AA2 ? 2 : aa & RS8_AA4 ? 4 : 0;
}

static RS8View rs8_sample_view(RS8View v, unsigned i)
{
    v.color += i * (ND2_GPU_BYTES / 2);
    v.depth += i * (ND2_GPU_BYTES / 2);
    if (v.xrgb) v.xrgb += i * (ND2_GPU_BYTES / 4);
    if (v.d24s8) v.d24s8 += i * (ND2_GPU_BYTES / 4);
    return v;
}

static bool rs8_target(RS8Target *r, V2Card *pair, unsigned count, ND2 *d, const RS8Packet *q)
{
    ND2Layout layout = nd2_layout(q->width, q->height);
    if (!d->pixels || !q->width || !q->height ||
        q->width > ND2_GPU_LARGE_EDGE || q->height > ND2_GPU_LARGE_EDGE ||
        (layout && (pair || !nd2_layout_supported(d, layout) || !nd2_paged(d->state.active) ||
                    (q->op & RS8_AA) ||
                    (q->version == RS8_VERSION_XRGB) == (d->state.active == ND2_RGB565))) ||
        (q->version != RS8_VERSION && (pair || q->version != RS8_VERSION_XRGB)) ||
        q->size != sizeof(*q) || q->cards != count ||
        (count != 1 && count != 2)) return false;
    if (!pair) {
        if (!d->gpu || count != 1) return false;
        bool wide = q->version == RS8_VERSION_XRGB;
        unsigned words = nd2_plane_words(layout);
        r->view[0] = (RS8View){d->gpu, d->gpu + words, nd2_plane_pitch(layout),
            wide ? (uint32_t *)d->gpu + words : NULL,
            q->op & RS8_D24S8 ? rs8_packed_plane(d, wide, words) : NULL};
    } else if (d->gpu || (count == 2 && !v2_linked(pair, pair + 1))) return false;
    for (unsigned i = 0; pair && i < count; ++i) {
        V2Card *c = pair + i;
        V2Surface surface, *s = &surface;
        if (!c->enabled || c->front > 1 || c->front != pair->front || c->pending || c->reg[V2_INIT0/4] ||
            c->reg[V2_LFB_MODE/4] != 64 || c->reg[V2_CMD_DEPTH/4] || c->reg[V2_CMD_HOLES/4] ||
            !v2_surface(c, s) || s->width < q->width || s->height < q->height ||
            s->step != count || s->phase != i || s->words > V2_WORDS / 3) return false;
        r->view[i] = (RS8View){c->frame + (c->front ^ 1) * s->words,
                               c->frame + 2 * s->words, s->stride, NULL, NULL};
    }
    r->chip = pair;
    r->ram = (const uint8_t *)d->pixels;
    r->epoch = d->texture_epoch;
    r->q = q;
    r->scissor = (RS8Rect){0};
    r->planes = NULL;
    r->fog_table = NULL;
    r->pixel_fog = (RS8PixelFog){0};
    r->output = (RS8Output9){0};
    r->depth = (RS8Depth9){.d24s8 = !!r->view[0].d24s8};
    r->next = r->third = (RS8Layer){0};
    r->counting = r->clip_tl = r->sprite = false;
    r->perf = !pair && d->counting_pixels ? &d->stats : NULL;
    r->stipple = r->perf && d->stipple.mode ? &d->stipple : NULL;
    r->multiple = NULL;
    r->colors = NULL;
    r->origins = NULL;
    r->skip_last = NULL;
    r->samples = 0;
    r->aa = 0;
    r->pass = 0;
    r->offset = (RS8Offset){0};
    memset(r->bump, 0, sizeof r->bump);
    return true;
}

static bool rs8_range(unsigned addr, unsigned size)
{
    return addr && addr < 0x80000000u && size <= 0x80000000u - addr;
}

// Callers bound the copy by stream kind before requesting any pages.
static bool rs8_copy_pages(ND2 *d, void *dest, unsigned addr, unsigned size)
{
    if (!rs8_range(addr, size) || !d->page) return false;
    uint8_t *out = dest;
    while (size) {
        unsigned off = addr & (ND2_PAGE - 1);
        unsigned n = ND2_PAGE - off < size ? ND2_PAGE - off : size;
        const uint8_t *page = d->page(d->context, addr - off, false);
        if (!page) return false;
        memcpy(out, page + off, n);
        out += n;
        addr += n;
        size -= n;
    }
    return true;
}

static bool rs8_read(ND2 *d, void *dest, unsigned addr, unsigned size)
{
    return size <= RS8_MAX_INDICES && rs8_copy_pages(d, dest, addr, size);
}

static float rs8_float(unsigned word)
{
    float v;
    memcpy(&v, &word, sizeof v);
    return v;
}

static bool rs8_layer_state(const RS8Stage *t)
{
    return t->color >= 1 && (rs8_color_op(t->color) || rs8_bump(t->color)) &&
           rs8_alpha_op(t->alpha) && rs8_address_valid(t) &&
           t->mag >= 1 && t->mag <= 2 && t->min >= 1 && t->min <= RS8_MIN_LIMIT &&
           rs8_mip_valid(t) && rs8_operands_valid(t);
}

static bool rs8_layer_ok(const RS8Image *image, const RS8Stage *t, unsigned limit)
{
    bool valid = image->format == RS8_COLOR_ONLY ? !image->levels && rs8_untextured(t) :
                  rs8_image_valid(image, XPDM_HEAP, limit) && rs8_matches_image(t->color, image->format);
    return valid && rs8_layer_state(t);
}

static bool rs8_style_ok(const RS8Packet *q, unsigned limit)
{
    const RS8Style *s = &q->style;
    if ((rs8_is_1555(s->dither) || rs8_is_eq565(s->dither)) &&
        (q->version != RS8_VERSION || !rs8_glide_eq_valid(s->dither) ||
         (rs8_is_1555(s->dither) && s->z == RS8_GLIDE_ALPHA))) return false;
    if (s->cull < 1 || s->cull > 3 || (s->shade != RS8_SHADE_PERSPECTIVE && (s->shade < 1 || s->shade > 2)) ||
        (s->z == RS8_GLIDE_ALPHA ? q->version != RS8_VERSION || s->compare_z != 8 ||
             !rs8_glide_alpha_valid(s->bias) || s->write_z > 1 :
             s->z > 1 && (s->z <= RS8_GLIDE_Z || s->z > RS8_GLIDE_Z + 4)) ||
        (s->z && (s->compare_z < 1 || s->compare_z > 8)) ||
        (s->test && (s->compare < 1 || s->compare > 8 || s->reference > 255)) ||
        ((s->blend & 7) && (!rs8_blend_factor(s->source) || !rs8_blend_factor(s->destination)))) return false;
    return !rs8_active(&q->image) || rs8_layer_ok(&q->image, &s->stage, limit);
}

static uint16_t rs8_index16(const uint8_t *p)
{
    uint16_t n;
    memcpy(&n, p, 2);
    return n;
}

static unsigned rs8_index32(const uint8_t *p)
{
    uint32_t n;
    memcpy(&n, p, 4);
    return n;
}

// Each topology has a distinct stride for DWORD indices. In particular
// an eight-byte triangle is still three WORDs and the old edge flags.
static inline bool rs8_wide_indices(const RS8Packet *q)
{
    if (!q->indices) return false;
    if (q->primitive == RS8_SINGLE) return q->index_stride == 12;
    if (q->primitive == RS8_LINES || q->primitive == RS8_LINES_LAST) return q->index_stride == 8;
    return q->index_stride == 4;
}

// The DP2 stream starts at MinIndex. Subtract that minimum by unsigned
// addition. Reject positive biases for DWORDs so a large index cannot
// wrap into the referenced span. WORDs also accept the old base offsets.
static bool rs8_index_span(const RS8Packet *q)
{
    unsigned count = q->bytes / q->stride;
    if (rs8_wide_indices(q))
        return count <= RS8_INDEX32_VERTICES && 0u - q->start <= RS8_INDEX32_VERTICES - count;
    return count <= RS8_MAX_VERTICES &&
           (q->start <= 65535 || (q->indices && q->start >= 0u - 65535u));
}

// The runtime often reuses a large vertex buffer for many small draws.
// Keep a translation only while the current CPU is in this synchronous
// call. A vertex crossing a page must be copied from two validated pages.
#include "gather9.h"

static bool rs8_source(const RS8Packet *q, RS8Reader *r, unsigned index,
                        const uint8_t **out, uint8_t split[RS8_MAX_STRIDE])
{
    if (index >= q->bytes / q->stride) return false;
    if (q->vertices >> 31) {
        if (!r->gather.count && !rs8_gather_open(r, q)) return false;
        if (!rs8_gather_vertex(r, index, split)) return false;
        *out = split;
        return true;
    }
    unsigned addr = q->vertices + q->stride * index, off = addr & (ND2_PAGE - 1);
    const uint8_t *src;
    if (off + q->stride <= ND2_PAGE) {
        if (!r->page || r->base != addr - off) {
            r->base = addr - off;
            r->page = r->d->page(r->d->context, r->base, false);
            if (!r->page) return false;
        }
        src = r->page + off;
    } else {
        if (q->stride > RS8_MAX_STRIDE || !rs8_read(r->d, split, addr, q->stride)) return false;
        src = split;
    }
    *out = src;
    return true;
}

// XYZRHW may include a point size and one to four floats per set even
// when the current fixed-function stage samples only U and V. Compute
// the byte boundaries once per draw for both screen-space decoders.
static bool rs8_screen_offsets(const RS8Packet *q, unsigned offset[9])
{
    unsigned sets = (q->fvf >> 8) & 15;
    unsigned wide = RS8_FVF_DIFFUSE4 | RS8_FVF_SPECULAR4;
    if (sets > 8 || (q->fvf & (0xf01fu & ~(RS8_FVF_FOG | wide))) != 4 ||
        ((q->fvf & RS8_FVF_DIFFUSE4) && !(q->fvf & 64)) ||
        ((q->fvf & RS8_FVF_SPECULAR4) && !(q->fvf & 128)) ||
        (sets < 8 && (q->fvf >> (16 + sets * 2)))) return false;
    offset[0] = 16 + 4 * (!!(q->fvf & 32) + !!(q->fvf & 64) + !!(q->fvf & 128) + !!(q->fvf & RS8_FVF_FOG));
    offset[0] += 12 * (!!(q->fvf & RS8_FVF_DIFFUSE4) + !!(q->fvf & RS8_FVF_SPECULAR4));
    for (unsigned i = 0; i < sets; ++i)
        offset[i+1] = offset[i] + 4 * ((((q->fvf >> (16 + 2*i)) + 1) & 3) + 1);
    return q->stride == offset[sets];
}

static inline void rs8_screen_uv(float *uv, const uint8_t *src, const unsigned offset[9],
                                  unsigned set, unsigned sets)
{
    set = rs8_coord_index(set);
    if (set >= sets) return;
    // The destination has already been zeroed. A 1D set supplies U only.
    if (offset[set+1] - offset[set] == 4) memcpy(uv, src + offset[set], 4);
    else memcpy(uv, src + offset[set], 8);
}

// Read both packed D3DCOLOR and unaligned SWVP FLOAT4 fields. For a
// programmable SM3 input keep the original range and all four lanes.
static inline const uint8_t *rs8_screen_color(const uint8_t *src, unsigned wide,
                                              uint32_t *packed, RS8Color *full)
{
    if (wide) {
        RS8Color c;
        memcpy(&c, src, sizeof c);
        if (full) *full = c;
        *packed = rs8_pack(c);
        return src + 16;
    }
    memcpy(packed, src, 4);
    if (full) *full = rs8_rgba(*packed);
    return src + 4;
}

static bool rs8_fog_plane(RS8Vertex *v, const uint8_t *src)
{
    memcpy(&v->fog, src + 16, 4);
    return fabsf(v->fog) <= 65536.f;
}

// The position is the first four floats of every screen-space layout.
// NT5 software vertex processing can emit NaN after projection. Discard
// only the affected primitive, before snapping or expanding its vertices.
// Keep reading the remaining indices, spans and positions on that primitive.
static inline bool rs8_screen_position(RS8Vertex *v, const uint8_t *src, bool *discard, bool point)
{
    memcpy(v, src, 16);
    // Only the point expander clips the complete footprint in double
    // before any grid conversion. Raw Metal centres still need the
    // ordinary guard band and can fall back to the expander.
    float limit = point ? FLT_MAX : 8192.f;
    if (fabsf(v->x) > limit || fabsf(v->y) > limit || fabsf(v->z) > 65536.f) return false;
    if (isnan(v->x) || isnan(v->y) || isnan(v->z)) *discard = true;
    return true;
}

static bool rs8_decode_vertex(RS8Vertex *v, const RS8Packet *q, const RS8Layer *next,
                              const RS8Layer *third, RS8Reader *r, unsigned index, const unsigned offset[9],
                              bool *discard)
{
    uint8_t split[RS8_MAX_STRIDE];
    const uint8_t *src;
    if (!rs8_source(q, r, index, &src, split)) return false;
    if (!rs8_screen_position(v, src, discard, false)) return false;
    if (*discard) return true;
    const uint8_t *attributes = src + 16 + 4 * !!(q->fvf & 32);
    v->diffuse = 0xffffffffu;
    v->secondary = 0xffffffffu;
    if (q->fvf & 64) attributes = rs8_screen_color(attributes, q->fvf & RS8_FVF_DIFFUSE4, &v->diffuse, NULL);
    if (q->fvf & 128) attributes = rs8_screen_color(attributes, q->fvf & RS8_FVF_SPECULAR4, &v->secondary, NULL);
    v->fog = 0.f;
    if ((q->style.fog & RS8_FOG_FBI) && !rs8_fog_plane(v, src)) return false;
    if (q->fvf & RS8_FVF_FOG) {
        memcpy(&v->fog, attributes, 4);
        if (!isfinite(v->fog)) return false;
        if (q->style.fog != RS8_FOG_FACTOR) v->far_z = 0.f;
    }
    v->u = v->v = v->u1 = v->v1 = v->u2 = v->v2 = 0;
    unsigned sets = (q->fvf >> 8) & 15;
    if (sets) {
        if (third && third->image.levels) rs8_screen_uv(&v->u2, src, offset, third->stage.coord, sets);
        if (next->image.levels) rs8_screen_uv(&v->u1, src, offset, next->stage.coord, sets);
        if (q->image.levels) rs8_screen_uv(&v->u, src, offset, q->style.stage.coord, sets);
    }
    if (!q->image.levels && !next->image.levels && !(third && third->image.levels) &&
        !rs8_eye_fog(q->style.fog) && q->style.shade != RS8_SHADE_PERSPECTIVE) v->rw = 1.f;
    return true;
}

static inline bool rs8_uv_range(RS8Color t)
{
    return fabsf(t.x) <= 0x1p27f && fabsf(t.y) <= 0x1p27f &&
           fabsf(t.z) <= 0x1p27f && fabsf(t.w) <= 0x1p27f;
}

static inline void rs8_reverse(RS8Vertex *v, RS8PSUV *attr)
{
    if (v) {
        RS8Vertex swap = v[1];
        v[1] = v[2];
        v[2] = swap;
    }
    if (attr) {
        RS8PSUV temp = attr[1];
        attr[1] = attr[2];
        attr[2] = temp;
    }
}

// Only ordinary fixed-function textures with no mip blending are
// eligible. Select the mip footprint and bilinear weights independently.
static inline unsigned rs8_fixed_sampling(const RS8Target *r)
{
    if ((!rs8_legacy_mips && !rs8_legacy_filter) || r->chip || r->sprite) return 0;
    const RS8Packet *q = r->q;
    if (q->primitive == RS8_POINTS || rs8_is_line(q->primitive) || q->style.cull == RS8_SMOOTH_CULL) return 0;
    bool mip = false, linear = false;
    for (unsigned i = 0; i < 3; ++i) {
        const RS8Layer *layer = i == 1 ? &r->next : &r->third;
        const RS8Image *image = i ? &layer->image : &q->image;
        const RS8Stage *s = i ? &layer->stage : &q->style.stage;
        if (!image->levels) continue;
        if (rs8_bump(s->color) || s->min != s->mag || s->min > 2 || (s->v & RS8_GLIDE_MIP_BITS)) return 0;
        if (s->min == 2) linear = true;
        if (image->levels > 1 && (s->mip & 3) > 1) {
            if ((s->mip & 3) != 2) return 0;
            mip = true;
        }
    }
    _Static_assert(ND2_GPU_LARGE_EDGE < 32768, "packed sampling flags");
    unsigned extent = mip && rs8_legacy_mips ? q->width | (q->height << 16) : 0;
    return linear && rs8_legacy_filter ? extent | RS8_FILTER_5 : extent;
}

// The projected bounds select the first 2x2 group before coverage
// rounds either axis to 1/16. A zero entry requests the normal snapped
// bounds (e.g. for a new triangle generated by clipping).
static inline uint16_t rs8_projected_origin(const RS8Packet *q, const RS8Vertex *v)
{
    if (v[0].rw == v[1].rw && v[0].rw == v[2].rw) return 0;
    RS8UV a = {v[0].x, v[0].y}, b = {v[1].x, v[1].y}, c = {v[2].x, v[2].y};
    return (uint16_t)(4u | rs8_legacy_origin(a, b, c, q->width | (q->height << 16)));
}

// Step converts back to the units used for edge equations and tile bins.
// The indexed rasterizer still creates clip intersections at 1/256.
static inline RS8MeshGrid rs8_raster_grid(bool four_bits)
{
    if (four_bits) return (RS8MeshGrid){16.f, 1.f / 16.f, RS8_GRID / 16, 0.f};
    return (RS8MeshGrid){RS8_GRID, 1.f / RS8_GRID, 1, 3.f / 2048.f};
}

// A midpoint on the legacy 1/16-pixel grid belongs to the even
// coordinate. Keep the other grids independent of the guest FP mode.
static inline float rs8_snap_xy(float x, RS8MeshGrid grid)
{
    float scaled = x * grid.scale;
    return rs8_legacy_profile && grid.step > 1 ? __builtin_roundevenf(scaled) : roundf(scaled);
}

// NT5's RGB device still shades a transformed triangle when one corner
// has a NaN texture coordinate. The affected axis samples at zero across
// the face. Keep interpolation on the other axis and on unrelated stages.
// Check all three values before replacing any, even for a shared index.
static bool rs8_screen_axis(float *a, float *b, float *c)
{
    if (fabsf(*a) > 0x1p27f || fabsf(*b) > 0x1p27f || fabsf(*c) > 0x1p27f) return false;
    if (isnan(*a) || isnan(*b) || isnan(*c)) *a = *b = *c = 0.f;
    return true;
}

static bool rs8_screen_axes(RS8Vertex *v)
{
    return rs8_screen_axis(&v[0].u, &v[1].u, &v[2].u) &&
           rs8_screen_axis(&v[0].v, &v[1].v, &v[2].v) &&
           rs8_screen_axis(&v[0].u1, &v[1].u1, &v[2].u1) &&
           rs8_screen_axis(&v[0].v1, &v[1].v1, &v[2].v1) &&
           rs8_screen_axis(&v[0].u2, &v[1].u2, &v[2].u2) &&
           rs8_screen_axis(&v[0].v2, &v[1].v2, &v[2].v2);
}

// Set up interpolation on the same snapped positions as coverage.
// The attributes belong to the vertices. Moving Z, reciprocal W or UV
// to compensate for this last fractional step would move the plane a
// second time relative to indexed draws on the GPU.
// Perform culling before evaluating attributes. Software T&L may leave
// unused texture coordinates undefined on a back face. Never interpolate
// an invalid coordinate on a visible face, even in a deferred draw.
static bool rs8_prepare_corners(const RS8Packet *q, RS8Vertex *v, unsigned *budget, bool *keep,
                                RS8PSUV *attr, unsigned *index, bool four_bits, bool screen_uv)
{
    V2Point p[3];
    int left = (int)q->width, top = (int)q->height, right = 0, bottom = 0;
    RS8MeshGrid grid = rs8_raster_grid(four_bits);
    // A triangle just left of a pixel centre can still cover one of
    // its samples, including at the top and left viewport edges.
    int radius = q->preserve_winding & 2 ? 96 : 0;
    for (unsigned i = 0; i < 3; ++i) {
        int x = (int)rs8_snap_xy(v[i].x, grid) * grid.step;
        int y = (int)rs8_snap_xy(v[i].y, grid) * grid.step;
        p[i] = (V2Point){x, y};
        if (x / RS8_GRID < left) left = x / RS8_GRID;
        if (y / RS8_GRID < top) top = y / RS8_GRID;
        int x1 = (x + radius + RS8_GRID - 1) / RS8_GRID;
        int y1 = (y + radius + RS8_GRID - 1) / RS8_GRID;
        if (x1 > right) right = x1;
        if (y1 > bottom) bottom = y1;
    }
    int64_t area = v2_side(p[0], p[1], p[2]);
    *keep = false;
    if (!area || (area > 0 && q->style.cull == 2) || (area < 0 && q->style.cull == 3)) return true;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > (int)q->width) right = (int)q->width;
    if (bottom > (int)q->height) bottom = (int)q->height;
    if (right <= left || bottom <= top) return true;
    unsigned cost = (unsigned)(right - left) * (unsigned)(bottom - top);
    // A projected line is at most one pixel wide across its major
    // axis (perpendicular for MSAA). Bound scanlines and samples, not
    // empty corners of its potentially full-screen rectangle.
    if (rs8_is_line(q->primitive)) {
        unsigned scale = q->style.cull == RS8_SMOOTH_CULL ? 6u : 2u;
        unsigned span = scale * ((unsigned)(right-left) + (unsigned)(bottom-top));
        if (cost > span) cost = span;
    } else {
        // A thin diagonal can cross a whole target while touching very few
        // samples. The unit cells of covered pixels fit in the triangle
        // expanded by one pixel per side, even for offset samples. Inside
        // the clipped box this adds at most 2*(width+height)+4 cells.
        // Charge twice the triangle area to keep the full cost of ordinary
        // screen quads. The tile list has its own separate reference limit.
        uint64_t twice = (uint64_t)(area < 0 ? -area : area);
        uint64_t bound = (twice + RS8_UNIT_AREA - 1) / RS8_UNIT_AREA +
                         2u * ((unsigned)(right-left) + (unsigned)(bottom-top)) + 4;
        if (bound < cost) cost = (unsigned)bound;
    }
    if (cost > *budget) return false;
    *budget -= cost;
    // A nearly singular projection can give one corner a very large UV
    // even on a small, visible triangle. Keep derivatives bounded here.
    // The sampler reduces the interpolated result before texel indexing.
    if (rs8_active(&q->image)) for (unsigned i = 0; i < 3; ++i) {
        if (!(v[i].rw > 1.e-18f && v[i].rw <= 1.e18f)) return false;
        if (!(fabsf(v[i].u) <= 0x1p27f && fabsf(v[i].v) <= 0x1p27f &&
              fabsf(v[i].u1) <= 0x1p27f && fabsf(v[i].v1) <= 0x1p27f &&
              fabsf(v[i].u2) <= 0x1p27f && fabsf(v[i].v2) <= 0x1p27f)) {
            if (!screen_uv || !rs8_screen_axes(v)) return false;
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        v[i].x = p[i].x / (float)RS8_GRID;
        v[i].y = p[i].y / (float)RS8_GRID;
    }
    // Two-sided triangles keep their winding up to the point where
    // we can store the side independently of the coverage equations.
    if (area < 0 && !(q->preserve_winding & 1)) {
        rs8_reverse(v, attr);
        if (index) {
            unsigned swap = index[1];
            index[1] = index[2];
            index[2] = swap;
        }
    }
    *keep = true;
    return true;
}

static bool rs8_order_corners(const RS8Packet *q, RS8Vertex *v, unsigned *budget, bool *keep,
                              RS8PSUV *attr, unsigned *index, bool four_bits)
{
    return rs8_prepare_corners(q, v, budget, keep, attr, index, four_bits, false);
}

static bool rs8_order_face(const RS8Packet *q, RS8Vertex *v, unsigned *budget, bool *keep,
                           RS8PSUV *attr)
{
    return rs8_order_corners(q, v, budget, keep, attr, NULL, false);
}

static bool rs8_face(const RS8Packet *q, RS8Vertex *v, unsigned *budget, bool *keep)
{
    return rs8_order_corners(q, v, budget, keep, NULL, NULL, rs8_four_bit_grid);
}

// Both transformed and object-space draws use the same DP2 order.
static unsigned rs8_vertex_index(const RS8Packet *q, const uint8_t *ix, unsigned j, unsigned i)
{
    if (q->primitive == RS8_SINGLE) {
        if (!ix) return q->start + 3*j + i;
        const uint8_t *p = ix + q->index_stride * j;
        return q->start + (q->index_stride == 12 ? rs8_index32(p + 4*i) : rs8_index16(p + 2*i));
    }
    // Preserve the established order for smooth shading. Flat
    // shading takes the colour from the leading strip vertex or
    // the first outer fan vertex, even when clipping removes it.
    unsigned n;
    if (q->style.shade == 1) {
        if (q->primitive == RS8_FAN) n = i == 2 ? 0 : j + 1 + i;
        else n = j + (i && (j & 1) ? 3 - i : i);
    } else n = q->primitive == RS8_FAN ? (i ? j + i : 0) : j + (i < 2 ? (i ^ (j & 1)) : 2);
    if (!ix) return q->start + n;
    return q->start + (q->index_stride == 4 ? rs8_index32(ix + 4*n) : rs8_index16(ix + 2*n));
}

static bool rs8_input(const ND2 *d, const RS8Packet *q, unsigned stride, unsigned *size)
{
    bool list = q->primitive == RS8_SINGLE;
    if (stride != q->stride || !stride || stride > RS8_MAX_STRIDE || !d->page ||
        !rs8_vertex_range(q) || q->bytes < stride || q->bytes % stride || !rs8_index_span(q) ||
        q->count > RS8_MAX_PRIMITIVES || !q->count ||
        q->primitive < RS8_SINGLE || q->primitive > RS8_FAN) return false;
    if (rs8_wide_indices(q)) {
        if (!d->gpu) return false;
    } else if (q->indices ? list ? q->index_stride != 6 && q->index_stride != 8 : q->index_stride != 2
                          : q->index_stride != 0) return false;
    *size = q->index_stride * (q->count + (list ? 0 : 2));
    return *size <= RS8_MAX_INDICES;
}

// D3DTSS_TEXCOORDINDEX selects one of eight sets. If that set is
// missing, the fixed-function sampler uses (0,0) with normal filtering,
// addressing and mip rules. Reject generators on transformed vertices.
static inline bool rs8_screen_layers(const RS8Packet *q, const RS8Layer *next, const RS8Layer *third)
{
    return (!q->image.levels || rs8_coord_index(q->style.stage.coord) < 8) &&
           (!next || !next->image.levels || rs8_coord_index(next->stage.coord) < 8) &&
           (!third || !third->image.levels || rs8_coord_index(third->stage.coord) < 8);
}

#include "wrap8.h"

// Store the optional per-face origins immediately after the vertices.
// They grow and compact with the triangles, with no separate allocation.
// A screen-space draw also stages its index bytes at the end.
static RS8Vertex *rs8_vertex_storage(RS8Vertex *vertices, unsigned old_capacity, unsigned capacity,
                                     uint16_t **origins, unsigned extra)
{
    size_t bytes = 3 * sizeof(*vertices) + (origins ? sizeof(**origins) : 0);
    RS8Vertex *p = realloc(vertices, capacity * bytes + extra);
    if (p && origins) {
        *origins = (uint16_t *)(p + 3 * capacity);
        if (old_capacity) memmove(*origins, p + 3 * old_capacity, old_capacity * sizeof(**origins));
    }
    return p;
}

// Validate an entire draw before touching either frame buffer. No pointer
// into a CPU page survives this function, even if the draw is deferred.
static RS8Vertex *rs8_vertices(ND2 *d, RS8Packet *q, const RS8Layer *next, const RS8Layer *third,
                                uint16_t **origins)
{
    unsigned coords = (q->fvf >> 8) & 15;
    // An absent SPECULAR is white as a texture argument. It must
    // not add a white highlight after the texture cascade.
    if (!(q->fvf & 128)) q->style.specular = 0;
    unsigned size, offset[9];
    if (!rs8_screen_offsets(q, offset) || !rs8_screen_layers(q, next, third) ||
        !rs8_input(d, q, offset[coords], &size)) return NULL;
    RS8Vertex *verts = rs8_vertex_storage(NULL, 0, q->count, origins, size);
    if (!verts) return NULL;
    uint8_t *ix = origins ? (uint8_t *)(*origins + q->count) : (uint8_t *)(verts + 3 * q->count);
    RS8Reader reader = {.d = d};
    if (size && !rs8_read(d, ix, q->indices, size)) goto bad;
    unsigned wrap = rs8_wrap_layers(q, next, third);
    // Cap worst-case overdraw independently of the vertex/index byte cap.
    unsigned budget = 128 * 1024 * 1024, visible = 0;
    for (unsigned j = 0; j < q->count; ++j) {
        RS8Vertex *v = verts + 3 * visible;
        bool discard = false;
        for (unsigned i = 0; i < 3; ++i) {
            unsigned n = rs8_vertex_index(q, size ? ix : NULL, j, i);
            if (!rs8_decode_vertex(v + i, q, next, third, &reader, n, offset, &discard)) goto bad;
        }
        if (discard) continue;
        if (wrap) rs8_wrap_screen(wrap, v);
        if (origins) (*origins)[visible] = rs8_projected_origin(q, v);
        bool keep;
        if (!rs8_prepare_corners(q, v, &budget, &keep, NULL, NULL, rs8_four_bit_grid,
                                 d->gpu && q->style.shade != RS8_SHADE_PERSPECTIVE)) goto bad;
        visible += keep;
    }
    q->count = visible;
    return verts;
bad:
    free(verts);
    return NULL;
}

static inline void rs8_clear_words(uint32_t *dst, unsigned count, unsigned mask, unsigned fill)
{
    if (mask == 0xffffffffu) {
        if (!fill || fill == mask) memset(dst, fill & 255u, count * sizeof(*dst));
        else for (unsigned i = 0; i < count; ++i) dst[i] = fill;
    } else for (unsigned i = 0; i < count; ++i) dst[i] = (dst[i] & ~mask) | (fill & mask);
}

static void rs8_clear(RS8Target *r)
{
    const RS8Packet *q = r->q;
    bool color = (q->clear & 1) && !(r->multiple && r->multiple->first.format);
    uint16_t rgb = v2_rgb(q->background);
    uint32_t wide = q->background & ~rs8_opaque_mask(q->style.blend);
    float depth;
    memcpy(&depth, &q->clear_z, 4);
    bool narrow = rs8_is_s1(r->depth);
    uint16_t z = (uint16_t)rs8_z(depth);
    unsigned mask = (q->clear & 2 ? 0xffffff00u : 0) | (q->clear & 4 ? 255u : 0);
    unsigned rgba = ~0u;
    if (q->clear > 7) {
        rgba = rs8_color_write((~(q->clear >> 4) & 15) << 3, 0, ~0u, true);
        mask &= 0xffffff00u | ((q->clear >> 8) & 255);
    }
    unsigned fill = r->depth.d24s8 ? (rs8_z24(depth) << 8) | (q->clear_stencil & 255u) : 0;
    if (rs8_is_float_z(r->depth) || rs8_is_z32u(r->depth)) {
        mask = q->clear & 2 ? ~0u : 0u;
        fill = rs8_is_z32u(r->depth) ? rs8_z32u(depth) : rs8_z32f(depth);
    } else if (rs8_is_z20e4(r->depth)) {
        fill = (rs8_pack20e4(rs8_z32f(depth)) << 8) | (q->clear_stencil & 255u);
    }
    // The RS-GPU planes have a fixed pitch. A full-width clear
    // needs no row walks or per-pixel loads of packet fields. The
    // per-card counters and alternating scan lines belong to the V2 path.
    if (r->perf) nd2_count_pixels(r->perf, 0, 0, 0, 0, (q->right - q->left) * (q->bottom - q->top));
    const RS8View *v = r->view;
    if (!narrow && !r->chip && !q->left && q->right == v->stride) {
        unsigned at = q->top * v->stride, n = (q->bottom - q->top) * v->stride;
        if (color) {
            if (v->xrgb) {
                rs8_clear_words(v->xrgb + at, n, rgba, wide);
            } else {
                uint16_t *out = v->color + at;
                if (!rgb) memset(out, 0, n * sizeof(*out));
                else for (unsigned i = 0; i < n; ++i) out[i] = rgb;
            }
        }
        if (v->d24s8 && mask) rs8_clear_words(v->d24s8 + at, n, mask, fill);
        else if (q->clear & 2) {
            uint16_t *out = v->depth + at;
            if (z == 65535 || !z) memset(out, z & 255, n * sizeof(*out));
            else for (unsigned i = 0; i < n; ++i) out[i] = z;
        }
        return;
    }
    unsigned bits15 = (q->clear & 2 ? 0xfffeu : 0) | (q->clear & 4 ? 1u : 0);
    unsigned fill15 = narrow ? (rs8_z15(depth) << 1) | (q->clear_stencil & 1) : 0;
    for (unsigned y = q->top; y < q->bottom; ++y) {
        unsigned i = y & (q->cards - 1);
        RS8View *s = r->view + i;
        unsigned row = (y / q->cards) * s->stride;
        uint16_t *dst = s->color + row;
        uint16_t *aux = s->depth + row;
        if (color) {
            if (s->xrgb) {
                rs8_clear_words(s->xrgb + row + q->left, q->right - q->left, rgba, wide);
            } else for (unsigned x = q->left; x < q->right; ++x) dst[x] = rgb;
            if (r->chip) {
                r->chip[i].fragments += q->right - q->left;
                v2_count(r->chip + i, V2_PIX_OUT, q->right - q->left);
            }
        }
        if (narrow && bits15) {
            for (unsigned x = q->left; x < q->right; ++x)
                aux[x] = (uint16_t)((aux[x] & ~bits15) | (fill15 & bits15));
        } else if (s->d24s8 && mask)
            rs8_clear_words(s->d24s8 + row + q->left, q->right - q->left, mask, fill);
        else if (q->clear & 2) for (unsigned x = q->left; x < q->right; ++x) aux[x] = z;
    }
}

static inline RS8UV rs8_uv(const RS8Vertex *v, unsigned layer)
{
    return layer == 2 ? (RS8UV){v->u2, v->v2} :
           layer == 1 ? (RS8UV){v->u1, v->v1} : (RS8UV){v->u, v->v};
}

static inline float rs8_layer_lod(const RS8Image *m, const RS8Vertex *v, RS8Color step,
                                  unsigned layer, unsigned extent)
{
    return rs8_quad_lod(step, rs8_uv(v, layer), rs8_uv(v+1, layer), rs8_uv(v+2, layer),
                        m->width, m->height, extent != 0);
}

static inline RS8Basis rs8_basis(const RS8Vertex *v, float inverse, bool smooth)
{
    return rs8_screen_basis(v[1].x - v[0].x, v[1].y - v[0].y,
                            v[2].x - v[0].x, v[2].y - v[0].y, inverse, smooth);
}

static inline RS8Color rs8_layer_filter(const uint8_t *ram, const RS8Image *im, const RS8Stage *s,
                                        RS8UV uv, float lod, const RS8Vertex *v, RS8Color step, unsigned layer,
                                        bool sprite, bool five_bits)
{
    if (s->min <= 3) return rs8_filter_texture(ram, im, s, uv, lod, five_bits);
    RS8Color g = sprite ? rs8_sprite_gradient(v->u2) :
                         rs8_quad_gradient(step, rs8_uv(v, layer), rs8_uv(v+1, layer), rs8_uv(v+2, layer));
    return rs8_filter_grad(ram, im, s, uv, lod, g, 0.f);
}

static inline float rs8_sprite_lod(const RS8Image *m, const RS8Vertex *v)
{
    float side = (m->width > m->height ? m->width : m->height) * v->u2;
    return rs8_footprint_lod(side * side);
}

// Only an affine face has a single footprint valid for the whole triangle.
static float rs8_lod(const RS8Image *m, const RS8Vertex *v, RS8Basis basis, unsigned layer, unsigned extent)
{
    if (!m->levels || v[0].rw != v[1].rw || v[1].rw != v[2].rw) return 0.f;
    return rs8_layer_lod(m, v, rs8_affine_step(basis), layer, extent);
}

// Match the distance from the far plane used by indexed Metal draws.
// Preserve the original Z for slope bias, constant depth and XYZRHW.
static inline bool rs8_far_plane(const RS8Target *r, const RS8Vertex *v)
{
    return r->q->style.z == 1 && r->q->style.fog != RS8_FOG_FACTOR &&
           v[0].z >= .5f && v[1].z >= .5f && v[2].z >= .5f &&
           (v[0].z != v[1].z || v[0].z != v[2].z) &&
           (v[0].far_z > 0.f || v[1].far_z > 0.f || v[2].far_z > 0.f);
}

// Evaluate the two other texels with the original bump-map footprint.
// They belong to the same face even if depth rejected those neighbours.
static RS8Color rs8_bump_filter(const RS8Target *r, const RS8Vertex *v, RS8Color step, unsigned layer,
                                unsigned x, unsigned y, RS8UV uv, RS8Color t, float lod, RS8UV displaced)
{
    const RS8Image *im = layer ? &r->next.image : &r->q->image;
    const RS8Stage *s = layer ? &r->next.stage : &r->q->style.stage;
    const RS8Layer *env = layer ? &r->third : &r->next;
    RS8Color source = rs8_quad_gradient(step, rs8_uv(v, layer), rs8_uv(v+1, layer), rs8_uv(v+2, layer));
    ++layer;
    RS8Color surface = rs8_quad_gradient(step, rs8_uv(v, layer), rs8_uv(v+1, layer), rs8_uv(v+2, layer));
    RS8UV u = uv + ((x & 1) ? -source.xy : source.xy);
    RS8UV w = uv + ((y & 1) ? -source.zw : source.zw);
    RS8Color across = rs8_filter_grad(r->ram, im, s, u, lod, source, 0.f);
    RS8Color down = rs8_filter_grad(r->ram, im, s, w, lod, source, 0.f);
    RS8Color matrix = {r->bump[0], r->bump[1], r->bump[2], r->bump[3]};
    RS8Color g = rs8_bump_gradient(surface, matrix, t, across, down, x, y);
    float level = rs8_gradient_lod(g, env->image.width, env->image.height);
    return rs8_filter_grad(r->ram, &env->image, &env->stage, displaced, level, g, 0.f);
}

// A bump stage changes only the following lookup. CURRENT keeps the
// previous colour, including the base layer of a three-stage material.
static RS8UV rs8_perturb(RS8UV uv, RS8Color t, const float m[6], unsigned op, float *light)
{
#pragma clang fp contract(off)
    uv.x += t.x * m[0] + t.y * m[2];
    uv.y += t.x * m[1] + t.y * m[3];
    *light = op == RS8_BUMP_LUMINANCE ? fminf(1.f, fmaxf(0.f, t.z * m[4] + m[5])) : 1.f;
    return uv;
}


static inline __attribute__((always_inline)) void
rs8_raster_sample(RS8Target *r, const RS8Vertex *vertices, const RS8PSState *ps, const RS8PSFace *face)
{
#pragma clang fp contract(off)
    const RS8Packet *q = r->q;
    const RS8Style *s = &q->style;
    V2Point grid[3];
    const RS8Vertex *v = vertices;
    bool affine = v[0].rw == v[1].rw && v[1].rw == v[2].rw;
    int first_y = (int)q->height, end_y = 0;
    for (unsigned j = 0; j < 3; ++j) {
        int x = (int)(v[j].x * RS8_GRID) - r->offset.x, y = (int)(v[j].y * RS8_GRID) - r->offset.y;
        grid[j] = (V2Point){x, y};
        if (y / RS8_GRID < first_y) first_y = y / RS8_GRID;
        if ((y + RS8_GRID - 1) / RS8_GRID > end_y) end_y = (y + RS8_GRID - 1) / RS8_GRID;
    }
    int64_t area = v2_side(grid[0], grid[1], grid[2]);
    RS8Depth9 ds = rs8_stencil_side(r->depth, area < 0);
    RS8Vertex front[3];
    RS8PSFace attributes;
    if (area < 0) {
        V2Point swap = grid[1];
        grid[1] = grid[2];
        grid[2] = swap;
        area = -area;
        memcpy(front, v, sizeof front);
        v = front;
        if (face) {
            attributes = *face;
            face = &attributes;
        }
        rs8_reverse(front, face ? attributes.v : NULL);
    }
    // Cull whole samples, never recut the triangle. Preserve the same
    // snapped edges, interpolation planes and 2x2 texture gradients.
    RS8Rect clip = r->scissor;
    if (!clip.right) clip = (RS8Rect){0, 0, q->width, q->height};
    if (first_y < (int)clip.top) first_y = (int)clip.top;
    if (end_y > (int)clip.bottom) end_y = (int)clip.bottom;
    if (first_y >= end_y) return;
    RS8Color color[3], extra[3];
    RS8Color uv[3];
    RS8UV uv2[3];
    for (unsigned j = 0; j < 3; ++j) {
        if (r->colors) {
            unsigned k = v == vertices || !j ? j : 3 - j;
            color[j] = r->colors->diffuse[k];
            extra[j] = r->colors->secondary[k];
        } else {
            color[j] = rs8_rgba(v[s->shade == 1 ? 0 : j].diffuse);
            extra[j] = rs8_rgba(v[s->shade == 1 ? 0 : j].secondary);
            if (s->shade == 1 && s->fog == 1) extra[j].w = rs8_rgba(v[j].secondary).w;
        }
        uv[j] = (RS8Color){v[j].u, v[j].v, v[j].u1, v[j].v1};
        uv2[j] = (RS8UV){v[j].u2, v[j].v2};
        if (!affine) {
            uv[j] *= v[j].rw;
            uv2[j] *= v[j].rw;
        }
    }
    for (unsigned i = 0; r->chip && i < q->cards; ++i) {
        ++r->chip[i].triangles;
        v2_count(r->chip + i, V2_TRI_OUT, 1);
    }
    float inverse = 1.f / (float)area;
    // All corners of an expanded point carry the same two colours.
    // Rounded edge weights need not add up to exactly one. Applying them
    // to a constant can change an 8-bit result at a filter boundary.
    bool constant_color = !r->colors && v[0].diffuse == v[1].diffuse && v[1].diffuse == v[2].diffuse;
    bool constant_second = !r->colors && v[0].secondary == v[1].secondary && v[1].secondary == v[2].secondary;
    // A smooth line uses weights from the original endpoints. The
    // padded triangle edges are not a residual of those weights.
    bool fixed_center = r->pass && rs8_legacy_profile && (!ps || !ps->program.count);
    bool alpha_uv = affine && s->test && !ps && s->cull != RS8_SMOOTH_CULL &&
                    rs8_active(&q->image) && s->stage.color != 1;
    RS8Basis basis = rs8_basis(v, inverse * RS8_UNIT_AREA, s->cull == RS8_SMOOTH_CULL);
    unsigned sampling = ps ? 0 : rs8_fixed_sampling(r);
    unsigned extent = rs8_mip_extent(ps ? ps->map[0].sampling : sampling);
    bool five_bits = (sampling & RS8_FILTER_5) != 0;
    RS8UV anchor = {v[0].x, v[0].y};
    bool coarse_projected = extent && ps && ps->projection;
    unsigned origin = 0;
    if (extent && (!affine || coarse_projected)) {
        // Queued faces have already moved for coverage. The mip group
        // still starts on the pixel-centred plane. Direct draws and
        // indexed replay subtract the offset only from the edge grid.
        RS8Offset sample = rs8_offset(r->pass);
        RS8UV shift = {(sample.x - r->offset.x) * (1.f / RS8_GRID),
                       (sample.y - r->offset.y) * (1.f / RS8_GRID)};
        anchor += shift;
        origin = r->origins && *r->origins ? *r->origins & 3u :
                 rs8_legacy_origin(anchor, (RS8UV){v[1].x, v[1].y} + shift,
                                   (RS8UV){v[2].x, v[2].y} + shift, extent);
    }
    float lod = r->sprite ? rs8_sprite_lod(&q->image, v) : rs8_lod(&q->image, v, basis, 0, extent);
    const RS8Layer *next = &r->next;
    float lod1 = rs8_lod(&next->image, v, basis, 1, extent);
    const RS8Layer *last = &r->third;
    float lod2 = rs8_lod(&last->image, v, basis, 2, extent);
    RS8Color flat_step = affine ? rs8_affine_step(basis) : (RS8Color)0.f;
    bool vary0 = !affine && rs8_lod_varies(q->image.levels, s->stage.mip, s->stage.min, s->stage.mag);
    bool vary1 = !affine && rs8_lod_varies(next->image.levels, next->stage.mip, next->stage.min, next->stage.mag);
    bool vary2 = !affine && rs8_lod_varies(last->image.levels, last->stage.mip, last->stage.min, last->stage.mag);
    bool bump1 = !ps && rs8_bump(s->stage.color) &&
                 rs8_lod_varies(next->image.levels, next->stage.mip, next->stage.min, next->stage.mag);
    bool bump2 = !ps && rs8_bump(next->stage.color) &&
                 rs8_lod_varies(last->image.levels, last->stage.mip, last->stage.min, last->stage.mag);
    bool packed = r->depth.d24s8 != 0;
    bool narrow = rs8_is_s1(ds);
    bool float_z = rs8_is_float_z(ds), z20e4 = rs8_is_z20e4(ds), z32u = rs8_is_z32u(ds);
    bool far_plane = rs8_far_plane(r, v);
    float za = far_plane ? v[0].far_z : v[0].z;
    float zb = far_plane ? v[1].far_z : v[1].z;
    float zc = far_plane ? v[2].far_z : v[2].z;
    float dz = rs8_float(r->output.bias) - (float)(int32_t)s->bias *
               (narrow ? 1.f / 32767.f : packed ? 1.f / 16777215.f : 1.f / 65535.f);
    if (r->output.slope)
        dz += rs8_float(r->output.slope) * rs8_depth_slope(v[1].x - v[0].x, v[1].y - v[0].y,
                v[2].x - v[0].x, v[2].y - v[0].y, v[1].z - v[0].z, v[2].z - v[0].z, inverse * RS8_UNIT_AREA);
    RS8Color fog = rs8_rgba(s->fog_color);
    unsigned trim = r->skip_last ? *r->skip_last : 0;
    int last_x = (grid[0].x + RS8_GRID/2 - 1) >> 8;
    int last_y = (grid[0].y + RS8_GRID/2 - 1) >> 8;
    ND2Stipple *mask = r->stipple;
    bool stipple = mask && mask->mode != ND2_STIPPLE_TRACK;
    for (int y = first_y; y < end_y; ++y) {
        unsigned left = clip.left, right = clip.right;
        if (!v2_span_rule(grid, (V2Point){0, y * RS8_GRID}, RS8_GRID, &left, &right,
                          rs8_is_line(q->primitive) && !(q->preserve_winding & 6))) continue;
        if (trim == RS8_LINE_ROW && y == last_y) continue;
        if (trim == RS8_LINE_COLUMN && (int)left <= last_x && last_x < (int)right) {
            if ((int)left == last_x) ++left;
            else right = (unsigned)last_x;
            if (left >= right) continue;
        }
        unsigned i = y & (q->cards - 1);
        RS8View *view = r->view + i;
        unsigned row = ((unsigned)y / q->cards) * view->stride;
        uint16_t *out = view->color + row;
        uint16_t *aux = view->depth + row;
        unsigned fail = 0, alpha = 0, killed = 0, clipped = 0, masked = 0;
        for (unsigned x = left; x < right; ++x) {
            V2Point sample = {(int)x * RS8_GRID, y * RS8_GRID};
            int64_t e0 = v2_side(grid[1], grid[2], sample);
            int64_t e1 = v2_side(grid[2], grid[0], sample);
            int64_t e2 = v2_side(grid[0], grid[1], sample);
            float w0 = (float)e0 * inverse, w1 = (float)e1 * inverse, w2 = (float)e2 * inverse;
            float coverage = 1.f;
            if (s->cull == RS8_SMOOTH_CULL) {
                RS8SmoothLine hit = rs8_smooth_line(grid[0].x, grid[0].y, grid[1].x, grid[1].y,
                                                   grid[2].x, grid[2].y, sample.x, sample.y);
                if (hit.alpha == 0.f) { ++clipped; continue; }
                coverage = hit.alpha;
                w0 = 1.f - hit.u; w1 = hit.u; w2 = 0.f;
            }
            float value = rs8_depth_plane(za, zb, zc, w0, w1, w2);
            float plane = far_plane ? 1.f - value : value;
            if (r->clip_tl && (plane < 0.f || plane > 1.f)) { ++clipped; continue; }
            // Coverage, including Z clipping, precedes the mask. A
            // rejected sample is an input but not a depth or alpha fail.
            if (stipple && !v2_stipple_pass(&mask->word, mask->mode == ND2_STIPPLE_ROTATE, x, y)) {
                ++masked;
                continue;
            }
            bool aux_alpha = s->z == RS8_GLIDE_ALPHA;
            unsigned z = aux_alpha ? 0 :
                         float_z ? rs8_plane32f(value, dz, far_plane) :
                         z32u ? rs8_plane32u(value, dz, far_plane) :
                         z20e4 ? rs8_pack20e4(rs8_plane32f(value, dz, far_plane)) :
                         narrow ? rs8_plane15(value, dz, far_plane) :
                         packed && far_plane ? rs8_far24_plane(za, zb, zc, w0, w1, w2, dz) :
                         s->z <= 1 ? rs8_plane_depth(value, dz, far_plane, packed) :
                         packed ? rs8_glide_depth24(plane, s->z, s->bias) :
                                  rs8_glide_depth(plane, s->z, s->bias);
            if (!packed && s->z && !aux_alpha && !(ps && ps->program.writes_depth) &&
                !rs8_compare(s->compare_z, rs8_depth_ref(z, s->z, s->bias), aux[x])) {
                ++fail;
                continue;
            }
            RS8Color pixel = {w0, w1, w2, 0}, shade = pixel, interior = (RS8Color)0.f;
            RS8Color hi, lo;
            if (r->pass) {
                // Z and coverage above remain at the sample position.
                RS8SampleEdge a = {(int)(e0>>16), (int)(e0&65535), grid[2].x-grid[1].x, grid[2].y-grid[1].y};
                RS8SampleEdge b = {(int)(e1>>16), (int)(e1&65535), grid[0].x-grid[2].x, grid[0].y-grid[2].y};
                RS8SampleEdge c = {(int)(e2>>16), (int)(e2&65535), grid[1].x-grid[0].x, grid[1].y-grid[0].y};
                RS8Color rhw = {v[0].rw,v[1].rw,v[2].rw,1};
                RS8Interpolants t = rs8_interpolants(a,b,c,r->pass,inverse,rhw);
                pixel = t.center;
                // The legacy fixed pipeline extrapolates colours at the same
                // centre as the UVs. Keep shader colour inputs at centroid.
                shade = fixed_center ? pixel : t.interior;
                if (ps && ps->model20) {
                    interior = t.interior;
                    if (!affine) interior *= rhw;
                }
                hi = t.high;
                lo = t.low;
            }
            RS8Color src = constant_color ? color[0] : shade.x * color[0] + shade.y * color[1] + shade.z * color[2];
            RS8Color second = constant_second ? extra[0] : shade.x * extra[0] + shade.y * extra[1] + shade.z * extra[2];
            bool perspective_color = !affine && s->shade == RS8_SHADE_PERSPECTIVE;
            if (perspective_color) {
                RS8UV t = rs8_color_weights(shade,
                                             (RS8Color){v[0].rw,v[1].rw,v[2].rw,0});
                src = rs8_color_at(t, color[0], color[1], color[2]);
                float ramp = second.w;
                second = rs8_color_at(t, extra[0], extra[1], extra[2]);
                if (s->fog == 1) second.w = ramp;
            }
            // Clamp before modulation. Saturating only the combined result
            // lets an extrapolated colour brighten or darken the texture.
            if (fixed_center) {
                src = rs8_normalize(src);
                second = rs8_normalize(second);
            }
            RS8Color step = flat_step, helper = pixel;
            if (coarse_projected || (ps && (!affine || ps->program.phase14 || ps->model20)) ||
                vary0 || vary1 || vary2) {
                RS8Color rhw = {v[0].rw, v[1].rw, v[2].rw, 0};
                if (extent) {
                    RS8Footprint group = rs8_coarse_group(origin, x, y, anchor, rhw, basis.x1, basis.y1,
                                                           basis.x2, basis.y2, basis.inverse, affine);
                    step = group.step;
                    helper = group.weights;
                } else step = rs8_quad_steps(x, y, pixel, rhw, basis.x1, basis.y1,
                                              basis.x2, basis.y2, basis.inverse);
            }
            // A projected affine coordinate still needs the other lane
            // in this quad. Its divisor can vary even with constant RHW.
            if (ps && !extent && (ps->program.phase14 || ps->model20 || ps->projection || ps->legacy_steps)) {
                if (x & 1) step.xy = -step.xy;
                if (y & 1) step.zw = -step.zw;
            }
            RS8Color targets[RS8_TARGET_COUNT - 1];
            unsigned written = 1;
            if (ps) {
                RS8Color w = pixel;
                if (!affine) w *= (RS8Color){v[0].rw, v[1].rw, v[2].rw, 0};
                float depth = 0.f;
                int keep;
                if (ps->model20 && ps->model20 != RS8_FIXED_WIDE) {
                    const RS8PS20State *wide = (const RS8PS20State *)ps;
                    RS8PS20Steps colors = {0};
                    if (wide->helpers) colors = rs8_ps20_colors(color[1]-color[0], color[2]-color[0],
                        extra[1]-extra[0], extra[2]-extra[0], basis.x1, basis.y1, basis.x2, basis.y2, basis.inverse, x, y);
                    if (wide->helpers & RS8_PS2A_QUAD) {
                        RS8Color rhw = {v[0].rw, v[1].rw, v[2].rw, 0};
                        colors.corner = affine ? step.xy + step.zw :
                            rs8_quad_corner(x, y, w, rhw, basis.x1, basis.y1, basis.x2, basis.y2, basis.inverse);
                    }
                    if (perspective_color && wide->helpers && ps->model20 != 2)
                        rs8_ps20_perspective(&colors, step, s->fog == 1, color[1] - color[0],
                            color[2] - color[0], extra[1] - extra[0], extra[2] - extra[0]);
                    if (ps->model20 == 2) {
                        colors.origin = (RS8Color){x, y, face->lod.w, 0.f};
                        colors.phase = (x & 1) | ((y & 1) << 1);
                    }
                    colors.interior = interior;
                    keep = rs8_ps20_shade(r->ram, wide, face, w, &src, second, !affine, step, &depth,
                                          colors, r->multiple ? targets : NULL, &written,
                                          r->multiple ? r->multiple->floating : 0);
                } else keep = rs8_ps_fragment_group(r->ram, ps, face, w, helper, &src, second,
                                                    !affine, step, &depth, rs8_phase(x, y));
                if (!keep) {
                    // Glide uses texkill for the FBI chroma test.
                    ++killed;
                    continue;
                }
                if (s->z && ps->program.writes_depth) {
                    z = float_z ? rs8_z32f(depth) : z32u ? rs8_z32u(depth) :
                        z20e4 ? rs8_pack20e4(rs8_z32f(depth)) :
                        narrow ? rs8_z15(depth) : packed ? rs8_z24(depth) : rs8_z(depth);
                    if (!packed && !rs8_compare(s->compare_z, z, aux[x])) {
                        ++fail;
                        continue;
                    }
                }
            } else if (rs8_active(&q->image) && s->stage.color != 1) {
                RS8Color location = pixel.x * uv[0] + pixel.y * uv[1] + pixel.z * uv[2];
                if (alpha_uv) {
                    if (!r->pass) {
                        hi = (RS8Color){(float)(e0 >> 16), (float)(e1 >> 16), (float)(e2 >> 16), 0};
                        lo = (RS8Color){(float)(e0 & 65535), (float)(e1 & 65535), (float)(e2 & 65535), 0};
                        hi *= 65536.f;
                    }
                    location.xy = rs8_affine_uv(location.xy, uv[0].xy, uv[1].xy, uv[2].xy, hi, lo, inverse);
                    if (rs8_active(&next->image))
                        location.zw = rs8_affine_uv(location.zw, uv[0].zw, uv[1].zw, uv[2].zw, hi, lo, inverse);
                } else if (!affine) location /= pixel.x * v[0].rw + pixel.y * v[1].rw + pixel.z * v[2].rw;
                location.xy = r->sprite ? rs8_sprite_uv((RS8UV){x, y}, (RS8UV){v->u1, v->v1}, v->u2) :
                              rs8_constant_uv(location.xy, rs8_uv(v, 0), rs8_uv(v+1, 0), rs8_uv(v+2, 0));
                if (rs8_active(&next->image))
                    location.zw = rs8_constant_uv(location.zw, rs8_uv(v, 1), rs8_uv(v+1, 1), rs8_uv(v+2, 1));
                RS8Color diffuse = src, factor = rs8_rgba(s->factor), temp = 0.f;
                if (vary0) lod = rs8_layer_lod(&q->image, v, step, 0, extent);
                RS8Color t = rs8_layer_filter(r->ram, &q->image, &s->stage, location.xy,
                                              rs8_mip_lod(s->stage.v, lod, rs8_phase(x, y)), v, step, 0, r->sprite, five_bits);
                float light = 1;
                if (rs8_bump(s->stage.color))
                    location.zw = rs8_perturb(location.zw, t, r->bump, s->stage.color, &light);
                else src = rs8_cascade(s->stage, factor, diffuse, src, t, second, &temp, 0);
                if (rs8_active(&next->image)) {
                    if (vary1) lod1 = rs8_layer_lod(&next->image, v, step, 1, extent);
                    RS8Color other = bump1 ?
                        rs8_bump_filter(r, v, step, 0, x, y, location.xy, t, lod, location.zw) :
                        rs8_layer_filter(r->ram, &next->image, &next->stage, location.zw,
                                         rs8_mip_lod(next->stage.v, lod1, rs8_phase(x, y)), v, step, 1, false, five_bits);
                    other.xyz *= light;
                    bool bump = rs8_bump(next->stage.color);
                    if (!bump) src = rs8_cascade(next->stage, factor, diffuse, src, other, second, &temp,
                                                  next->image.levels ? rs8_premod(s->stage) : 0u);
                    if (rs8_active(&last->image)) {
                        RS8UV tc = pixel.x * uv2[0] + pixel.y * uv2[1] + pixel.z * uv2[2];
                        if (alpha_uv) tc = rs8_affine_uv(tc, uv2[0], uv2[1], uv2[2], hi, lo, inverse);
                        if (!affine) tc /= pixel.x * v[0].rw + pixel.y * v[1].rw + pixel.z * v[2].rw;
                        tc = rs8_constant_uv(tc, rs8_uv(v, 2), rs8_uv(v+1, 2), rs8_uv(v+2, 2));
                        light = 1.f;
                        if (bump) tc = rs8_perturb(tc, other, r->bump, next->stage.color, &light);
                        if (vary2) lod2 = rs8_layer_lod(&last->image, v, step, 2, extent);
                        RS8Color tex = bump2 ?
                            rs8_bump_filter(r, v, step, 1, x, y, location.zw, other, lod1, tc) :
                            rs8_layer_filter(r->ram, &last->image, &last->stage, tc, lod2, v, step, 2, false, five_bits);
                        tex.xyz *= light;
                        src = rs8_cascade(last->stage, factor, diffuse, src, tex, second, &temp,
                                          last->image.levels ? rs8_premod(next->stage) : 0u);
                    }
                }
            }
            if (coverage < 1.f) {
                src.w *= coverage;
                if (r->multiple) for (unsigned k = 0; k < RS8_TARGET_COUNT-1; ++k)
                    if (written & (2u << k)) targets[k].w *= coverage;
            }
            if (s->test && !rs8_alpha_test(s->compare, rs8_normalize(src).w, s->reference, five_bits)) {
                ++alpha;
                continue;
            }
            unsigned old_alpha = 0, prefog = 0;
            bool five = !view->xrgb && rs8_is_1555(s->dither);
            bool eq = !view->xrgb && rs8_is_eq565(s->dither);
            if ((five || eq) && ((s->dither >> 6) & 15) == 15) prefog = rs8_pack(src);
            if (aux_alpha) {
                old_alpha = aux[x];
                if ((s->bias >> 6) == 15) prefog = rs8_pack(src);
                if (s->write_z) {
                    unsigned a = rs8_pack(src) >> 24;
                    aux[x] = (uint16_t)(eq ? v2_h5_alpha(s->dither, a, old_alpha, (s->dither >> 14) & 3) :
                                             v2_aux_alpha(s->bias, a, old_alpha));
                }
            } else if (packed) {
                unsigned old = narrow ? aux[x] : view->d24s8[row + x];
                unsigned ref_z = rs8_depth_ref(z, s->z, s->bias);
                RS8DepthResult result = rs8_test_ds_ref(ds, old, z, ref_z, s->z ? s->compare_z : 0, s->write_z);
                if (narrow) aux[x] = (uint16_t)result.value;
                else view->d24s8[row + x] = result.value;
                if (!result.passed) {
                    if (r->perf && !result.stencil_passed) ++masked;
                    else ++fail;
                    continue;
                }
            } else if (s->z && s->write_z) aux[x] = (uint16_t)z;
            if (s->specular || s->fog) {
                float a = src.w;
                if (s->specular) src = rs8_normalize(src + second);
                if (s->fog & RS8_FOG_FBI) {
                    if (s->fog & RS8_FOG_PREFOG) prefog = rs8_pack(src);
                    float f = rs8_depth_plane(v[0].fog, v[1].fog, v[2].fog, w0, w1, w2);
                    unsigned amount = rs8_glide_density(s->fog, f, r->fog_table);
                    src.x = rs8_glide_fog_channel(s->fog, amount, src.x, s->fog_color >> 16);
                    src.y = rs8_glide_fog_channel(s->fog, amount, src.y, s->fog_color >> 8);
                    src.z = rs8_glide_fog_channel(s->fog, amount, src.z, s->fog_color);
                } else if (s->fog) {
                    float factor = second.w;
                    if (s->fog & RS8_FOG_PIXEL) {
                        const RS8PixelFog *p = &r->pixel_fog;
                        float rw = rs8_depth_plane(v[0].rw, v[1].rw, v[2].rw, w0, w1, w2);
                        factor = rs8_pixel_fog(s->fog, p->start, p->end, p->density, plane, rw);
                    } else if (s->fog == RS8_FOG_FACTOR)
                        factor = fminf(1.f, fmaxf(0.f, w0 * v[0].fog + w1 * v[1].fog + w2 * v[2].fog));
                    src = fog + (src - fog) * factor;
                }
                src.w = a;
            }
            bool wide = view->xrgb != NULL;
            if ((written & 1u) && (five || eq)) {
                unsigned color = rs8_glide_h5_color(rs8_pack(src), out[x], prefog, s->dither,
                                                     aux_alpha ? old_alpha & 255 : 255, x, y);
                if (!five || !(s->blend & 0x38)) out[x] = (uint16_t)rs8_color_write(s->blend, out[x], color, false);
            } else if ((written & 1u) && aux_alpha) {
                unsigned matrix = s->dither == RS8_GLIDE_2X2 ? 1 : s->dither ? 2 : 0;
                unsigned rgb = rs8_glide_aux_color(rs8_pack(src), out[x], old_alpha, prefog, s->bias, matrix, x, y);
                out[x] = (uint16_t)rs8_color_write(s->blend, out[x], rgb, false);
            } else if ((written & 1u) && r->multiple && r->multiple->first.format) {
                rs8_extended_fragment(&r->multiple->first, s, r->output.factor, src, x, y);
            } else if (written & 1u) {
                unsigned old = s->blend ? (wide ? view->xrgb[row + x] : out[x]) : 0;
                unsigned factor = s->fog & RS8_FOG_PREFOG ? prefog : r->output.factor;
                unsigned rgb = rs8_shade_color(s, s->blend, factor, src, old, wide, x, y);
                if (wide) view->xrgb[row + x] = rgb;
                else out[x] = (uint16_t)rgb;
            }
            if (r->multiple) for (unsigned k = 0; k < RS8_TARGET_COUNT - 1; ++k) {
                if (!(r->multiple->mask & (written >> 1) & (1u << k))) continue;
                const RS8Attachment9 *a = r->multiple->extra + k;
                if (a->format) {
                    rs8_extended_fragment(a, s, r->output.factor, targets[k], x, y);
                    continue;
                }
                uint8_t *dst = a->pixels + y * a->pitch;
                unsigned old = wide ? ((uint32_t *)dst)[x] : ((uint16_t *)dst)[x];
                unsigned rgb = rs8_shade_color(s, a->blend, r->output.factor, targets[k], old, wide, x, y);
                if (wide) ((uint32_t *)dst)[x] = rgb;
                else ((uint16_t *)dst)[x] = (uint16_t)rgb;
            }
        }
        // Count after discard, alpha, stencil and depth testing. A
        // zero colour write mask still contributes visible samples.
        unsigned n = right - left - clipped, written = n - fail - killed - alpha - masked;
        nd2_stipple_track(mask, n);
        if (r->counting) r->samples += written;
        if (r->perf) nd2_count_pixels(r->perf, n, killed, fail, alpha, written);
        if (!r->chip) continue;
        V2Card *c = r->chip + i;
        c->fragments += written;
        c->rejected += fail;
        v2_count_pixels(c, n, fail, written);
        v2_count(c, V2_ALPHA_FAIL, alpha + killed);
    }
}

static void rs8_raster(RS8Target *r, const RS8Vertex *vertices, const RS8PSState *ps, const RS8PSFace *face)
{
    if (!r->aa) {
        rs8_raster_sample(r, vertices, ps, face);
        return;
    }
    RS8View base = r->view[0];
    unsigned mask = rs8_sample_mask(r->aa);
    for (unsigned i = 0; i < rs8_sample_count(r->aa); ++i) {
        if (!(mask & (1u << i))) continue;
        r->view[0] = rs8_sample_view(base, i);
        r->pass = rs8_position(r->aa, i);
        r->offset = rs8_shading_offset(r->pass);
        if (r->aa & RS8_GLIDE_SS) r->pass = 0;
        rs8_raster_sample(r, vertices, ps, face);
    }
    r->view[0] = base;
    r->pass = 0;
    r->offset = (RS8Offset){0};
}

static void rs8_triangle(RS8Target *r, const RS8Vertex *vertices)
{
    rs8_raster(r, vertices, NULL, NULL);
}

#ifdef RS8_METAL
#include "queue8.h"
#else
static void rs8_flush(void) {}
static bool rs8_enqueue(RS8Target *r, const RS8Vertex *v)
{
    (void)r;
    (void)v;
    return false;
}
#endif

#include "sampler8.h"
#include "lighting8.h"
#include "pixel_draw8.h"
#ifdef RS8_METAL
#include "mesh8.h"
#endif

static bool rs8_stencil_valid(RS8Depth9 s)
{
    return s.func && s.func <= 8 && s.fail && s.fail <= 8 &&
           s.zfail && s.zfail <= 8 && s.pass && s.pass <= 8;
}

static bool rs8_ds_valid(RS8Depth9 s)
{
    if ((s.d24s8 & 15) != 1) return false;
    if (s.write_mask > 255) {
        if (!s.func || ((s.write_mask ^ RS8_STENCIL4) | s.read_mask | s.reference) > 15) return false;
    } else if ((s.reference | s.read_mask) > 255) return false;
    if (!s.func) return s.d24s8 == 1 && !s.fail && !s.zfail && !s.pass;
    return rs8_stencil_valid(s) && (s.d24s8 == 1 || rs8_stencil_valid(rs8_stencil_side(s, 1)));
}

static unsigned rs8_issue(ND2 *d, V2Card *pair, unsigned count)
{
    RS8Packet q;
    RS8Target r;
    RS8OutputFP9 state9;
    RS8Multiple9 attachments;
    if (!nd2_request(d, &q, sizeof q)) return ND2_INVALID;
    bool super = (q.cards & RS8_GLIDE_SS) != 0;
    bool eight = (q.cards & RS8_GLIDE_EIGHT) != 0;
    if (eight && (!super || (q.op & (RS8_H5_AA8 | RS8_AA9)) != RS8_AA4)) return ND2_INVALID;
    if ((q.op & RS8_H5_AA8) == RS8_H5_AA8) return ND2_INVALID;
    unsigned depth_format = q.cards & (RS8_FLOAT_DEPTH | RS8_D24FS8 | RS8_D32);
    if (depth_format && ((depth_format & (depth_format-1)) || super ||
        !(q.op & RS8_D24S8) || (q.op & RS8_GLIDE_FOG))) return ND2_INVALID;
    // D32F_LOCKABLE is single-sample. D32 and D24FS8 use the same
    // independent planes as D24S8, including the 9x mask in cards.
    if (depth_format == RS8_FLOAT_DEPTH && (q.op & RS8_AA)) return ND2_INVALID;
    bool depth_only = depth_format == RS8_FLOAT_DEPTH || depth_format == RS8_D32;
    bool z20e4 = depth_format == RS8_D24FS8;
    q.cards &= ~(RS8_GLIDE_SS | RS8_GLIDE_EIGHT | depth_format);
    unsigned mask9 = 0;
    if (q.op & RS8_AA9) {
        if (q.op & (RS8_AA2 | RS8_AA4 | RS8_AA_MASK)) return ND2_INVALID;
        mask9 = (q.cards & RS8_AA9_MASK) >> RS8_AA9_SHIFT;
        q.cards &= ~RS8_AA9_MASK;
    }
    // Keep the scanout mode untouched. A separate packet version is
    // required so a full clear can switch formats without an XPDM_BIND.
    bool aa565 = q.version == RS8_VERSION_AA565;
    if (aa565) {
        if (pair || super || d->state.active != ND2_XRGB || !(q.op & (RS8_AA2 | RS8_AA4 | RS8_AA9)))
            return ND2_INVALID;
        q.version = RS8_VERSION;
    }
    if (!rs8_target(&r, pair, count, d, &q)) return ND2_INVALID;
    bool clipped = (q.op & RS8_SCISSOR) != 0;
    bool gather = (q.op & RS8_GATHER) != 0;
    bool separate = (q.op & RS8_SEPARATE_FOG) != 0;
    bool glide_fog = (q.op & RS8_GLIDE_FOG) != 0;
    bool pixel_fog = (q.op & RS8_TABLE_FOG) != 0;
    bool output = (q.op & RS8_OUTPUT) != 0;
    bool extended = (q.op & RS8_OUTPUT9) != 0;
    bool narrow = (q.op & RS8_D15S1) != 0;
    bool packed = narrow || (q.op & RS8_D24S8);
    if (narrow && (super || (q.op & RS8_D24S8))) return ND2_INVALID;
    bool alpha = (q.op & RS8_ARGB) != 0;
    bool srgb = (q.op & RS8_SRGB_WRITE) != 0;
    bool planes = (q.op & RS8_USER_CLIP) != 0;
    bool extra = (q.op & RS8_MRT) != 0;
    bool fp = (q.op & RS8_FLOAT_TARGETS) != 0;
    bool multi = extra || fp;
    r.aa = (q.op & RS8_AA) | mask9 | (eight ? RS8_AA2 : 0);
    unsigned samples = rs8_sample_count(r.aa);
    r.counting = (q.op & RS8_COUNT_SAMPLES) != 0;
    r.clip_tl = (q.op & RS8_CLIP_TL) != 0;
    q.op &= ~(RS8_AA | RS8_SCISSOR | RS8_GATHER | RS8_SEPARATE_FOG | RS8_GLIDE_FOG | RS8_TABLE_FOG |
              RS8_OUTPUT | RS8_OUTPUT9 | RS8_CLIP_TL |
              RS8_D24S8 | RS8_D15S1 | RS8_ARGB | RS8_SRGB_WRITE | RS8_USER_CLIP | RS8_COUNT_SAMPLES | RS8_MRT |
              RS8_FLOAT_TARGETS);
    bool env = q.op == RS8_ENV || q.op == RS8_ENV_MODEL;
    bool triple = q.op == RS8_TRIPLE || q.op == RS8_TRIPLE_MODEL;
    bool dual = q.op == RS8_DUAL || q.op == RS8_DUAL_MODEL || env || triple;
    bool program = q.op == RS8_VS_DRAW;
    bool pixel = q.op == RS8_PS_DRAW || q.op == RS8_PS_CASCADE ||
                 q.op == RS8_PS14_DRAW || q.op == RS8_CASCADE6 || q.op == RS8_CASCADE8 || q.op == RS8_PS20_DRAW;
    bool drawing = pixel || program || dual || q.op == RS8_DRAW || q.op == RS8_MODEL;
    ND2Layout layout = nd2_layout(q.width, q.height);
    if (drawing && layout != d->gpu_layout) return ND2_INVALID;
    bool smooth = drawing && (q.primitive & RS8_LINE_AA);
    if (smooth) q.primitive &= ~RS8_LINE_AA;
    unsigned fill = drawing ? rs8_polygon_fill(q.primitive) : 0;
    if (fill && (!d->gpu || pair || q.style.z > 1)) return ND2_INVALID;
    bool line = drawing && rs8_is_line(q.primitive);
    if (smooth && ((!line && fill != RS8_FILL_WIRE) || q.style.z > 1)) return ND2_INVALID;
    smooth = smooth && !r.aa && q.style.blend;
    if (line || fill == RS8_FILL_POINT) {
        if (!d->gpu || pair) return ND2_INVALID;
        q.style.bias = 0;
    }
    bool tbuffer = super && (samples == 4 || eight);
    if (super) {
        // Four- and eight-sample H5 draws and clears carry a four-bit mask.
        // The two-sample ABI keeps all draws enabled and clears unmasked.
        unsigned kind = eight ? RS8_H5_AA8 : RS8_AA4;
        unsigned flags = tbuffer ? kind | (r.aa & RS8_AA_MASK) :
                                   RS8_AA2 | (drawing ? 3u << RS8_AA_SHIFT : 0u);
        bool wide = q.version == RS8_VERSION_XRGB;
        if (r.aa != flags || alpha != wide || (!wide && packed) || srgb ||
            !d->banks9 || d->gpu_capacity < 9 || layout ||
            (d->argb1555 && (wide || !d->output)) || (drawing && d->argb1555 != !!rs8_is_1555(q.style.dither)) ||
            r.counting || r.clip_tl || planes || fill || line ||
            (drawing && ((q.fvf & 14) != 4 || q.primitive == RS8_POINTS ||
             (q.op != RS8_DRAW && q.op != RS8_DUAL && q.op != RS8_TRIPLE && q.op != RS8_ENV &&
              q.op != RS8_PS_DRAW && q.op != RS8_PS14_DRAW && q.op != RS8_PS_CASCADE))))
            return ND2_INVALID;
        r.aa |= RS8_GLIDE_SS;
    }
    if (r.aa) {
        unsigned mask = rs8_sample_mask(r.aa);
        if (!samples || samples > d->gpu_capacity || (samples == 9 && !d->banks9) ||
            pair || multi || !d->gpu || !nd2_paged(d->state.active) ||
            (q.version == RS8_VERSION) != (aa565 || d->state.active == ND2_RGB565) ||
            (drawing && d->gpu_aa565 != aa565) ||
            (samples == 2 && (r.aa & RS8_AA4)) || (mask >> samples) ||
            (drawing ? (!super && q.style.z > 1) || d->gpu_samples != samples :
                       q.op != RS8_CLEAR || (mask && !tbuffer) || (r.aa & RS8_AA_CENTER))) return ND2_INVALID;
    } else if (drawing && d->gpu_samples) return ND2_INVALID;
    if (r.counting && (!drawing || pair || !d->gpu)) return ND2_INVALID;
    if (r.clip_tl && (pair || !d->gpu || !drawing || (q.fvf & 14) != 4 ||
        (!pixel && q.op != RS8_DRAW && q.op != RS8_DUAL && q.op != RS8_TRIPLE && q.op != RS8_ENV)))
        return ND2_INVALID;
    if (multi) {
        if (pair || !d->gpu) return ND2_INVALID;
        if (q.op == RS8_CLEAR) {
            ND2 request = *d;
            request.state.address = q.clear_targets;
            unsigned bytes = sizeof state9.targets + (fp ? sizeof state9.formats : 0);
            if (!(q.clear & 1) || !q.clear_targets ||
                !nd2_request(&request, (uint8_t *)&state9 + sizeof state9.clip, bytes))
                return ND2_INVALID;
        } else if (!drawing || !extended || (extra && q.op != RS8_PS20_DRAW)) return ND2_INVALID;
    }
    // An H5 draw uses OUTPUT9 for stencil and independent alpha.
    // Restrict the wider plane to one ARGB target. Only H5 shading
    // has independent per-sample inputs for the Glide Z/W and fog paths.
    bool glide_rgba = alpha && extended && !narrow && !multi && !srgb && !planes && (!r.aa || super) &&
                      q.version == RS8_VERSION_XRGB && (q.fvf & 14) == 4 &&
                      (q.op == RS8_DRAW || q.op == RS8_PS_DRAW || q.op == RS8_PS14_DRAW);
    if (drawing && q.style.z > 1 &&
        (pair || !d->gpu || ((extended || packed) && !(glide_rgba && packed)) ||
         q.style.bias > (packed ? 0xffffffu : 65535u) || q.primitive == RS8_POINTS || (q.fvf & 14) != 4 ||
         !(pixel || q.op == RS8_DRAW || q.op == RS8_DUAL || q.op == RS8_TRIPLE || q.op == RS8_ENV)))
        return ND2_UNSUPPORTED;
    if (((alpha && !fp) || srgb) && (pair || q.version != RS8_VERSION_XRGB || d->state.active == ND2_RGB565 ||
                           (!drawing && q.op != RS8_CLEAR))) return ND2_INVALID;
    if (packed && (pair || !d->gpu || (drawing ? !extended : q.op != RS8_CLEAR) ||
                   (q.version == RS8_VERSION) != (aa565 || d->state.active == ND2_RGB565))) return ND2_INVALID;
    if ((gather || separate || output || extended) && (!drawing || pair || !d->gpu)) return ND2_INVALID;
    if (planes && (!extended || q.op == RS8_DRAW || q.op == RS8_DUAL ||
                   q.op == RS8_ENV || q.op == RS8_TRIPLE)) return ND2_INVALID;
    if (extended) {
        // As with shader constants, the driver can reuse the memory
        // immediately after submission. Never retain its guest address.
        ND2 request = *d;
        request.state.address = q.output;
        if (output || !q.output) return ND2_INVALID;
        unsigned size = fp ? sizeof state9 : multi ? sizeof(RS8OutputMRT9) : planes ? sizeof state9.clip :
                        packed ? sizeof state9.clip.state : sizeof r.output;
        if (!nd2_request(&request, &state9, size)) return ND2_INVALID;
        r.output = state9.clip.state.output;
        if (packed) {
            if (!rs8_ds_valid(state9.clip.state.depth)) return ND2_INVALID;
            r.depth = state9.clip.state.depth;
            if (depth_only) {
                if (r.depth.func || q.style.z > 1 || q.style.bias) return ND2_INVALID;
                r.depth.write_mask = depth_format == RS8_D32 ? RS8_UNORM_Z : RS8_FLOAT_Z;
            } else if (z20e4) {
                if (r.depth.write_mask > 255 || q.style.z > 1 || q.style.bias) return ND2_INVALID;
                r.depth.write_mask |= RS8_Z20E4;
            }
            if (narrow) {
                if ((r.depth.write_mask | r.depth.read_mask | r.depth.reference) > 1)
                    return ND2_INVALID;
                r.depth.write_mask |= RS8_STENCIL1;
            }
        }
        if (planes) {
            r.planes = &state9.clip.planes;
            if (!r.planes->mask || r.planes->mask >> RS8_USER_PLANES) return ND2_INVALID;
            for (unsigned i = 0; i < RS8_USER_PLANES; ++i)
                if ((r.planes->mask & (1u << i)) && !rs8_finite(rs8_vector(r.planes->equation[i], 16, 0)))
                    return ND2_INVALID;
        }
        if ((r.output.bias & 0x7f800000) == 0x7f800000 ||
            (r.output.slope & 0x7f800000) == 0x7f800000) return ND2_INVALID;
        if (q.primitive == RS8_POINTS || line || fill == RS8_FILL_POINT) r.output.bias = r.output.slope = 0;
        q.output = r.output.channels;
    } else if (drawing && q.style.blend &&
               (q.style.source >= 14 || q.style.destination >= 14)) return ND2_INVALID;
    // Legacy packets pass a Boolean, and their last clear depth may
    // still occupy the output word. Normalize before snapshotting.
    q.style.blend = !!q.style.blend;
    if (output || extended) {
        unsigned op = (q.output >> 4) & 15;
        if (!op || op > 5) return ND2_INVALID;
        unsigned equation = q.output & ~255u;
        if (equation && (!alpha || !extended || !q.style.blend || !rs8_alpha_equation(equation)))
            return ND2_INVALID;
        q.style.blend = (q.style.blend ? op : 0) | ((~q.output & (alpha ? 15 : 7)) << 3);
        q.style.blend |= equation;
    }
    if (alpha) q.style.blend |= RS8_DEST_ALPHA;
    // The packet describes a single render state. RT0 can be linear
    // while an X8/A8 target in another slot still needs conversion.
    if (srgb && (!fp || !state9.formats[0])) q.style.blend |= RS8_POST_SRGB;
    if (multi) {
        if ((narrow && !state9.targets.z) ||
            !rs8_multiple(&attachments, d, &q, &state9.targets, packed && !narrow, fp ? state9.formats : NULL, srgb) ||
            !!attachments.mask != extra || (alpha && !attachments.first.format && q.version != RS8_VERSION_XRGB))
            return ND2_INVALID;
        r.multiple = &attachments;
    }
    if (drawing) {
        // Expanded points and lines use the clockwise stencil state.
        if (q.primitive == RS8_POINTS || line) r.depth = rs8_stencil_side(r.depth, 0);
        q.preserve_winding = (r.depth.d24s8 > 1) | (smooth ? 4u : 0);
        if (r.aa && !(r.aa & RS8_AA_CENTER)) q.preserve_winding |= 2;
    }
    uint8_t table[64];
    if (pixel_fog) {
        ND2 request = *d;
        request.state.address = q.style.fog;
        RS8PixelFog *p = &r.pixel_fog;
        // The WGL adapter keeps Glide's unbiased input Z and integer bias.
        // Its linear fog uses RHW independently. No W-buffer, alpha plane
        // or Z-based fog can enter through this combination.
        if (!drawing || pair || !d->gpu || separate || glide_fog ||
            !q.style.fog || !nd2_request(&request, p, sizeof *p) ||
            (q.style.z > 1 && (q.style.z != RS8_GLIDE_Z + 1 || p->mode != (RS8_FOG_W | 3))) ||
            !(p->mode & 3) || p->mode > 7 || !isfinite(rs8_float(p->start)) ||
            !isfinite(rs8_float(p->end)) || !isfinite(rs8_float(p->density))) return ND2_INVALID;
        q.style.fog = RS8_FOG_PIXEL | p->mode;
    } else if (glide_fog) {
        if (pair || !d->gpu || separate || ((packed || extended) && !glide_rgba) || (r.aa && !super) || q.primitive == RS8_POINTS ||
            (q.fvf & 255) != 0xe4 || (q.fvf & RS8_FVF_FOG) || !(q.style.fog & 3) ||
            (q.style.fog & ~(0x303u | RS8_FOG_PREFOG)) || (q.op != RS8_DRAW && q.op != RS8_PS_DRAW && q.op != RS8_PS14_DRAW))
            return ND2_INVALID;
        if (q.style.fog & RS8_FOG_PREFOG) {
            // Replace only the destination SRCCOLOR weight. The source
            // term keeps the fogged fragment. No other weight may share
            // the per-pixel factor with this private operation.
            if (!glide_rgba || !(q.style.blend & 7) || q.style.destination != 3 ||
                q.style.source > 11 || ((q.style.blend >> 12) & 15) > 11 ||
                ((q.style.blend >> 16) & 15) > 11) return ND2_INVALID;
            q.style.destination = 14;
        }
        if ((q.style.fog & 3) == 2) {
            ND2 request = *d;
            request.state.address = q.fog_table;
            if (!q.fog_table || !nd2_request(&request, table, sizeof table)) return ND2_INVALID;
            r.fog_table = table;
            q.fog_table = 0;
        } else if (q.fog_table) return ND2_INVALID;
        q.style.fog |= RS8_FOG_FBI;
    } else if (q.style.fog) q.style.fog = separate ? RS8_FOG_FACTOR : 1;
    // For filled XRGB triangles, use the same perspective colours as
    // DDI 9 before clipping. A plain screen-space overlay may leave
    // RHW unset when it has no texture. Preserve that path, as well
    // as the 565 and H5 planes and any explicit shade selection.
    if (rs8_legacy_profile && drawing && q.version == RS8_VERSION_XRGB &&
        !alpha && !srgb && !multi && !glide_fog && q.style.z <= 1 && q.style.shade == 2 &&
        !line && !fill && q.primitive != RS8_POINTS &&
        (pixel || program || (q.fvf & 14) != 4 || q.image.levels)) {
        q.style.shade = RS8_SHADE_PERSPECTIVE;
        if (!pixel && !program && q.style.fog == 1) q.style.fog = RS8_FOG_COLOR;
    }
    if (drawing && (q.vertices >> 31) != gather) return ND2_INVALID;
    if (clipped) {
        if (pair || (!pixel && !program && !dual && q.op != RS8_DRAW && q.op != RS8_MODEL) ||
            q.left >= q.right || q.top >= q.bottom || q.right > q.width || q.bottom > q.height)
            return ND2_INVALID;
        r.scissor = (RS8Rect){q.left, q.top, q.right, q.bottom};
    }
    if (!drawing || r.counting || multi) {
#ifdef RS8_DEFER
        if (q.op != RS8_END || !rs8_submit_end(d))
#endif
            rs8_flush();
    }
    switch (q.op) {
    case RS8_CASCADE8:
    case RS8_CASCADE6:
    case RS8_PS20_DRAW:
    case RS8_PS14_DRAW:
        if (!d->gpu || pair) return ND2_UNSUPPORTED;
        /* fall through */
    case RS8_PS_CASCADE:
    case RS8_PS_DRAW: {
        unsigned result = rs8_ps_draw(d, &r, &q);
        if (result != ND2_OK) return result;
        break;
    }
    case RS8_OUTPUT9_PROBE:
    case RS8_OUTPUT_PROBE:
    case RS8_PS20_PROBE:
    case RS8_NPOT_PROBE:
    case RS8_VS20_PROBE:
    case RS8_PS14_PROBE:
    case RS8_PS13_PROBE:
    case RS8_SCISSOR_PROBE:
    case RS8_SKIN_PROBE:
    case RS8_POINT_PROBE:
    case RS8_TARGET_PROBE:
        return d->gpu && !pair ? ND2_OK : ND2_UNSUPPORTED;
    case RS8_PS_PROBE:
    case RS8_VS_PROBE:
    case RS8_STREAM_PROBE:
    case RS8_COLOR_PROBE:
    case RS8_WIDE_PROBE:
    case RS8_TRIPLE_PROBE:
    case RS8_DXT_PROBE:
    case RS8_EFFECTS_PROBE:
    case RS8_DUAL_PROBE:
    case RS8_MODEL_PROBE:
    case RS8_PROBE:
        return ND2_OK;
    case RS8_END:
#ifdef RS8_METAL
        rs8_stats.ends++;
#endif
        return ND2_OK;
    case RS8_CLEAR:
        if (depth_only) {
            if (q.clear > 3) return ND2_INVALID;
            r.depth.write_mask = depth_format == RS8_D32 ? RS8_UNORM_Z : RS8_FLOAT_Z;
        } else if (z20e4) {
            if (q.clear > 7) return ND2_INVALID;
            r.depth.write_mask = RS8_Z20E4;
        }
        if (narrow) {
            if (q.clear > 7 || ((q.clear & 4) && q.clear_stencil > 1)) return ND2_INVALID;
            r.depth.write_mask = RS8_STENCIL1;
        }
        if (q.clear > 7 && (!alpha || srgb || (samples && !super) || multi || fp ||
            q.clear != rs8_glide_clear(q.clear & 7, q.clear >> 4, q.clear >> 8))) return ND2_INVALID;
        if (!(q.clear & 7) || (!packed && (q.clear & 4)) || ((q.clear & 4) && q.clear_stencil > 255) ||
            q.left >= q.right || q.top >= q.bottom ||
            q.right > q.width || q.bottom > q.height) return ND2_INVALID;
        // A new sample layout needs a bind or a complete clear. A
        // partial first clear would expose pixels from an older target.
        if (((samples && samples != d->gpu_samples) || aa565 != d->gpu_aa565 || layout != d->gpu_layout) &&
            (!(q.clear & 1) || q.clear > 7 || (packed && q.clear != (depth_only ? 3u : 7u)) || q.left || q.top ||
             q.right != q.width || q.bottom != q.height ||
             (tbuffer && rs8_sample_mask(r.aa) != (1u << samples) - 1))) return ND2_INVALID;
        uint32_t linear = q.background;
        if (srgb && (q.clear & 1)) q.background = rs8_pack(rs8_srgb_output(rs8_rgba(q.background)));
        unsigned selected = tbuffer ? rs8_sample_mask(r.aa) : ~0u;
        if (selected & 1) rs8_clear(&r);
        for (unsigned i = 1; i < samples; ++i) {
            if (!(selected & (1u << i))) continue;
            RS8Target next = r;
            next.view[0] = rs8_sample_view(r.view[0], i);
            rs8_clear(&next);
        }
        d->gpu_samples = samples;
        d->gpu_aa565 = aa565;
        d->gpu_layout = layout;
        if (multi) rs8_clear_extra(&attachments, &q, q.version == RS8_VERSION_XRGB, linear);
        break;
    case RS8_VS_DRAW:
    case RS8_TRIPLE:
    case RS8_TRIPLE_MODEL:
    case RS8_ENV:
    case RS8_ENV_MODEL:
    case RS8_DUAL:
    case RS8_DUAL_MODEL:
    case RS8_DRAW:
    case RS8_MODEL: {
        if (!rs8_style_ok(&q, nd2_texture_end(d))) return ND2_UNSUPPORTED;
        RS8Vertex *verts;
        RS8VSDraw draw;
        RS8Triple *state = &draw.triple;
        RS8Dual *data = &state->env.dual;
        bool first = rs8_bump(q.style.stage.color);
        if (program) {
            if (!nd2_request(d, &draw, sizeof draw) || !draw.binding.layers ||
                draw.binding.layers > 3) return ND2_INVALID;
            triple = draw.binding.layers == 3;
            dual = draw.binding.layers >= 2;
            env = dual && first;
        }
        if (!triple && env != first) return ND2_UNSUPPORTED;
        if (dual) {
            unsigned bytes = triple ? sizeof *state : env ? sizeof state->env : sizeof *data;
            if (!program && !nd2_request(d, state, bytes)) return ND2_INVALID;
            r.next = data->second.layer;
            bool middle = rs8_bump(r.next.stage.color);
            if (middle && (!triple || first)) return ND2_UNSUPPORTED;
            if (triple) {
                r.third = state->third.layer;
                if (r.third.stage.color <= 1 || rs8_bump(r.third.stage.color) ||
                    !rs8_layer_ok(&r.third.image, &r.third.stage, nd2_texture_end(d))) return ND2_UNSUPPORTED;
            }
            if ((first && !r.next.image.levels) || (middle && !r.third.image.levels))
                return ND2_UNSUPPORTED;
            if (first || middle) {
                memcpy(r.bump, first ? state->env.bump : state->middle_bump, sizeof r.bump);
                unsigned op = first ? q.style.stage.color : r.next.stage.color;
                if (op == RS8_BUMP) r.bump[4] = r.bump[5] = 0;
                for (unsigned i = 0; i < 6; ++i)
                    if (!(fabsf(r.bump[i]) <= 32768.f)) return ND2_INVALID;
            }
            if (!rs8_active(&q.image) || q.style.stage.color <= 1 || r.next.stage.color <= 1 ||
                !rs8_layer_ok(&r.next.image, &r.next.stage, nd2_texture_end(d))) return ND2_UNSUPPORTED;
        } else if (q.op == RS8_MODEL && !nd2_request(d, &data->model, sizeof data->model)) return ND2_INVALID;
#ifdef RS8_METAL
        // User planes are evaluated before projection on the host.
        // The clipped triangles still enter the regular Metal queue.
        if (!fill && !line && !pair && !r.planes && !r.counting && !multi && ((program && q.primitive != RS8_POINTS &&
                       rs8_mesh_triangles(d, &r, &data->model.tl, &draw.binding)) ||
                      (q.primitive == RS8_POINTS && (q.op == RS8_MODEL || q.op == RS8_DRAW) &&
                       rs8_mesh_points(d, &r)) ||
                      (q.primitive != RS8_POINTS && q.op == RS8_MODEL &&
                       rs8_mesh_triangles(d, &r, &data->model.tl, NULL)) ||
                      (q.primitive != RS8_POINTS && (q.op == RS8_DUAL_MODEL ||
                       q.op == RS8_ENV_MODEL || q.op == RS8_TRIPLE_MODEL) &&
                       rs8_mesh_batch(d, &r, &data->model.tl, NULL, NULL,
                                      &data->second, triple ? &state->third : NULL)))) {
            rs8_stats.draws++;
            break;
        }
#endif
        RS8ClipBatch clipped_colors = {.planes = r.planes};
        bool vs20 = false;
        if (q.primitive == RS8_POINTS || line || fill) {
            RS8PSBatch points = {.budget = RS8_AREA_LIMIT, .planes = r.planes,
                .slope = fill == RS8_FILL_WIRE ? rs8_float(r.output.slope) : 0.f,
                .constant = rs8_float(r.output.bias)};
            if (!rs8_points(d, &q, &points, NULL, program, dual, triple)) {
                free(points.runs);
                free(points.position);
                return ND2_INVALID;
            }
            if ((line || fill == RS8_FILL_WIRE) && (program || (q.fvf & 14) != 4) &&
                !rs8_limit_viewport(&r, &data->model.tl)) points.visible = 0;
#ifdef RS8_METAL
            rs8_stats.draws++;
            if (points.vs20) ++rs8_stats.vs20_draws;
#endif
            rs8_submit_expanded(&r, &q, NULL, &points);
            free(points.runs);
            free(points.position);
            break;
        }
        clipped_colors.pregrid = rs8_four_bit_grid && rs8_mip_extent(rs8_fixed_sampling(&r));
        if (program || q.op == RS8_MODEL || q.op == RS8_DUAL_MODEL ||
            q.op == RS8_ENV_MODEL || q.op == RS8_TRIPLE_MODEL) {
            verts = program ? rs8_vs_vertices(d, &q, &draw, &vs20, &clipped_colors)
                            : rs8_model_vertices(d, &q, &data->model.tl, dual ? &data->second : NULL,
                                                 triple ? &state->third : NULL, &clipped_colors);
            if (verts && !rs8_limit_viewport(&r, &data->model.tl)) q.count = 0;
        } else verts = rs8_vertices(d, &q, &r.next, triple ? &r.third : NULL,
                                    clipped_colors.pregrid ? &clipped_colors.origins : NULL);
        if (!verts) {
            free(clipped_colors.data);
            return ND2_INVALID;
        }
#ifdef RS8_METAL
        rs8_stats.draws++;
        if (vs20) ++rs8_stats.vs20_draws;
#endif
        r.origins = clipped_colors.origins;
        if (clipped_colors.used) {
            RS8PSBatch triangles = {.position = verts, .visible = q.count, .colors = clipped_colors};
            rs8_submit_expanded(&r, &q, NULL, &triangles);
            free(clipped_colors.data);
        } else if (q.count && !rs8_enqueue(&r, verts)) {
#ifdef RS8_METAL
            rs8_stats.direct += q.count;
#endif
            rs8_flush();
            for (unsigned i = 0; i < q.count; ++i) {
                if (clipped_colors.origins) r.origins = clipped_colors.origins + i;
                rs8_triangle(&r, verts + i * 3);
            }
        }
        free(verts);
        break;
    }
    default: return ND2_UNSUPPORTED;
    }
    if (d->gpu) d->gpu_used = true;
    else for (unsigned i = 0; i < count; ++i) ++pair[i].generation[pair[i].front ^ 1];
#ifdef RS8_METAL
    // All secondary addresses are scoped to this draw. Finish before
    // publishing a query result or making these surfaces sampleable.
    if (r.counting || multi) rs8_drain(&r);
#endif
    if (multi && (attachments.mask || attachments.first.format)) {
        d->texture_epoch = 0;
        if (attachments.end > d->written) d->written = attachments.end;
    }
    // The guest owns all query lifetimes and totals.
    if (r.counting) d->state.address = r.samples;
    return ND2_OK;
}
