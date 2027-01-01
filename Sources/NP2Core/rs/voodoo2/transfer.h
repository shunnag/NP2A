/* Optional RS off-screen transfer. The normal PCI renderer and command FIFO
 * have already made this image. Translate only its visible rows.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "xpdm.h"
#include "stream.h"
#include "../nd2.h"
_Static_assert((unsigned)XPDM_BYTES == ND2_SIZE, "XPDM primary heap must match NPDISP memory");
static bool rs8_valid_surface(const CopyRequest *q, unsigned first, unsigned end, unsigned rows)
{
    bool packed = q && q->code == XPDM_Z && q->version == XPDM_VERSION_D24S8 && q->cards == 1;
    return q && end <= XPDM_BYTES && (q->version == XPDM_VERSION || packed) && q->size == sizeof(*q) &&
           xpdm_copy_op(q->code) && (q->cards == 1 || q->cards == 2) && q->width &&
           q->height && q->width <= xpdm_columns(rows) && q->height <= rows && rows <= xpdm_columns(rows) &&
           q->pitch >= q->width * (packed || q->code == XPDM_COPY || q->code == XPDM_XRGB ? 4 : 2) &&
           q->pitch <= 4 * xpdm_columns(rows) &&
           !((q->base | q->pitch) & 3) && q->base >= first && q->base <= end &&
           q->pitch * q->height <= end - q->base;
}
// PCI boards and multisample transfers keep the original extent.
static bool valid_copy(const CopyRequest *q, unsigned first, unsigned end)
{
    return rs8_valid_surface(q, first, end, ND2_GPU_ROWS);
}

static void rs8_write_row(uint32_t *out, const uint16_t *src, const CopyRequest *q)
{
    if (q->code != XPDM_COPY) {
        memcpy(out, src, q->width * sizeof(*src));
        return;
    }
    for (unsigned x = 0; x < q->width; x++) {
        unsigned r = src[x] >> 11, g = (src[x] >> 5) & 63, b = src[x] & 31;
        out[x] = (((r << 3) | (r >> 2)) << 16) | (((g << 2) | (g >> 4)) << 8) | (b << 3) | (b >> 2);
    }
}

static bool pull_back(const V2Card *pair, unsigned cards, uint32_t *vram, unsigned capacity,
                      const CopyRequest *q)
{
    unsigned first = q && q->code != XPDM_Z && !q->base ? 0 : XPDM_HEAP;
    if (!pair || !vram || !valid_copy(q, first, capacity) || q->version != XPDM_VERSION ||
        q->code == XPDM_XRGB || cards != q->cards ||
        (cards == 2 && !v2_linked(pair, pair + 1)))
        return false;
    V2Surface view[2];
    // Validate both boards before the first store. The PCI owner keeps the
    // back buffer private until the synchronous request has completed.
    for (unsigned i = 0; i < cards; ++i) {
        const V2Card *c = pair + i;
        if (!c->enabled || c->pending || c->reg[V2_INIT0 / 4] || c->reg[V2_LFB_MODE / 4] != 64 ||
            c->reg[V2_CMD_DEPTH / 4] || c->reg[V2_CMD_HOLES / 4] || !v2_surface(c, view + i) ||
            view[i].step != cards || view[i].phase != i || q->width > view[i].width ||
            q->height > view[i].height || c->front > 1 || (q->code == XPDM_Z && view[i].words > V2_WORDS / 3))
            return false;
    }
    for (unsigned y = 0; y < q->height; y++) {
        unsigned n = y & (cards - 1);
        const V2Card *c = pair + n;
        const uint16_t *src = c->frame + v2_index(view + n, q->code == XPDM_Z ? 2 : (c->front ^ 1), 0, y);
        uint32_t *out = vram + (q->base + y * q->pitch) / 4;
        rs8_write_row(out, src, q);
    }
    return true;
}

// One resident target uses at most eight bytes per pixel. For D24S8
// use the four bytes opposite the colour plane. The legacy arrangement
// [RGB565, D16, XRGB] is identical for both plane lengths.
static inline unsigned rs8_surface_rows(ND2Layout layout)
{
    return layout == ND2_GPU_LARGE ? ND2_GPU_LARGE_EDGE : ND2_GPU_MAX_ROWS;
}

static inline uint32_t *rs8_packed_plane(const ND2 *d, bool xrgb, unsigned words)
{
    return (uint32_t *)d->gpu + (xrgb ? 0 : words);
}

static inline uint32_t *rs8_packed_depth(const ND2 *d, bool xrgb)
{
    return rs8_packed_plane(d, xrgb, nd2_plane_words(d->gpu_layout));
}

// An extended target must always be a hidden heap surface. No larger
// scan page, PCI framebuffer, legacy allocation or AA plane is implied.
static bool rs8_hidden_layout(const ND2 *d, unsigned base, ND2Layout layout)
{
    return base >= XPDM_HEAP && nd2_paged(d->state.active) && nd2_layout_supported(d, layout);
}

#include "resolve8.h"

// The private operation accepts only a guest packet in ordinary memory.
// The GPU's private planes can be reused for another render target.
// Validate both surfaces and their disjointness before touching either.
// The depth format is explicit. A large D16 pitch is not a format hint.
// A front-buffer access never advances the displayed page.
static unsigned rs8_exchange(ND2 *d, uint32_t op)
{
    if (!d->gpu || !d->pixels || (op == XPDM_STORE && !d->gpu_used)) return ND2_UNSUPPORTED;
    unsigned w, h;
    XpdmTarget t;
    if (!nd2_geometry(d, &w, &h) || !nd2_request(d, &t, sizeof t) || t.code != op) return ND2_INVALID;
    if (t.version == XPDM_VERSION_AA || t.version == XPDM_VERSION_AA_D24S8)
        return rs8_exchange_samples(d, op, &t, w, h);
    unsigned type = t.version & ~(XPDM_SS2_FRONT | XPDM_SS2_COLOR | XPDM_SS2_AUX);
    bool quad = type == XPDM_VERSION_SS4 || type == XPDM_VERSION_SS4A1 || type == XPDM_VERSION_SS4A8;
    bool eight = type == XPDM_VERSION_SS8 || type == XPDM_VERSION_SS8A1 || type == XPDM_VERSION_SS8A8;
    bool wide_page = type == XPDM_VERSION_SS2A8 || type == XPDM_VERSION_SS4A8 || type == XPDM_VERSION_SS8A8;
    bool five = type == XPDM_VERSION_SS2A1 || type == XPDM_VERSION_SS4A1 || type == XPDM_VERSION_SS8A1;
    bool super = wide_page || five || type == XPDM_VERSION_SS2 || quad || eight;
    unsigned samples = eight ? 8 : quad ? 4 : super ? 2 : 0;
    if (super && (d->state.active != (wide_page ? ND2_XRGB : ND2_RGB565) ||
        t.format != (wide_page ? XPDM_XRGB : XPDM_565) || d->argb1555 != five ||
        (d->argb1555 && !d->output) || !d->banks9 || d->gpu_capacity < 9 || t.height > ND2_GPU_ROWS ||
        t.width != w || t.height != h || d->fence || d->swap.request ||
        ((t.version & XPDM_SS2_AUX) && !t.depth) ||
        (op == XPDM_STORE && (t.version & (XPDM_SS2_COLOR | XPDM_SS2_AUX))))) return ND2_INVALID;
    ND2Layout layout = nd2_layout(t.width, t.height);
    unsigned rows = rs8_surface_rows(layout);
    if (t.size != sizeof t || (layout && !rs8_hidden_layout(d, t.base, layout)) ||
        (op == XPDM_STORE && (d->gpu_samples != samples || d->gpu_layout != layout))) return ND2_INVALID;
    bool packed = t.version == XPDM_VERSION_D24S8 || t.version == XPDM_VERSION_FRONT8888_D24S8 ||
                  (wide_page && t.depth);
    bool front32 = t.version == XPDM_VERSION_FRONT8888 || t.version == XPDM_VERSION_FRONT8888_D24S8 ||
                   (wide_page && (t.version & XPDM_SS2_FRONT));
    bool front = front32 || t.version == XPDM_VERSION_FRONT565 || (super && (t.version & XPDM_SS2_FRONT));
    if (front && layout) return ND2_INVALID;
    if (packed ? !t.depth : !super && !front && t.version != XPDM_VERSION) return ND2_INVALID;
    unsigned bytes = d->state.active == ND2_RGB565 ? 2 : 4;
    unsigned step = rs8_target_bytes(t.format);
    if (step ? front : t.format != (bytes == 2 ? XPDM_565 : XPDM_XRGB)) return ND2_INVALID;
    if (!nd2_paged(d->state.active) && (w != 1024 || h != 768 || t.base < XPDM_HEAP)) return ND2_INVALID;
    CopyRequest surface = {XPDM_VERSION, sizeof surface, t.format, 1, t.base, t.pitch, t.width, t.height};
    if (step ? !xpdm_float_rows(t.base, t.pitch, t.width, t.height, step, rows) :
               !rs8_valid_surface(&surface, 0, XPDM_BYTES, rows)) return ND2_INVALID;
    if (front) {
        if (d->state.active != (front32 ? ND2_XRGB : ND2_RGB565) ||
            t.base != d->scan_base || t.width != w || t.height != h ||
            t.pitch != bytes * w || d->swap.request || d->fence) return ND2_INVALID;
    } else if (!xpdm_hidden(step ? XPDM_Z : t.format, t.base, t.pitch, t.width, t.height, w, h, d->scan_base, bytes))
        return ND2_INVALID;
    unsigned end = t.base + t.pitch * t.height;
    if (t.depth) {
        surface.code = XPDM_Z;
        surface.version = packed ? XPDM_VERSION_D24S8 : XPDM_VERSION;
        surface.base = t.depth;
        surface.pitch = t.z_pitch;
        // A smaller colour target may keep a larger depth attachment.
        // Index only this draw's area, using the attachment's row pitch.
        unsigned limit = !super && nd2_large_targets(d) ? ND2_GPU_LARGE_EDGE : rows;
        if (!rs8_valid_surface(&surface, XPDM_HEAP, XPDM_BYTES, limit) ||
            !xpdm_hidden(XPDM_Z, t.depth, t.z_pitch, t.width, t.height, w, h, d->scan_base, bytes))
            return ND2_INVALID;
        unsigned bottom = t.depth + t.z_pitch * t.height;
        if (t.depth < end && bottom > t.base) return ND2_INVALID;
        if (bottom > end) end = bottom;
    } else if (t.z_pitch) return ND2_INVALID;
    if (super) {
        if ((quad && !nd2_reserve_samples4(d)) || (eight && !nd2_reserve_samples8(d))) return ND2_UNSUPPORTED;
        rs8_exchange_glide(d, &t, samples, false);
        if (t.depth) rs8_exchange_glide(d, &t, samples, true);
    } else {
        unsigned words = nd2_plane_words(layout);
        uint8_t *color = bytes == 2 ? (uint8_t *)d->gpu : (uint8_t *)((uint32_t *)d->gpu + words);
        unsigned zbytes = packed ? 4 : 2;
        uint8_t *z = packed ? (uint8_t *)rs8_packed_plane(d, bytes == 4, words) : (uint8_t *)(d->gpu + words);
        for (unsigned y = 0; y < t.height; ++y) {
            unsigned i = y * nd2_plane_pitch(layout);
            uint8_t *row = (uint8_t *)d->pixels + t.base + y * t.pitch;
            uint8_t *depth = (uint8_t *)d->pixels + t.depth + y * t.z_pitch;
            if (op == XPDM_STORE) {
                if (!step) memcpy(row, color + i * bytes, t.width * bytes);
                if (t.depth) memcpy(depth, z + i * zbytes, zbytes * t.width);
            } else {
                if (!step) memcpy(color + i * bytes, row, t.width * bytes);
                if (t.depth) memcpy(z + i * zbytes, depth, zbytes * t.width);
            }
        }
    }
    if (op == XPDM_STORE) {
        d->texture_epoch = 0;
        if (end > d->written) d->written = end;
        if (front) {
            // Refresh through normal scanout. Do not signal a flip or
            // reuse a composited cursor/gamma image of the old pixels.
            d->composited = false;
            d->dirty = true;
        } else if (super && t.pitch == w * bytes && d->display_event) {
            // A Glide resolve writes the complete back page here
            // instead of using the single-sample copy command. Timing
            // still requires a draw, an end and a matching flip/copy.
            d->display_event(d, ND2_DISPLAY_RENDER, t.base);
        }
    } else {
        d->gpu_used = true;
        d->gpu_samples = samples;
        d->gpu_aa565 = false;
        d->gpu_layout = layout;
    }
    return ND2_OK;
}

static void rs8_write_image(ND2 *d, CopyRequest q)
{
    unsigned op = q.code;
    unsigned words = nd2_plane_words(d->gpu_layout);
    const uint16_t *plane = d->gpu + (op == XPDM_Z ? words : 0);
    unsigned stride = nd2_plane_pitch(d->gpu_layout);
    for (unsigned y = 0; y < q.height; ++y) {
        uint32_t *out = d->pixels + (q.base + y * q.pitch) / 4;
        if (q.version == XPDM_VERSION_D24S8)
            memcpy(out, rs8_packed_depth(d, d->state.active != ND2_RGB565) + y * stride, 4 * q.width);
        else if (op == XPDM_XRGB)
            memcpy(out, (uint32_t *)d->gpu + words + y * stride, 4 * q.width);
        else rs8_write_row(out, plane + y * stride, &q);
    }
}

#ifdef RS8_DEFER
static bool rs8_defer_copy(ND2 *, CopyRequest, bool image);
#endif

// Visibility changes only on a later DirectDraw Blt or page flip.
// Include the off-screen result in snapshots.
static unsigned v2_readback(ND2 *d, uint32_t op, const V2Card *pair, unsigned cards)
{
    CopyRequest q;
    unsigned w, h;
    if (xpdm_target_op(op)) return !pair && cards == 1 ? rs8_exchange(d, op) : ND2_UNSUPPORTED;
    if ((!pair && !d->gpu) || !cards || !xpdm_copy_op(op)) return ND2_UNSUPPORTED;
    if (!nd2_geometry(d, &w, &h) || !nd2_request(d, &q, sizeof q) || q.code != op) return ND2_INVALID;
    ND2Layout layout = nd2_layout(q.width, q.height);
    if (!rs8_valid_surface(&q, 0, XPDM_BYTES, rs8_surface_rows(layout)) ||
        layout != d->gpu_layout || (layout && (pair || !rs8_hidden_layout(d, q.base, layout)))) return ND2_INVALID;
    if (nd2_paged(d->state.active)) {
        unsigned bytes = d->state.active == ND2_RGB565 ? 2 : 4;
        if (!xpdm_hidden(op, q.base, q.pitch, q.width, q.height, w, h, d->scan_base, bytes))
            return ND2_INVALID;
    } else if (w != 1024 || h != 768 || q.base < XPDM_HEAP || op == XPDM_565) {
        return ND2_INVALID;
    }
    bool image = op != XPDM_Z && q.width == w && q.height == h &&
        (op == XPDM_565) == (d->state.active == ND2_RGB565) && q.pitch == w * (op == XPDM_565 ? 2u : 4u);
    d->texture_epoch = 0;
    if (d->gpu) {
        if (pair || cards != 1 || q.cards != 1 || !d->gpu_used || d->gpu_samples ||
            (op == XPDM_Z && q.base < XPDM_HEAP)) return ND2_UNSUPPORTED;
#ifdef RS8_DEFER
        if (d->fence && rs8_defer_copy(d, q, image)) return ND2_OK;
#endif
        rs8_write_image(d, q);
    } else if (!pull_back(pair, cards, d->pixels, XPDM_BYTES, &q)) return ND2_UNSUPPORTED;
    unsigned end = q.base + q.pitch * q.height;
    if (d->written < end) d->written = end;
    if (d->display_event && image)
        d->display_event(d, ND2_DISPLAY_RENDER, q.base);
    return ND2_OK;
}
