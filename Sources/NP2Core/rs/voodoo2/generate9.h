// Direct3D 9 automatic mip generation. Synchronous with copies and
// render-target changes. No cached guest addresses survive a submission.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "autogen9.h"

static inline uint32_t rs8_avg4(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    const uint32_t mask = 0x00ff00ffu;
    uint32_t lo = (a & mask) + (b & mask) + (c & mask) + (d & mask) + 0x20002;
    uint32_t hi = ((a >> 8) & mask) + ((b >> 8) & mask) + ((c >> 8) & mask) + ((d >> 8) & mask) + 0x20002;
    return ((lo >> 2) & mask) | (((hi >> 2) & mask) << 8);
}

// Pixel centres on an odd-sized source need unequal weights. Keep the
// exact ratios through both axes and round once per output channel.
// Each denominator is at most 4096. Even the final rounding bias
// fits in an unsigned word for 8-bit channels.
_Static_assert(255ull * RS8_TEXTURE_MAX * RS8_TEXTURE_MAX +
               (RS8_TEXTURE_MAX * RS8_TEXTURE_MAX) / 2 <= UINT32_MAX, "mip weights");
static uint32_t rs8_auto_linear(const uint32_t *a, const uint32_t *b,
                                unsigned x, unsigned y, unsigned dx, unsigned dy)
{
    unsigned index = x / dx, u = x % dx, v = y % dy;
    uint32_t result = 0;
    for (unsigned i = 0; i < 32; i += 8) {
        unsigned p = ((a[index] >> i) & 255) * (dx-u) + ((a[index + !!u] >> i) & 255) * u;
        unsigned q = ((b[index] >> i) & 255) * (dx-u) + ((b[index + !!u] >> i) & 255) * u;
        unsigned value = (p * (dy-v) + q * v + dx*dy/2) / (dx*dy);
        result |= value << i;
    }
    return result;
}

// Average native channel values, including a one-bit alpha. Expanding
// to 8 bits before rounding changes colours at half-way points.
static inline unsigned rs8_auto_component(unsigned a, unsigned b, unsigned c, unsigned d,
                                           unsigned shift, unsigned mask, unsigned u,
                                           unsigned v, unsigned dx, unsigned dy)
{
    unsigned p = ((a >> shift) & mask) * (dx-u) + ((b >> shift) & mask) * u;
    unsigned q = ((c >> shift) & mask) * (dx-u) + ((d >> shift) & mask) * u;
    return ((p*(dy-v) + q*v + dx*dy/2) / (dx*dy)) << shift;
}

static uint16_t rs8_linear16(const uint16_t *top, const uint16_t *bottom, unsigned format,
                              unsigned x, unsigned y, unsigned dx, unsigned dy)
{
    unsigned i = x / dx, u = x % dx, v = y % dy;
    unsigned a = top[i], b = top[i + !!u], c = bottom[i], d = bottom[i + !!u];
    unsigned result = 0;
    if (format == RS8_4444) {
        for (unsigned shift = 0; shift < 16; shift += 4)
            result |= rs8_auto_component(a, b, c, d, shift, 15, u, v, dx, dy);
    } else {
        bool rgb = format == RS8_565;
        result = rs8_auto_component(a, b, c, d, 0, 31, u, v, dx, dy) |
                 rs8_auto_component(a, b, c, d, 5, rgb ? 63 : 31, u, v, dx, dy) |
                 rs8_auto_component(a, b, c, d, rgb ? 11 : 10, 31, u, v, dx, dy);
        if (!rgb) result |= rs8_auto_component(a, b, c, d, 15, 1, u, v, dx, dy);
    }
    return (uint16_t)result;
}

static void rs8_downsample16(uint16_t *ram, const RS8Image *s, unsigned filter)
{
    unsigned w = s->width, h = s->height;
    for (unsigned j = 1; j < s->levels; ++j) {
        const uint16_t *src = ram + rs8_offset_at(s, j-1)/2;
        uint16_t *dst = ram + rs8_offset_at(s, j)/2;
        unsigned pitch = rs8_pitch_at(s, j-1)/2;
        unsigned nx = w > 1 ? w/2 : 1, ny = h > 1 ? h/2 : 1;
        for (unsigned y = 0; y < ny; ++y) {
            unsigned cy = (2*y + 1)*h;
            if (filter == 1) {
                const uint16_t *row = src + (cy / (2*ny))*pitch;
                for (unsigned x = 0; x < nx; ++x)
                    dst[x] = row[((2*x+1)*w) / (2*nx)];
            } else {
                unsigned sy = cy - ny;
                const uint16_t *top = src + (sy / (2*ny))*pitch;
                const uint16_t *bottom = sy % (2*ny) ? top + pitch : top;
                for (unsigned x = 0; x < nx; ++x)
                    dst[x] = rs8_linear16(top, bottom, s->format, (2*x+1)*w - nx, sy, 2*nx, 2*ny);
            }
            dst += rs8_pitch_at(s, j)/2;
        }
        w = nx;
        h = ny;
    }
}

