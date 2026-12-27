// Synchronous colour outputs 1..3. Only host addresses derived from
// validated local video offsets are used, and only until this draw ends.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

typedef struct {
    uint8_t *pixels;
    unsigned pitch, blend;
} RS8Attachment9;

typedef struct {
    RS8Attachment9 extra[RS8_TARGET_COUNT - 1];
    unsigned mask, end;
} RS8Multiple9;

static bool rs8_alpha_equation(unsigned equation)
{
    unsigned op = (equation >> 8) & 15;
    return op && op <= 5 && rs8_blend_factor((equation >> 12) & 15) &&
           rs8_blend_factor(equation >> 16);
}

// Check the whole set before changing RT0 or any part of the heap. The
// primary and depth spans are present only to exclude aliases. Their
// active values live in the board planes until the usual STORE or flip.
static bool rs8_multiple(RS8Multiple9 *m, const ND2 *d, const RS8Packet *q, const RS8Targets9 *t,
                         bool packed)
{
    unsigned w, h;
    bool wide = q->version == RS8_VERSION_XRGB;
    if (!nd2_geometry(d, &w, &h) || wide == (d->state.active == ND2_RGB565) ||
        (!t->z && (packed || t->z_pitch))) return false;
    unsigned bytes = wide ? 4 : 2, code = wide ? XPDM_XRGB : XPDM_565;
    unsigned start[RS8_TARGET_COUNT + 1], end[RS8_TARGET_COUNT + 1], n = 0;
    *m = (RS8Multiple9){0};
    for (unsigned i = 0; i <= RS8_TARGET_COUNT; ++i) {
        bool z = i == 1;
        CopyRequest p = {XPDM_VERSION, sizeof p, code, 1, t->base, t->pitch, q->width, q->height};
        if (z) {
            if (!t->z) continue;
            p.code = XPDM_Z;
            if (packed) p.version = XPDM_VERSION_D24S8;
            p.base = t->z;
            p.pitch = t->z_pitch;
        } else if (i >= 2) {
            const RS8ColorTarget9 *a = t->extra + (i - 2);
            if (!a->pitch && !a->base && !a->flags) continue;
            p.base = a->base;
            p.pitch = a->pitch;
        }
        if (!valid_copy(&p, z ? XPDM_HEAP : 0, XPDM_BYTES) ||
            !xpdm_hidden(p.code, p.base, p.pitch, q->width, q->height, w, h, d->scan_base, bytes) ||
            (d->swap.request && !xpdm_hidden(p.code, p.base, p.pitch, q->width, q->height,
                                              w, h, d->swap.target, bytes))) return false;
        unsigned bottom = p.base + p.pitch * q->height;
        for (unsigned j = 0; j < n; ++j)
            if (p.base < end[j] && start[j] < bottom) return false;
        start[n] = p.base;
        end[n++] = bottom;
        if (i < 2) continue;
        unsigned flags = t->extra[i - 2].flags, equation = flags & ~255u;
        bool alpha = (flags & 16) != 0;
        if ((flags & 0xe0) || (alpha && (!wide || p.base < XPDM_HEAP)) ||
            (equation && (!alpha || q->op == RS8_CLEAR || !(q->style.blend & 7) ||
                          !rs8_alpha_equation(equation)))) return false;
        unsigned blend = (q->style.blend & (7 | RS8_POST_SRGB)) | equation |
                         ((~flags & (alpha ? 15u : 7u)) << 3) | (alpha ? RS8_DEST_ALPHA : 0);
        m->extra[i - 2] = (RS8Attachment9){(uint8_t *)d->pixels + p.base, p.pitch, blend};
        m->mask |= 1u << (i - 2);
        if (bottom > m->end) m->end = bottom;
    }
    return m->mask != 0;
}

static void rs8_clear_extra(const RS8Multiple9 *m, const RS8Packet *q, bool wide)
{
    for (unsigned k = 0; k < RS8_TARGET_COUNT - 1; ++k) if (m->mask & (1u << k)) {
        const RS8Attachment9 *a = m->extra + k;
        uint32_t color = q->background & ~rs8_opaque_mask(a->blend);
        uint16_t narrow = v2_rgb(color);
        for (unsigned y = q->top; y < q->bottom; ++y) {
            uint8_t *row = a->pixels + y * a->pitch;
            if (wide) for (unsigned x = q->left; x < q->right; ++x) ((uint32_t *)row)[x] = color;
            else for (unsigned x = q->left; x < q->right; ++x) ((uint16_t *)row)[x] = narrow;
        }
    }
}

static inline unsigned rs8_shade_color(const RS8Style *s, unsigned blend, unsigned factor,
                                        RS8Color src, unsigned old, bool wide, unsigned x, unsigned y)
{
    if (blend & 7) {
        unsigned dest = wide ? old : v2_expand565((uint16_t)old);
        RS8Color dst = rs8_rgba(dest | rs8_opaque_mask(blend));
        src = rs8_blend_result(blend, s->source, s->destination, src, dst, factor);
    }
    if (blend & RS8_POST_SRGB) src = rs8_srgb_output(src);
    uint32_t rgb = rs8_pack(src);
    if (wide) rgb &= ~rs8_opaque_mask(blend);
    else rgb = s->dither ? v2_dither(rgb, x, y, false) : v2_rgb(rgb);
    return rs8_color_write(blend, old, rgb, wide);
}
