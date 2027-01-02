// Synchronous colour outputs. Only host addresses derived from
// validated local video offsets are used, and only until this draw ends.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

typedef struct {
    uint8_t *pixels;
    unsigned pitch, blend, format;
} RS8Attachment9;

typedef struct {
    RS8Attachment9 first, extra[RS8_TARGET_COUNT - 1];
    unsigned mask, end, extended, floating;
} RS8Multiple9;

static bool rs8_alpha_equation(unsigned equation)
{
    unsigned op = (equation >> 8) & 15;
    return op && op <= 5 && rs8_blend_factor((equation >> 12) & 15) &&
           rs8_blend_factor(equation >> 16);
}

// Check the whole set before changing RT0 or any part of the heap.
// Primary integer colour and Z live in the board planes until STORE.
// Extended outputs stay at their original precision in local memory.
static bool rs8_multiple(RS8Multiple9 *m, const ND2 *d, const RS8Packet *q, const RS8Targets9 *t,
                         bool packed, const unsigned *formats, bool srgb)
{
    unsigned w, h;
    unsigned rows = rs8_surface_rows(nd2_layout(q->width, q->height));
    bool wide = q->version == RS8_VERSION_XRGB;
    if (!nd2_geometry(d, &w, &h) || wide == (d->state.active == ND2_RGB565) ||
        (!t->z && (packed || t->z_pitch))) return false;
    unsigned bytes = wide ? 4 : 2, code = wide ? XPDM_XRGB : XPDM_565;
    unsigned start[RS8_TARGET_COUNT + 1], end[RS8_TARGET_COUNT + 1], n = 0;
    bool encoded = !formats || !formats[0];
    *m = (RS8Multiple9){0};
    for (unsigned i = 0; i <= RS8_TARGET_COUNT; ++i) {
        bool z = i == 1;
        unsigned slot = i ? i - 1 : 0, format = formats && !z ? formats[slot] : 0;
        CopyRequest p = {XPDM_VERSION, sizeof p, code, 1, t->base, t->pitch, q->width, q->height};
        if (z) {
            if (!t->z) continue;
            p.code = XPDM_Z;
            if (packed) p.version = XPDM_VERSION_D24S8;
            p.base = t->z;
            p.pitch = t->z_pitch;
        } else if (i >= 2) {
            const RS8ColorTarget9 *a = t->extra + (i - 2);
            if (!a->pitch && !a->base && !a->flags && !format) continue;
            p.base = a->base;
            p.pitch = a->pitch;
        }
        if (format) {
            unsigned size = rs8_target_bytes(format);
            if (!size || !xpdm_float_rows(p.base, p.pitch, q->width, q->height, size, rows)) return false;
            m->extended |= 1u << slot;
            if (rs8_float_bytes(format)) m->floating |= 1u << slot;
        } else {
            unsigned limit = z && nd2_large_targets(d) ? ND2_GPU_LARGE_EDGE : rows;
            if (!rs8_valid_surface(&p, z ? XPDM_HEAP : 0, XPDM_BYTES, limit)) return false;
        }
        unsigned check = format ? XPDM_Z : p.code;
        if (!xpdm_hidden(check, p.base, p.pitch, q->width, q->height, w, h, d->scan_base, bytes) ||
            (d->swap.request && !xpdm_hidden(check, p.base, p.pitch, q->width, q->height,
                                              w, h, d->swap.target, bytes))) return false;
        unsigned bottom = p.base + p.pitch * q->height;
        for (unsigned j = 0; j < n; ++j)
            if (p.base < end[j] && start[j] < bottom) return false;
        start[n] = p.base;
        end[n++] = bottom;
        if (z || (!i && !format)) continue;
        if (bottom > m->end) m->end = bottom;
        if (!i) {
            if (!!(q->style.blend & RS8_DEST_ALPHA) != rs8_target_alpha(format) ||
                (q->style.blend & RS8_POST_SRGB)) return false;
            m->first = (RS8Attachment9){(uint8_t *)d->pixels + p.base, p.pitch, q->style.blend, format};
            continue;
        }
        unsigned flags = t->extra[i - 2].flags, equation = flags & ~255u;
        bool alpha = (flags & 16) != 0;
        if ((flags & 0xe0) || (format ? alpha != rs8_target_alpha(format) :
                                         alpha && (!wide || p.base < XPDM_HEAP)) ||
            (equation && (!alpha || q->op == RS8_CLEAR || !(q->style.blend & 7) ||
                          !rs8_alpha_equation(equation)))) return false;
        unsigned blend = (q->style.blend & 7) | equation |
                         ((~flags & (alpha ? 15u : 7u)) << 3) | (alpha ? RS8_DEST_ALPHA : 0);
        if (!format) {
            encoded = true;
            if (srgb) blend |= RS8_POST_SRGB;
        }
        m->extra[i - 2] = (RS8Attachment9){(uint8_t *)d->pixels + p.base, p.pitch, blend, format};
        m->mask |= 1u << (i - 2);
    }
    // A write conversion on a set of exclusively linear outputs
    // remains an invalid request. An empty slot is not a target.
    if (srgb && !encoded) return false;
    return formats ? m->extended != 0 : m->mask != 0;
}

