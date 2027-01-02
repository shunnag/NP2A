// Apply guest writes in bus order. A write of the same value twice
// still executes both blend operations. The staging texture is an
// ordinary Direct3D allocation again as soon as the client unlocks.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "nd2_lfb_math.h"

static inline bool nd2_lfb_overlap(const ND2Lfb *p, unsigned off, unsigned end)
{
    return end > p->window && off < p->window + nd2_lfb_stride(p) * p->height;
}

// The read pointer may be retained across write format changes. Publish
// the result after the depth/alpha tests, blend and final quantization.
static inline void nd2_lfb_publish(ND2 *d, unsigned row, unsigned x, uint16_t value)
{
    const ND2Lfb *p = &d->lfb;
    unsigned at = p->readback + 2 * (row * ND2_LFB_PITCH21 + x);
    memcpy((uint8_t *)d->pixels + at, &value, 2);
    nd2_record_write(d, at, at + 2);
}

// A raw write lock can still be read by the application. A discarded
// texture has unspecified contents. Seed visible lanes from the actual
// surfaces before monitoring writes, without counting the initial copy.
static void nd2_lfb_seed(ND2 *d, const ND2Lfb *p)
{
    uint8_t *vram = (uint8_t *)d->pixels;
    unsigned fmt = p->format, layout = p->layout, five = nd2_lfb_1555(p);
    unsigned swap = !!(layout & 4) ^ !!(layout & 8);
    for (unsigned row = 0; row < p->height; ++row) {
        unsigned y = p->origin ? p->height - 1 - row : row;
        uint8_t *out = vram + p->window + row * p->stride;
        const uint8_t *color = vram + p->color + y * p->pitch;
        const uint8_t *z = vram + p->z + y * p->z_pitch;
        if (p->version == ND2_LFB_RAW_Z32) {
            if (fmt == 8 && !(layout & 12)) {
                memcpy(out, z, 4 * p->width);
                continue;
            }
            for (unsigned x = 0; x < p->width; ++x) {
                uint32_t depth;
                memcpy(&depth, z + 4*x, 4);
                if (fmt == 15) {
                    uint16_t v = (uint16_t)(depth >> 16);
                    if (layout & 4) v = __builtin_bswap16(v);
                    memcpy(out + 2*(x ^ swap), &v, 2);
                } else {
                    uint32_t value;
                    if (fmt == 8) value = nd2_lfb_shuffle32(depth, layout);
                    else {
                        uint32_t c;
                        memcpy(&c, color + 4*x, 4);
                        value = nd2_lfb_encode_pair(c, depth, layout, fmt);
                    }
                    memcpy(out + 4*x, &value, 4);
                }
            }
            continue;
        }
        if (p->version == ND2_LFB_RAW32) {
            unsigned size = nd2_lfb_size32(fmt);
            if (fmt == 5 && !layout) {
                memcpy(out, color, 4 * p->width);
                continue;
            }
            for (unsigned x = 0; x < p->width; ++x) {
                uint32_t c;
                memcpy(&c, color + 4*x, 4);
                uint32_t value = nd2_lfb_encode_argb(c, layout, fmt);
                if (size == 4) memcpy(out + 4*x, &value, 4);
                else {
                    uint16_t v = (uint16_t)value;
                    memcpy(out + 2*(x ^ swap), &v, 2);
                }
            }
            continue;
        }
        if ((fmt == (five ? 2 : 0) && !layout) || (fmt == 15 && !(layout & 12))) {
            memcpy(out, fmt == 15 ? z : color, 2 * p->width);
            continue;
        }
        for (unsigned x = 0; x < p->width; ++x) {
            uint16_t c;
            memcpy(&c, (fmt == 15 ? z : color) + 2*x, 2);
            if (fmt <= 2 || fmt == 15) {
                uint16_t v = fmt == 15 ? nd2_lfb_encode16(c, layout & 12, 0) :
                             five ? nd2_lfb_encode1555(c, layout, fmt) : nd2_lfb_encode16(c, layout, fmt);
                memcpy(out + 2*(x ^ swap), &v, 2);
            } else {
                uint32_t v;
                if (fmt >= 12) {
                    uint16_t depth;
                    memcpy(&depth, z + 2*x, 2);
                    v = five ? nd2_lfb_encode1555(c, layout & 3, fmt - 12) :
                               nd2_lfb_encode16(c, layout & 3, fmt - 12);
                    v |= (uint32_t)depth << 16;
                    v = nd2_lfb_shuffle32(v, layout);
                } else v = five ? nd2_lfb_encode1555(c, layout, fmt) : nd2_lfb_encode32(c, layout, fmt);
                memcpy(out + 4*x, &v, 4);
            }
        }
    }
    nd2_record_write(d, p->window, p->window + p->height * p->stride);
}

