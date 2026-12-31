// Pack draws in submission order, without holding guest
// pages past DP2. A GPU failure can replay every draw, including blends,
// because the visible board state is committed only after completion.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "tiles8.h"
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#endif

typedef struct {
    RS8Workspace map;
    RS8Region region;
    V2Card *chip;
    ND2PixelStats *perf;
    ND2Stipple *stipple;
    RS8View view[2];
    unsigned materials, used, width, height, refs, mesh_bytes, mesh_primitives, mesh_slots;
    unsigned aa;
    // One-based material/sampler indices. No guest pointers survive a draw.
    uint16_t recent[256];
    uint32_t program_image[256]; // offset + 1 of a rebased sampler face
} RS8Queue;

static RS8Queue rs8_queue;
// A zero count denotes an expanded draw. Its range in the independent
// face arena starts at material.first, even between two indexed draws.
static RS8MeshDraw rs8_mesh_draws[RS8_MATERIALS];

// Only the serial bus owner issues commands or writes NPDISP VRAM.
// The stamp is host-only and never supplied by a guest. Recreating
// a display doesn't restart the counter. On exhaustion keep using
// byte comparisons for all subsequent bindings.
static void rs8_track(ND2 *d)
{
    static uint64_t serial;
    if (!d->texture_epoch && serial != UINT64_MAX) d->texture_epoch = ++serial;
}

// Each entry is readable only through a nonzero recent[] index in
// the current queue. A flush clears those indices, not the payload.
typedef struct {
    uint64_t epoch;
    RS8Image image;
} RS8Origin;
static RS8Origin rs8_origin[256];

// Host diagnostics only, never part of a save state. A small draw sent
// directly to the CPU is different from replay of an uncommitted batch.
typedef struct {
    uint64_t ends, draws, batches, metal, direct, replays, replayed, refused;
    uint64_t indexed, object_draws, points;
    uint64_t pixel_shaders, two_phase, shader_depth, six_samplers, vs20_draws, ps20_draws;
} RS8Stats;
static RS8Stats rs8_stats;
static bool rs8_pending(void) { return rs8_queue.materials != 0; }

static void rs8_replay(const RS8Queue *a, unsigned first, unsigned end, RS8Target *immediate)
{
    RS8Packet q = {.cards = a->region.cards, .width = a->width, .height = a->height};
    RS8Target r = {.chip = a->chip, .ram = a->map.textures, .q = &q};
    r.perf = a->perf;
    r.stipple = a->stipple;
    r.pass = rs8_region_pass(&a->region);
    r.counting = immediate && immediate->counting;
    r.multiple = immediate ? immediate->multiple : NULL;
    for (unsigned i = 0; i < q.cards; ++i) r.view[i] = a->view[i];
    for (unsigned i = first; i < end; ++i) {
        const RS8Face *face = a->map.faces + i;
        const RS8Material *m = a->map.materials + face->material;
        r.scissor = rs8_mesh_draws[face->material].scissor;
        r.origins = &face->origin;
        r.colors = !m->third.image.levels && face->colors ?
            (const RS8ClipColors *)(a->map.textures + face->colors) : NULL;
        q.style = m->style;
        q.primitive = face->edges.remainder >= RS8_LINE_TIES ? RS8_LINES : RS8_SINGLE;
        uint8_t trim = face->edges.remainder >> RS8_LINE_SHIFT;
        r.skip_last = &trim;
        r.clip_tl = (face->edges.remainder & RS8_CLIP_Z) != 0;
        r.sprite = !m->program && m->fixed_sampling == 1;
        r.fog_table = m->fog_table;
        if (m->style.fog & RS8_FOG_PIXEL) r.pixel_fog = m->pixel_fog;
        r.output = m->output;
        r.depth = rs8_stencil_side(m->depth, face->edges.remainder & RS8_BACK_FACE);
        q.image = m->image;
        r.next = m->next;
        r.third = m->third;
        memcpy(r.bump, m->bump, sizeof r.bump);
        if (m->program) {
            const RS8PSState *ps = (const RS8PSState *)(a->map.textures + (m->program - 1));
            const RS8PSFace *extra = (const RS8PSFace *)((const uint8_t *)ps + rs8_ps_bytes(ps));
            rs8_raster(&r, face->v, ps, extra + (i - m->first));
        } else rs8_triangle(&r, face->v);
    }
    if (r.counting) immediate->samples += r.samples;
}

