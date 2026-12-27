// Apply guest writes in bus order. A write of the same value twice
// still executes both blend operations. The staging texture is an
// ordinary Direct3D allocation again as soon as the client unlocks.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "nd2_lfb_math.h"

static inline bool nd2_lfb_overlap(const ND2Lfb *p, unsigned off, unsigned end)
{
    return end > p->window && off < p->window + p->stride * p->height;
}

static void nd2_lfb_store(ND2 *d, unsigned off, unsigned end)
{
    const ND2Lfb *p = &d->lfb;
    if (!nd2_lfb_overlap(p, off, end)) return;
    const unsigned size = nd2_lfb_size(p->format);
    const unsigned exchange = size == 2 && (!!(p->layout & 4) != !!(p->layout & 8));
    unsigned row = off <= p->window ? 0 : (off - p->window) / p->stride;
    uint8_t *vram = (uint8_t *)d->pixels;
    for (; row < p->height; ++row) {
        unsigned base = p->window + row * p->stride;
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
            ND2LfbSample s = nd2_lfb_decode(p, value);
            uint16_t stored = 0;
            if (p->mode) memcpy(&stored, vram + z + x*2, 2);
            if (!nd2_lfb_pass(p, s, stored)) continue;
            if (p->write_rgb) {
                unsigned at = color + x*2;
                uint16_t dest;
                memcpy(&dest, vram + at, 2);
                dest = nd2_lfb_blended(p, s, dest, x, y);
                memcpy(vram + at, &dest, 2);
                touched(d, at, at + 2);
            }
            if (p->write_z) {
                unsigned at = z + x*2;
                uint16_t depth = (uint16_t)s.z;
                memcpy(vram + at, &depth, 2);
                touched(d, at, at + 2);
            }
        }
    }
}

static unsigned nd2_lfb_command(ND2 *d, unsigned op)
{
    if (!d->gpu || d->state.active != ND2_RGB565) return ND2_UNSUPPORTED;
    if (op == ND2_LFB_END) {
        d->lfb = (ND2Lfb){0};
        return ND2_OK;
    }
    ND2Lfb next;
    unsigned w, h;
    if (d->lfb.window || d->swap.request || !nd2_geometry(d, &w, &h) ||
        !nd2_request(d, &next, sizeof next) ||
        !nd2_lfb_valid(&next, w, h, d->scan_base)) return ND2_INVALID;
    nd2_sync(d);
    d->lfb = next;
    return ND2_OK;
}