static void rs8_downsample9(uint32_t *ram, const RS8Image *s, unsigned filter)
{
    unsigned w = s->width, h = s->height;
    for (unsigned j = 1; j < s->levels; ++j) {
        const uint32_t *src = ram + rs8_offset_at(s, j-1) / 4;
        uint32_t *dst = ram + rs8_offset_at(s, j) / 4;
        unsigned pitch = rs8_pitch_at(s, j-1) / 4;
        unsigned nx = w > 1 ? w/2 : 1, ny = h > 1 ? h/2 : 1;
        for (unsigned y = 0; y < ny; ++y) {
            unsigned cy = (2*y + 1) * h;
            if (filter == 1) {
                const uint32_t *row = src + (cy / (2*ny)) * pitch;
                for (unsigned x = 0; x < nx; ++x)
                    dst[x] = row[((2*x+1)*w) / (2*nx)];
            } else if (2*nx == w && 2*ny == h) {
                const uint32_t *row = src + 2*y*pitch;
                for (unsigned x = 0; x < nx; ++x)
                    dst[x] = rs8_avg4(row[2*x], row[2*x+1], row[pitch+2*x], row[pitch+2*x+1]);
            } else {
                unsigned sy = cy - ny;
                const uint32_t *a = src + (sy / (2*ny)) * pitch;
                const uint32_t *b = sy % (2*ny) ? a + pitch : a;
                for (unsigned x = 0; x < nx; ++x)
                    dst[x] = rs8_auto_linear(a, b, (2*x+1)*w - nx, sy, 2*nx, 2*ny);
            }
            dst += rs8_pitch_at(s, j) / 4;
        }
        w = nx;
        h = ny;
    }
}

static bool rs8_auto_images(RS8Image *images, const RS8AutoMip *q, unsigned scan, unsigned visible,
                            unsigned limit)
{
    unsigned version = rs8_auto_16(q->format) ? RS8_AUTOGEN_PACKED : RS8_AUTOGEN_VERSION;
    if (q->version != version || q->size != sizeof *q ||
        (!rs8_auto_format(q->format) && !rs8_auto_16(q->format)) || q->filter < 1 || q->filter > 3 ||
        (q->count != 1 && !(q->count == 6 && q->height == q->width && rs8_extent(q->width))))
        return false;
    // Validate every face, including the last byte of every implicit
    // level, before any write. The destination can't alias scanout.
    unsigned end[6];
    for (unsigned j = 0; j < q->count; ++j) {
        unsigned base = q->face[j].base;
        RS8Image *s = images + j;
        *s = (RS8Image){.width=q->width, .height=q->height, .format=q->format};
        if (base < XPDM_HEAP || !rs8_append_level(s, base, q->face[j].pitch)) return false;
        unsigned bytes = rs8_mip_storage(s, limit);
        if (!bytes) return false;
        end[j] = base + bytes;
        if (base < scan + visible && scan < end[j]) return false;
        for (unsigned k = 0; k < j; ++k)
            if (base < end[k] && q->face[k].base < end[j]) return false;
    }
    return true;
}

static unsigned rs8_autogen9(ND2 *d)
{
    RS8AutoMip q;
    RS8Image images[6];
    unsigned w, h;
    if (!d->gpu) return ND2_UNSUPPORTED;
    if (!nd2_geometry(d, &w, &h) || !nd2_request(d, &q, sizeof q) ||
        !rs8_auto_images(images, &q, d->scan_base, w*h*(d->state.active == ND2_RGB565 ? 2 : 4),
                         nd2_texture_end(d)))
        return ND2_INVALID;
    d->texture_epoch = 0;
    for (unsigned j = 0; j < q.count; ++j) {
        if (rs8_auto_16(q.format)) rs8_downsample16((uint16_t *)d->pixels, images + j, q.filter);
        else rs8_downsample9(d->pixels, images + j, q.filter);
        // Include the final level in snapshots. The last 16-bit texel
        // may have a padded row or be the only pixel in the surface.
        unsigned last = images[j].levels - 1;
        unsigned end = rs8_offset_at(images + j, last) + rs8_level_bytes(images + j, last);
        unsigned start = rs8_offset_at(images + j, 0);
        if (end > ND2_SIZE) {
            nd2_mark_vram(d, start < ND2_SIZE ? ND2_SIZE : start, end);
            if (start >= ND2_SIZE) continue;
            end = ND2_SIZE;
        }
        if (end > d->written) d->written = end;
    }
    return ND2_OK;
}