static void rs8_plane(const RS8Queue *a, bool write)
{
    const RS8Region *p = &a->region;
    for (unsigned row = 0; row < p->height; ++row) {
        unsigned y = p->top + row, slot = y & (p->cards - 1);
        const RS8View *s = a->view + slot;
        unsigned start = (y / p->cards) * s->stride + p->left;
        uint16_t *color = s->color + start;
        uint16_t *depth = s->depth + start;
        uint32_t *ds = s->d24s8 ? s->d24s8 + start : NULL;
        if (p->features & RS8_RENDER) {
            // The render target aliases the buffer as RG32Uint. It is
            // private until successful completion, just like compute.
            uint32_t *dst = a->map.plane + 2 * 1024 * row;
            // Interleave color and depth in one pass. Storing a whole
            // pair avoids reading back half-written texture cache lines.
            uint32_t *wide = s->xrgb ? s->xrgb + start : NULL;
            unsigned x = 0, width = p->width;
#if defined(__aarch64__) && defined(__ARM_NEON)
            if (write) {
                for (; x + 4 <= width; x += 4) {
                    uint32x4x2_t pair = vld2q_u32(dst + 2*x);
                    if (wide) vst1q_u32(wide + x, pair.val[0]);
                    else vst1_u16(color + x, vmovn_u32(pair.val[0]));
                    if (ds) vst1q_u32(ds + x, pair.val[1]);
                    else vst1_u16(depth + x, vmovn_u32(pair.val[1]));
                }
            } else {
                for (; x + 4 <= width; x += 4) {
                    uint32x4x2_t pair;
                    pair.val[0] = wide ? vld1q_u32(wide + x) : vmovl_u16(vld1_u16(color + x));
                    pair.val[1] = ds ? vld1q_u32(ds + x) : vmovl_u16(vld1_u16(depth + x));
                    vst2q_u32(dst + 2*x, pair);
                }
            }
#endif
            if (write) {
                for (; x < width; ++x) {
                    if (wide) wide[x] = dst[2*x];
                    else color[x] = (uint16_t)dst[2*x];
                    if (ds) ds[x] = dst[2*x+1];
                    else depth[x] = (uint16_t)dst[2*x+1];
                }
            } else {
                for (; x < width; ++x) {
                    dst[2*x] = wide ? wide[x] : color[x];
                    dst[2*x+1] = ds ? ds[x] : depth[x];
                }
            }
            continue;
        }
        uint32_t *pair = a->map.plane + p->width * row;
        if (s->xrgb || ds) {
            // Keep both planes until completion. GPU failure can still
            // replay the original batch without modifying its input.
            uint32_t *aux = pair + rs8_depth_offset(p);
            if (write) {
                if (s->xrgb) memcpy(s->xrgb + start, pair, 4 * p->width);
                else for (unsigned x = 0; x < p->width; ++x) color[x] = (uint16_t)pair[x];
                if (ds) memcpy(ds, aux, 4 * p->width);
                else for (unsigned x = 0; x < p->width; ++x) depth[x] = (uint16_t)aux[x];
            } else {
                if (s->xrgb) memcpy(pair, s->xrgb + start, 4 * p->width);
                else for (unsigned x = 0; x < p->width; ++x) pair[x] = color[x];
                if (ds) memcpy(aux, ds, 4 * p->width);
                else for (unsigned x = 0; x < p->width; ++x) aux[x] = depth[x];
            }
        } else if (write) {
            for (unsigned x = 0; x < p->width; ++x) {
                color[x] = (uint16_t)pair[x];
                depth[x] = (uint16_t)(pair[x] >> 16);
            }
        } else for (unsigned x = 0; x < p->width; ++x)
            pair[x] = color[x] | ((uint32_t)depth[x] << 16);
    }
}