// Share the triangle stencil tests, including write masks and the
// distinction between a comparison reference and the Z to store.
#define RS8_DEPTH_CODE(...) __VA_ARGS__
#define DS_COMPARE(f, a, b) nd2_lfb_compare((f) - 1, (a), (b))
#include "voodoo2/stencil9.h"
#undef DS_COMPARE
#undef RS8_DEPTH_CODE

static unsigned nd2_lfb_pixel32(ND2 *d, unsigned color, unsigned z, uint32_t value)
{
    const ND2Lfb *p = &d->lfb;
    const ND2Lfb32 *a = &p->wide;
    ND2LfbSample s = nd2_lfb_decode32(p, value);
    if (p->chroma && (p->chroma == 1 ? s.rgb == p->key : nd2_rgb_in_range(s.rgb, p->key, p->chroma)))
        return ND2_LFB_REJECT_KEY;
    if (!nd2_lfb_compare(a->alpha_func, s.alpha, a->alpha_ref)) return ND2_LFB_REJECT_ALPHA;
    uint8_t *vram = (uint8_t *)d->pixels;
    if (p->mode || a->stencil || p->write_z) {
        uint32_t old;
        memcpy(&old, vram + z, 4);
        RS8Depth9 ds = {1, a->stencil ? a->st_func + 1u : 0, a->st_fail + 1u, a->st_zfail + 1u,
                        a->st_pass + 1u, a->st_ref, a->st_read, a->st_write};
        unsigned ref = p->mode >= 3 ? p->depth : s.z;
        // With Z testing disabled, stencil still has a pass operation
        // and the LFB depth write mask is independent of the comparison.
        RS8DepthResult result = rs8_test_ds_ref(ds, old, s.z, ref, p->mode ? p->compare + 1 : 8, p->write_z);
        if (result.value != old) {
            memcpy(vram + z, &result.value, 4);
            touched(d, z, z + 4);
        }
        if (!result.passed) return result.stencil_passed ? ND2_LFB_REJECT_Z : ND2_LFB_REJECT_STENCIL;
    }
    if (p->write_rgb) {
        uint32_t dest;
        memcpy(&dest, vram + color, 4);
        dest = nd2_lfb_blended32(p, s, dest);
        memcpy(vram + color, &dest, 4);
        touched(d, color, color + 4);
    }
    return ND2_LFB_PASS;
}

// LFB writes bypass pixelsIn. A stencil failure can update the stencil
// plane, but is neither a depth failure nor a colour output.
static inline void nd2_lfb_count(ND2 *d, unsigned result)
{
    if (d->counting_pixels)
        nd2_count_pixels(&d->stats, 0, result == ND2_LFB_REJECT_KEY, result == ND2_LFB_REJECT_Z,
                         result == ND2_LFB_REJECT_ALPHA, result == ND2_LFB_PASS);
}

// The display driver resolved the actual D24S8 attachment. A raw
// store never writes stencil, even when the low input byte changes.
static void nd2_lfb_raw_depth(ND2 *d, unsigned color, unsigned z, uint32_t value)
{
    const ND2Lfb *p = &d->lfb;
    uint8_t *vram = (uint8_t *)d->pixels;
    ND2LfbSample s = nd2_lfb_decode32(p, value);
    uint32_t old;
    memcpy(&old, vram + z, 4);
    if (p->write_rgb) {
        uint32_t c;
        memcpy(&c, vram + color, 4);
        if (nd2_lfb_pair_rgb_changed(c, value, p->layout, p->format)) {
            c = s.rgb | (s.alpha << 24);
            memcpy(vram + color, &c, 4);
            touched(d, color, color + 4);
        }
        if (!((old ^ value) & 0xffff0000u)) return;
    }
    uint32_t depth = (s.z << 8) | (old & 255);
    if (depth != old) {
        memcpy(vram + z, &depth, 4);
        touched(d, z, z + 4);
    }
}