static inline void rs8_extended_write(uint8_t *dst, unsigned format, unsigned blend, RS8Color value)
{
    if (rs8_target_565(format)) {
        uint16_t rgb = 0;
        if (blend & 0x38) memcpy(&rgb, dst, 2);
        rgb = (uint16_t)rs8_color_write(blend, rgb, v2_rgb(rs8_pack(value)), false);
        memcpy(dst, &rgb, 2);
        return;
    }
    if (rs8_unorm_target(format)) {
        for (unsigned i = 0; i < rs8_channel_bytes(format) / 4; ++i) {
            uint32_t word;
            memcpy(&word, dst + 4 * i, 4);
            word = rs8_unorm_word(word, format, blend, value, i);
            memcpy(dst + 4 * i, &word, 4);
        }
        return;
    }
    unsigned size = format >= RS8_R32F ? 4 : 2;
    for (unsigned i = 0; i < rs8_float_bytes(format) / size; ++i) {
        if (blend & (8u << i)) continue;
        rs8_write_channel(dst + i * size, size, value[i]);
    }
}

static inline unsigned rs8_shade_color(const RS8Style *s, unsigned blend, unsigned factor,
                                        RS8Color src, unsigned old, bool wide, unsigned x, unsigned y)
{
    if (blend & 7) {
        if (!wide && (s->dither == RS8_GLIDE_4X4 || s->dither == RS8_GLIDE_2X2)) {
            bool small = s->dither == RS8_GLIDE_2X2;
            unsigned rgb = rs8_glide_blend(rs8_pack(src), old, s->source, s->destination,
                                            small ? 0 : v2_dither_sub(x, y));
            return rs8_color_write(blend, old, v2_dither(rgb, x, y, small), false);
        }
        unsigned dest = wide ? old : v2_expand565((uint16_t)old);
        RS8Color dst = rs8_rgba(dest | rs8_opaque_mask(blend));
        src = rs8_blend_result(blend, s->source, s->destination, src, dst, factor);
    }
    if (blend & RS8_POST_SRGB) src = rs8_srgb_output(src);
    uint32_t rgb = rs8_pack(src);
    if (wide) rgb &= ~rs8_opaque_mask(blend);
    else rgb = s->dither ? v2_dither(rgb, x, y, s->dither == RS8_GLIDE_2X2) : v2_rgb(rgb);
    return rs8_color_write(blend, old, rgb, wide);
}

static inline void rs8_extended_fragment(const RS8Attachment9 *a, const RS8Style *s, unsigned factor,
                                       RS8Color src, unsigned x, unsigned y)
{
    uint8_t *dst = a->pixels + y * a->pitch + x * rs8_target_bytes(a->format);
    if (rs8_target_565(a->format)) {
        uint16_t rgb;
        memcpy(&rgb, dst, 2);
        rgb = (uint16_t)rs8_shade_color(s, a->blend, factor, src, rgb, false, x, y);
        memcpy(dst, &rgb, 2);
        return;
    }
    if (a->blend & 7)
        src = rs8_blend_result(a->blend, s->source, s->destination, src, rs8_texel(dst, a->format), factor);
    rs8_extended_write(dst, a->format, a->blend, src);
}

static void rs8_clear_extra(const RS8Multiple9 *m, const RS8Packet *q, bool wide, uint32_t linear)
{
    for (unsigned k = 0; k < RS8_TARGET_COUNT; ++k) if (m->extended & (1u << k)) {
        const RS8Attachment9 *a = k ? m->extra + k - 1 : &m->first;
        RS8Color color = rs8_rgba(linear);
        unsigned step = rs8_target_bytes(a->format);
        for (unsigned y = q->top; y < q->bottom; ++y) {
            uint8_t *row = a->pixels + y * a->pitch;
            for (unsigned x = q->left; x < q->right; ++x)
                rs8_extended_write(row + x * step, a->format, 0, color);
        }
    }
    for (unsigned k = 0; k < RS8_TARGET_COUNT - 1; ++k) if (m->mask & (1u << k)) {
        const RS8Attachment9 *a = m->extra + k;
        if (a->format) continue;
        uint32_t color = q->background & ~rs8_opaque_mask(a->blend);
        uint16_t narrow = v2_rgb(color);
        for (unsigned y = q->top; y < q->bottom; ++y) {
            uint8_t *row = a->pixels + y * a->pitch;
            if (wide) for (unsigned x = q->left; x < q->right; ++x) ((uint32_t *)row)[x] = color;
            else for (unsigned x = q->left; x < q->right; ++x) ((uint16_t *)row)[x] = narrow;
        }
    }
}