// Use the same origin and tile-expanded extent as the primary plane.
// Each active slot occupies a contiguous layer. Narrow values use one
// full word, so two threads never update halves of the same word.
static void rs8_extra_planes(const RS8Region *p, const RS8Multiple9 *m, uint32_t *planes, bool write)
{
    for (unsigned k = 0; k < RS8_TARGET_COUNT; ++k) if (p->mask & (1u << k)) {
        const RS8Attachment9 *a = k ? m->extra + k - 1 : &m->first;
        unsigned bytes = a->format ? rs8_target_bytes(a->format) : (p->features & RS8_WIDE_TARGET) ? 4 : 2;
        unsigned stride = p->width * (bytes > 4 ? bytes / 4 : 1);
        for (unsigned row = 0; row < p->height; ++row, planes += stride) {
            uint8_t *src = a->pixels + (p->top + row) * a->pitch + p->left * bytes;
            if (bytes >= 4) {
                if (write) memcpy(src, planes, p->width * bytes);
                else memcpy(planes, src, p->width * bytes);
            } else {
                uint16_t *narrow = (uint16_t *)src;
                if (write) for (unsigned x = 0; x < p->width; ++x) narrow[x] = (uint16_t)planes[x];
                else for (unsigned x = 0; x < p->width; ++x) planes[x] = narrow[x];
            }
        }
    }
}

static void rs8_mesh_result(RS8Queue *, bool);
#ifdef RS8_DEFER
static ND2 *rs8_owner;
static bool rs8_submit_end(ND2 *);
static void rs8_finish_frame(void);
#endif

static void rs8_triangle_result(RS8Queue *a, bool ok, const uint32_t *stats, RS8Target *immediate)
{
    const RS8Region *r = &a->region;
    if (ok) {
        rs8_plane(a, true);
        rs8_stats.batches++;
        rs8_stats.metal += r->faces;
        if (immediate && immediate->counting) immediate->samples += stats[0];
        // Count exactly once, when the colour and depth planes commit.
        // A failed pass takes the CPU path below using the same owner.
        if (a->perf) {
            unsigned out = 0, depth = 0, alpha = 0, key = 0, masked = 0;
            if (r->features & RS8_RENDER) {
                for (unsigned i = 0; i < RS8_STAT_BINS; ++i) {
                    const uint32_t *bin = a->map.stats + i * RS8_STAT_EVENTS;
                    out += bin[0];
                    depth += bin[1];
                    alpha += bin[2];
                    key += bin[3];
                    masked += bin[4];
                }
            } else {
                // Single-card compute leaves the second card's slots free.
                out = stats[0]; key = stats[1]; depth = stats[2]; masked = stats[3]; alpha = stats[4];
            }
            unsigned n = out + depth + alpha + key + masked;
            nd2_stipple_track(a->stipple, n);
            nd2_count_pixels(a->perf, n, key, depth, alpha, out);
        }
        for (unsigned i = 0; a->chip && i < a->region.cards; ++i) {
            V2Card *c = a->chip + i;
            unsigned pixels = stats[i], z = stats[i + 2], alpha = stats[i + 4];
            c->triangles += a->region.faces;
            c->fragments += pixels;
            c->rejected += z;
            v2_count(c, V2_TRI_OUT, a->region.faces);
            v2_count_pixels(c, pixels + z + alpha, z, pixels);
            v2_count(c, V2_ALPHA_FAIL, alpha);
        }
    } else {
        rs8_replay(a, 0, r->faces, immediate);
        rs8_stats.replays++;
        rs8_stats.replayed += r->faces;
    }
}