static void nd2_lfb_store(ND2 *d, unsigned off, unsigned end)
{
    const ND2Lfb *p = &d->lfb;
    if (!nd2_lfb_overlap(p, off, end)) return;
    const bool raw32 = p->version == ND2_LFB_RAW32 || p->version == ND2_LFB_RAW_Z32;
    const bool wide = p->version == ND2_LFB_ARGB || p->version == ND2_LFB_WINDOW32 || raw32;
    const unsigned size = wide ? nd2_lfb_size32(p->format) : nd2_lfb_size(p->format);
    const unsigned exchange = size == 2 && (!!(p->layout & 4) != !!(p->layout & 8));
    unsigned stride = nd2_lfb_stride(p);
    unsigned row = off <= p->window ? 0 : (off - p->window) / stride;
    uint8_t *vram = (uint8_t *)d->pixels;
    for (; row < p->height; ++row) {
        unsigned base = p->window + row * stride;
        if (base >= end) break;
        unsigned y = p->origin ? p->height - row - 1 : row;
        if (y < p->top || y >= p->bottom) continue;
        unsigned z = p->z + y * p->z_pitch, color = p->color + y * p->pitch;
        unsigned start = off < base ? 0 : (off - base) / size;
        for (unsigned i = start; i < p->width && base + i * size < end; ++i) {
            unsigned x = i ^ exchange;
            if (x < p->left || x >= p->right) continue;
            uint32_t value;
            if (size == 2) {
                uint16_t half;
                memcpy(&half, vram + base + i*2, 2);
                value = p->layout & 4 ? __builtin_bswap16(half) : half;
            } else {
                memcpy(&value, vram + base + i*4, 4);
                if (p->layout & 4) value = __builtin_bswap32(value);
                if (p->layout & 8) value = (value >> 16) | (value << 16);
            }
            if (raw32) {
                if (p->version == ND2_LFB_RAW_Z32) nd2_lfb_raw_depth(d, color + x*4, z + x*4, value);
                else {
                    ND2LfbSample s = nd2_lfb_decode32(p, value);
                    uint32_t c = s.rgb | (s.alpha << 24);
                    unsigned at = color + x*4;
                    memcpy(vram + at, &c, 4);
                    touched(d, at, at + 4);
                }
                nd2_lfb_count(d, ND2_LFB_PASS);
                continue;
            }
            if (d->stipple.mode && p->version != ND2_LFB_RAW && p->version != ND2_LFB_RAW1555) {
                ND2Stipple *mask = &d->stipple;
                if (mask->mode == ND2_STIPPLE_TRACK) nd2_stipple_track(mask, 1);
                else if (!v2_stipple_pass(&mask->word, mask->mode == ND2_STIPPLE_ROTATE, x, y)) continue;
            }
            if (wide) {
                nd2_lfb_count(d, nd2_lfb_pixel32(d, color + x*4, z + x*4, value));
                continue;
            }
            ND2LfbSample s = nd2_lfb_decode(p, value);
            uint16_t stored = 0;
            if (p->mode) memcpy(&stored, vram + z + x*2, 2);
            unsigned result = nd2_lfb_test_pixel(p, s, stored);
            nd2_lfb_count(d, result);
            if (result != ND2_LFB_PASS) continue;
            if (p->write_rgb) {
                unsigned at = color + x*2;
                uint16_t dest;
                memcpy(&dest, vram + at, 2);
                // A depth-only edit in a 555 pair cannot represent
                // the sixth green bit. Retain it when colour is intact.
                unsigned fmt = p->format >= 12 ? p->format - 12 : p->format;
                // Likewise preserve A1 on a Z-only edit through 565/555.
                bool keep = p->version == ND2_LFB_RAW && (fmt == 1 || fmt == 2) &&
                            (uint16_t)value == nd2_lfb_encode16(dest, p->layout & 3, fmt);
                if (p->version == ND2_LFB_RAW1555 && p->format >= 12 && fmt < 2)
                    keep = (uint16_t)value == nd2_lfb_encode1555(dest, p->layout & 3, fmt);
                if (!keep)
                    dest = nd2_lfb_blended(p, s, dest, x, y, stored);
                memcpy(vram + at, &dest, 2);
                touched(d, at, at + 2);
                if (p->version == ND2_LFB_READ_RGB) {
                    if (p->layout & 1)
                        dest = (dest >> 11) | (dest & 0x07e0) | ((dest & 31) << 11);
                    nd2_lfb_publish(d, row, x, dest);
                }
            }
            if (p->write_z) {
                unsigned at = z + x*2;
                uint16_t depth = nd2_lfb_alpha(p) ?
                                 v2_h5_alpha(p->mode, s.alpha, stored, (p->dither >> 6) & 3) : (uint16_t)s.z;
                memcpy(vram + at, &depth, 2);
                touched(d, at, at + 2);
                if (p->version == ND2_LFB_READ_Z) nd2_lfb_publish(d, row, x, depth);
            }
        }
    }
}

static unsigned nd2_lfb_command(ND2 *d, unsigned op)
{
    if (!d->gpu || !nd2_paged(d->state.active)) return ND2_UNSUPPORTED;
    if (op == ND2_LFB_END) {
        d->lfb = (ND2Lfb){0};
        return ND2_OK;
    }
    ND2Lfb next;
    unsigned w, h;
    if (d->lfb.window || d->swap.request || d->overlay.format || !nd2_geometry(d, &w, &h) ||
        !nd2_request(d, &next, sizeof next) ||
        !nd2_lfb_active_valid(d, &d->state, d->scan_base, d->argb1555, &next)) return ND2_INVALID;
    nd2_sync(d);
    if (next.version == ND2_LFB_RAW || next.version == ND2_LFB_RAW1555 ||
        next.version == ND2_LFB_RAW32 || next.version == ND2_LFB_RAW_Z32) nd2_lfb_seed(d, &next);
    d->lfb = next;
    return ND2_OK;
}