static void rs8_pass(RS8Queue *a, RS8Target *immediate)
{
    if (a->mesh_bytes) {
        rs8_plane(a, false);
        rs8_mesh_result(a, rs8_metal_mesh_run(rs8_mesh_draws, a->materials, &a->region));
        return;
    }
    uint32_t stats[RS8_METRICS];
    // For sparse geometry the grid cuts thousands of off-pixel edge
    // tests. Flat layers keep their direct shader walk.
    const RS8Region *r = &a->region;
    unsigned tiles = ((r->width + 15) / 16) * ((r->height + 15) / 16);
    // D3D queries use the synchronous compute counters.
    // Counted and multi-target draws own the queue until completion.
    if (!immediate && !a->chip && a->width <= 1024 && a->height <= RS8_ROWS && rs8_metal_triangles(r)) {
        a->region.features |= RS8_RENDER;
    } else if (r->faces > 128 || a->refs * 3 < tiles * r->faces) {
        // Each 16x16 reference expands to at most four 8x8 references.
        // Bound capacity before binning and keep the coarser lists for
        // large faces or small batches that cannot amortise a bigger index.
        bool fine = r->faces >= 512 && a->refs <= RS8_REFS / 4 && a->refs <= r->faces * 8;
        unsigned shift = fine ? 3 : 4;
        unsigned mask = (1u << shift) - 1;
        // One threadgroup reads one list. Extend only towards the
        // origin and copy unmodified pixels back with the same planes.
        a->region.width += r->left & mask;
        a->region.height += r->top & mask;
        a->region.left &= ~mask;
        a->region.top &= ~mask;
        a->region.tiled = shift;
        rs8_bin(a->map.bins, r->faces, fine, rs8_large_region(r));
    }
    rs8_plane(a, false);
    RS8Multiple9 *m = immediate ? immediate->multiple : NULL;
    uint32_t *planes = NULL;
    if (m && (m->mask || m->first.format)) {
        a->region.mask = (m->mask << 1) | !!m->first.format;
        a->region.formats[0] = m->first.format;
        for (unsigned k = 0; k < RS8_TARGET_COUNT - 1; ++k) {
            a->region.blend[k] = m->extra[k].blend;
            a->region.formats[k+1] = m->extra[k].format;
        }
        planes = rs8_metal_outputs(r);
        if (planes) rs8_extra_planes(r, m, planes, false);
    }
    bool ok = (!r->mask || planes) && rs8_metal_run(r, stats);
    if (ok && planes) rs8_extra_planes(r, m, planes, true);
    rs8_triangle_result(a, ok, stats, immediate);
}

// The projected arena belongs to the bus thread again after each pass.
// Translate on the exact 1/256 grid. This keeps the same top-left test,
// barycentrics, gradients and CPU replay for every sample. Reuse all
// texture snapshots, vertex programs and indexed geometry.
static void rs8_move_faces(RS8Queue *a, RS8Offset from, RS8Offset to)
{
    float dx = (from.x - to.x) * (1.f / RS8_GRID);
    float dy = (from.y - to.y) * (1.f / RS8_GRID);
    for (unsigned i = 0; i < a->region.faces; ++i) {
        RS8Face *f = a->map.faces + i;
        V2Point p[3];
        for (unsigned j = 0; j < 3; ++j) {
            f->v[j].x += dx;
            f->v[j].y += dy;
            p[j] = (V2Point){(int)(f->v[j].x * RS8_GRID), (int)(f->v[j].y * RS8_GRID)};
        }
        unsigned flags = f->edges.remainder & (RS8_BACK_FACE | RS8_FAR_PLANE | RS8_CLIP_Z);
        f->edges = rs8_edges(p, false);
        f->edges.remainder |= flags;
    }
}

// Preserve the original view and projection across sample submissions.
// A single bus owner advances this sequence, including after a replay.
typedef struct {
    RS8Region region;
    RS8View base;
    RS8Offset previous;
    unsigned mask;
} RS8Passes;

static RS8Passes rs8_passes(const RS8Queue *a)
{
    unsigned mask = rs8_sample_mask(a->aa);
    unsigned planes = (1u << rs8_sample_count(a->aa)) - 1;
    return (RS8Passes){.region = a->region, .base = a->view[0], .mask = mask & planes};
}

static void rs8_select_pass(RS8Queue *a, RS8Passes *p)
{
    unsigned i = (unsigned)__builtin_ctz(p->mask);
    p->mask &= p->mask - 1;
    a->view[0] = rs8_sample_view(p->base, i);
    a->region = p->region;
    unsigned position = rs8_position(a->aa, i);
    if (position) {
        RS8Offset offset = rs8_shading_offset(position);
        rs8_move_faces(a, p->previous, offset);
        p->previous = offset;
        // Supersampling shades the translated geometry at the current
        // point. Only MSAA needs a return to the pixel centre.
        if (a->aa & RS8_GLIDE_SS) return;
        a->region.features |= position << RS8_POSITION_SHIFT;
        if (rs8_legacy_profile) a->region.features |= RS8_LEGACY_MSAA;
    }
}

static void rs8_drain(RS8Target *immediate)
{
    RS8Queue *a = &rs8_queue;
    if (!rs8_pending()) return;
#ifdef RS8_DEFER
    if (rs8_owner) {
        rs8_finish_frame();
        return;
    }
#endif
    if (!a->aa) rs8_pass(a, immediate);
    else {
        RS8Passes passes = rs8_passes(a);
        while (passes.mask) {
            rs8_select_pass(a, &passes);
            rs8_pass(a, immediate);
        }
    }
    *a = (RS8Queue){0};
}

static void rs8_flush(void)
{
    rs8_drain(NULL);
}

// Counted draws and extra targets start with an empty queue. If a
// capacity limit splits their slope-bias runs, finish each part with
// the same attachments and accumulate samples until the draw returns.
static void rs8_flush_draw(RS8Target *r)
{
    rs8_drain(r->counting || r->multiple ? r : NULL);
}

// A DP2 draw may refer to a mutable surface, even at exactly the same
// guest address. Share an immutable snapshot only on a full byte
// match, including row padding and all mip levels.
static bool rs8_same_image(const RS8Queue *a, const RS8Target *r, const unsigned *sizes,
                           const RS8Image *img, const RS8Image *old)
{
    if (old->width != img->width || old->height != img->height ||
        old->format != img->format || old->levels != img->levels) return false;
    for (unsigned j = 0; j < img->levels; ++j)
        if (rs8_pitch_at(old, j) != rs8_pitch_at(img, j) ||
            memcmp(a->map.textures + rs8_offset_at(old, j), r->ram + rs8_offset_at(img, j), sizes[j])) return false;
    return true;
}

// A material often returns after a different texture, or on the other
// sampler. The guest offset only supplies a candidate. Skip the byte
// comparison only for the exact same validated layout and contents.
static unsigned rs8_slot(const RS8Image *s)
{
    return (s->offset[0] * 0x9e3779b1u) >> 24;
}

static const RS8Image *rs8_recent(const RS8Queue *a, const RS8Target *r, const unsigned *sizes,
                                  const RS8Image *img, const RS8Image *prev)
{
    unsigned slot = rs8_slot(img), code = a->recent[slot];
    const RS8Image *other = NULL;
    if (code) {
        const RS8Material *m = a->map.materials + ((code - 1) / 3);
        unsigned sampler = (code - 1) % 3;
        other = sampler == 2 ? &m->third.image : sampler == 1 ? &m->next.image : &m->image;
        const RS8Origin *src = rs8_origin + slot;
        // Compare the original descriptor. The snapshot itself contains
        // relocated addresses, including the tail of a large mip chain.
        if (r->epoch && r->epoch == src->epoch && !memcmp(img, &src->image, sizeof(*img))) return other;
    }
    if (rs8_same_image(a, r, sizes, img, prev)) return prev;
    if (!other) return NULL;
    if (other == prev || !rs8_same_image(a, r, sizes, img, other)) return NULL;
    return other;
}

static bool rs8_enqueue_reserved(RS8Target *r, const RS8Vertex *vertices, unsigned reserve)
{
    const RS8Packet *q = r->q;
    bool mesh = vertices == NULL;
    // Glide submits projected vertices. If another client submits object
    // space draws during measurement, use the projected path for those too.
    if (mesh && r->perf) return false;
    // These draws require pipelines outside the first projected set.
    // Keep their original CPU path instead of submitting them for replay.
    if ((r->aa || (r->multiple && (r->multiple->mask || r->multiple->first.format))) &&
        rs8_metal_specializing()) return false;
    // The rotating mask has a serial dependency between covered pixels
    // and even between primitives. Keep that mode in raster order.
    if (r->stipple && r->stipple->mode == ND2_STIPPLE_ROTATE) return false;
    if (v2_unavailable || !q->count || (!mesh && q->count > RS8_GROUP)) return false;
    // Large single-sample offscreen draws use the compute buffer. The
    // interleaved render texture for mesh and projected passes stays 1K.
    if (q->width > RS8_LARGE || q->height > RS8_LARGE ||
        ((q->width > 1024 || q->height > RS8_ROWS) && (mesh || r->aa || r->chip || q->cards != 1))) return false;
    int x0 = (int)q->width, y0 = (int)q->height, x1 = 0, y1 = 0;
    uint64_t covered = 0;
    unsigned refs = 0;
    if (mesh) {
        x0 = y0 = 0;
        x1 = (int)q->width;
        y1 = (int)q->height;
    } else for (unsigned i = 0; i < q->count; ++i) {
        int radius = r->aa && !(r->aa & RS8_AA_CENTER) ? (r->aa & RS8_AA2 ? 64 : r->aa & RS8_AA9 ? 80 : 96) : 0;
        if (!rs8_bounds(q, vertices + 3*i, radius, rs8_batch + i, &refs, &x0, &y0, &x1, &y1)) return false;
        covered += rs8_batch[i].area;
    }
    // A whole integrated frame can arrive as individual quads. Start
    // the pass with the first one, so each subsequent draw can share
    // the same ordered snapshots and the frame fence. PCI boards still
    // have to reduce per-pixel hardware counters for small batches.
    if (!mesh && r->chip && !rs8_pending() && q->count <= 8 &&
        (covered < 65536ull * 2 * RS8_UNIT_AREA || (x1 - x0) * (y1 - y0) < 65536)) return false;
    const RS8Image *image[3] = {&q->image, &r->next.image, &r->third.image};
    unsigned sizes[3][RS8_WIDE_LODS], bytes[3] = {0};
    unsigned source[3] = {0, 1, 2};
    for (unsigned i = 0; i < 3; ++i) {
        // All samplers in this draw observe the same instant. When
        // their entire original layouts agree, snapshot the pixels
        // once, keeping coordinates, filters and blend state separate.
        if (i && image[i]->levels) {
            for (unsigned k = 0; k < i; ++k) {
                if (image[k]->offset[0] == image[i]->offset[0] &&
                    !memcmp(image[k], image[i], sizeof(RS8Image))) {
                    source[i] = k;
                    break;
                }
            }
            if (source[i] != i) continue;
        }
        for (unsigned j = 0; j < image[i]->levels; ++j) {
            sizes[i][j] = rs8_level_bytes(image[i], j);
            bytes[i] += (sizes[i][j] + 3) & ~3u;
        }
    }
    if (reserve > RS8_SNAPSHOT || bytes[0] + bytes[1] + bytes[2] > RS8_SNAPSHOT - reserve) return false;
    RS8Queue *a = &rs8_queue;
    RS8Region *b = &a->region;
    // The mesh encoder sets a rectangle per draw. Projected-only
    // batches can use the tile kernel, which has one shared rectangle.
    bool shared_scissor = !mesh && !a->mesh_bytes;
    if (rs8_pending() && (a->aa != r->aa || a->view[0].color != r->view[0].color ||
                          a->view[0].xrgb != r->view[0].xrgb ||
                          a->view[0].d24s8 != r->view[0].d24s8 ||
                          (shared_scissor && memcmp(&b->scissor, &r->scissor, sizeof b->scissor)) ||
                          a->chip != r->chip || a->perf != r->perf || a->stipple != r->stipple ||
                          b->cards != q->cards || a->width != q->width ||
        a->height != q->height || (!mesh && RS8_GROUP - b->faces < q->count) ||
        a->materials == RS8_MATERIALS || RS8_REFS - a->refs < refs)) rs8_flush_draw(r);
    const RS8Image *reuse[3] = {NULL};
    if (a->materials) {
        const RS8Material *old = &a->map.materials[a->materials - 1];
        // Reuse each snapshot independently. A capacity flush also
        // invalidates matches for every other sampler.
        if (bytes[0]) reuse[0] = rs8_recent(a, r, sizes[0], image[0], &old->image);
        if (bytes[1]) reuse[1] = rs8_recent(a, r, sizes[1], image[1], &old->next.image);
        if (bytes[2]) reuse[2] = rs8_recent(a, r, sizes[2], image[2], &old->third.image);
        unsigned need = (reuse[0] ? 0 : bytes[0]) + (reuse[1] ? 0 : bytes[1]) + (reuse[2] ? 0 : bytes[2]);
        if (need + reserve > RS8_SNAPSHOT - a->used) {
            rs8_flush_draw(r);
            reuse[0] = reuse[1] = reuse[2] = NULL;
        }
    }
    if (!rs8_pending()) {
        if (!rs8_metal_map(&a->map)) return false;
        b->cards = q->cards;
        a->aa = r->aa;
        b->scissor = r->scissor;
        if (r->view[0].xrgb) b->features |= RS8_WIDE_TARGET;
        if (r->view[0].d24s8) b->features |= RS8_WIDE_DEPTH;
        a->chip = r->chip;
        a->perf = r->perf;
        a->stipple = r->stipple;
        if (a->stipple && a->stipple->mode == ND2_STIPPLE_PATTERN) {
            b->stippled = 1;
            b->stipple = a->stipple->word;
        }
        if (a->perf) b->features |= RS8_PIXEL_STATS;
        a->width = q->width;
        a->height = q->height;
        for (unsigned i = 0; i < q->cards; ++i) a->view[i] = r->view[i];
    } else {
        if (x0 > (int)b->left) x0 = (int)b->left;
        if (y0 > (int)b->top) y0 = (int)b->top;
        if (x1 < (int)(b->left + b->width)) x1 = (int)(b->left + b->width);
        if (y1 < (int)(b->top + b->height)) y1 = (int)(b->top + b->height);
    }
    b->left = (unsigned)x0;
    b->top = (unsigned)y0;
    b->width = (unsigned)(x1 - x0);
    b->height = (unsigned)(y1 - y0);
    a->refs += refs;
    unsigned index = a->materials++;
    RS8Material *m = a->map.materials + index;
    m->program = 0;
    m->fixed_sampling = r->sprite ? 1 : rs8_fixed_sampling(r);
    unsigned extent = rs8_mip_extent(m->fixed_sampling);
    m->first = b->faces;
    rs8_mesh_draws[index].count = 0;
    rs8_mesh_draws[index].scissor = r->scissor;
    m->style = q->style;
    if (m->style.fog & RS8_FOG_PIXEL) m->pixel_fog = r->pixel_fog;
    if ((m->style.fog & (RS8_FOG_FBI | 3)) == (RS8_FOG_FBI | 2))
        memcpy(m->fog_table, r->fog_table, sizeof m->fog_table);
    m->output = r->output;
    m->depth = r->depth;
    m->next.stage = r->next.stage;
    m->third.stage = r->third.stage;
    memcpy(m->bump, r->bump, sizeof m->bump);
    for (unsigned i = 0; i < 3; ++i) {
        if (image[i]->levels && rs8_extended_format(image[i]->format)) b->features |= RS8_NEEDS_EXTENDED;
        if (i && rs8_active(image[i])) b->features |= RS8_NEEDS_LAYERS;
        if (image[i]->levels && image[i]->format != RS8_565) b->features |= RS8_NON_565;
        const RS8Stage *stage = i == 2 ? &m->third.stage : i == 1 ? &m->next.stage : &m->style.stage;
        if (image[i]->levels > 1 && (stage->mip & 3u) > 1) b->features |= RS8_NEEDS_LEVELS;
        RS8Image *copy = i == 2 ? &m->third.image : i == 1 ? &m->next.image : &m->image;
        _Static_assert(RS8_MATERIALS * 3 <= UINT16_MAX, "snapshot cache index");
        if (bytes[i]) {
            unsigned slot = rs8_slot(image[i]);
            a->recent[slot] = (uint16_t)(3 * index + i + 1);
            RS8Origin *src = rs8_origin + slot;
            src->epoch = r->epoch;
            if (r->epoch) src->image = *image[i];
        }
        if (source[i] != i) {
            *copy = source[i] ? m->next.image : m->image;
            continue;
        }
        if (reuse[i]) {
            *copy = *reuse[i];
            continue;
        }
        *copy = *image[i];
        for (unsigned j = 0; j < image[i]->levels; ++j) {
            memcpy(a->map.textures + a->used, r->ram + rs8_offset_at(image[i], j), sizes[i][j]);
            rs8_assign_offset(copy, j, a->used);
            a->used += (sizes[i][j] + 3) & ~3u;
        }
    }
    if (mesh) {
        a->mesh_primitives += q->count;
        b->features |= RS8_RENDER;
        return true;
    }
    for (unsigned i = 0; i < q->count; ++i) {
        rs8_tiles[b->faces] = rs8_batch[i].tiles;
        RS8Face *face = a->map.faces + b->faces++;
        memcpy(face->v, vertices + 3*i, sizeof(face->v));
        face->material = (uint16_t)index;
        face->origin = r->origins ? r->origins[i] : 0;
        face->edges = rs8_batch[i].edges;
        if (r->clip_tl) face->edges.remainder |= RS8_CLIP_Z;
        if (r->skip_last && r->skip_last[i])
            face->edges.remainder = (face->edges.remainder & ~RS8_LINE_TIES) | ((unsigned)r->skip_last[i] << RS8_LINE_SHIFT);
        if (rs8_far_plane(r, face->v)) face->edges.remainder |= RS8_FAR_PLANE;
        if (face->edges.remainder & RS8_BACK_FACE) rs8_reverse(face->v, NULL);
        face->inverse = 1.f / (float)rs8_batch[i].area;
        RS8Basis basis = rs8_basis(face->v, RS8_UNIT_AREA * face->inverse, m->style.cull == RS8_SMOOTH_CULL);
        face->lod = r->sprite ? rs8_sprite_lod(image[0], face->v) : rs8_lod(image[0], face->v, basis, 0, extent);
        face->lod1 = rs8_lod(image[1], face->v, basis, 1, extent);
        if (image[2]->levels) face->lod2 = rs8_lod(image[2], face->v, basis, 2, extent);
        else face->colors = 0;
    }
    return true;
}

static bool rs8_enqueue(RS8Target *r, const RS8Vertex *vertices)
{
    return rs8_enqueue_reserved(r, vertices, 0);
}
