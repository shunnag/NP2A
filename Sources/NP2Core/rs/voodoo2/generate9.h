// Direct3D 9 automatic mip generation. Synchronous with copies and
// render-target changes. No cached guest addresses survive a submission.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "autogen9.h"
#include "float9.h"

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
    // A horizontal sum fits in 28 bits. The second axis can require
    // 34 bits for 10-bit components or 40 for 16-bit components.
    if (mask > 255)
        return (unsigned)(((uint64_t)p*(dy-v) + (uint64_t)q*v + dx*dy/2) / (dx*dy)) << shift;
    return ((p*(dy-v) + q*v + dx*dy/2) / (dx*dy)) << shift;
}

static unsigned rs8_linear_packed(unsigned a, unsigned b, unsigned c, unsigned d,
                                  unsigned format, unsigned u, unsigned v, unsigned dx, unsigned dy)
{
    unsigned result = 0;
    if (rs8_auto_16(format) && format != RS8_4444) {
        bool rgb = format == RS8_565;
        result = rs8_auto_component(a, b, c, d, 0, 31, u, v, dx, dy) |
                 rs8_auto_component(a, b, c, d, 5, rgb ? 63 : 31, u, v, dx, dy) |
                 rs8_auto_component(a, b, c, d, rgb ? 11 : 10, 31, u, v, dx, dy);
        if (!rgb) result |= rs8_auto_component(a, b, c, d, 15, 1, u, v, dx, dy);
    } else if (format == RS8_A8 || format == RS8_L8 || format == RS8_L16) {
        return rs8_auto_component(a, b, c, d, 0, format == RS8_L16 ? 65535 : 255, u, v, dx, dy);
    } else if (format == RS8_A8L8) {
        result = rs8_auto_component(a, b, c, d, 0, 255, u, v, dx, dy) |
                 rs8_auto_component(a, b, c, d, 8, 255, u, v, dx, dy);
    } else if (format == RS8_R332 || format == RS8_A8332) {
        result = rs8_auto_component(a, b, c, d, 0, 3, u, v, dx, dy) |
                 rs8_auto_component(a, b, c, d, 2, 7, u, v, dx, dy) |
                 rs8_auto_component(a, b, c, d, 5, 7, u, v, dx, dy);
        if (format == RS8_A8332)
            result |= rs8_auto_component(a, b, c, d, 8, 255, u, v, dx, dy);
    } else { // A4L4, A4R4G4B4 or X4R4G4B4
        unsigned bits = format == RS8_A4L4 ? 8 : 16;
        for (unsigned shift = 0; shift < bits; shift += 4)
            result |= rs8_auto_component(a, b, c, d, shift, 15, u, v, dx, dy);
    }
    return result;
}

static inline unsigned rs8_mip_read(const uint8_t *row, unsigned x, unsigned step)
{
    return step == 1 ? row[x] : ((const uint16_t *)row)[x];
}

static inline void rs8_mip_write(uint8_t *row, unsigned x, unsigned step, unsigned value)
{
    if (step == 1) row[x] = (uint8_t)value;
    else ((uint16_t *)row)[x] = (uint16_t)value;
}

// At an exact 2:1 reduction, add alternating fields in parallel.
// Each gap leaves at least two carry bits for a sum of four. The
// lowest bit in each field provides the half-unit rounding bias.
static inline unsigned rs8_mip_mask(unsigned format)
{
    switch (format) {
    case RS8_565: return 0xf81f;
    case RS8_X1555: case RS8_1555: return 0x7c1f;
    case RS8_A4L4: case RS8_4444: case RS8_X4444: return 0x0f0f;
    case RS8_R332: case RS8_A8332: return 0xe3;
    case RS8_A8L8: return 0xff;
    default: return 0xffff; // L8, A8 and L16
    }
}

static inline unsigned rs8_mip_half(unsigned a, unsigned b, unsigned c, unsigned d, unsigned mask)
{
    unsigned round = 2*(mask & ~(mask << 1));
    unsigned sum = (a & mask) + (b & mask) + (c & mask) + (d & mask);
    return ((sum + round) >> 2) & mask;
}

// Pitches and offsets are in bytes. Only the texel access depends
// on the width, so odd dimensions follow the same sampling grid.
static inline void rs8_downsample_packed(uint8_t *ram, const RS8Image *s, unsigned filter, unsigned step)
{
    unsigned w = s->width, h = s->height;
    unsigned first = rs8_mip_mask(s->format) & (step == 1 ? 255u : 65535u);
    unsigned second = first ^ (step == 1 ? 255u : 65535u);
    for (unsigned j = 1; j < s->levels; ++j) {
        const uint8_t *src = ram + rs8_offset_at(s, j-1);
        uint8_t *dst = ram + rs8_offset_at(s, j);
        unsigned pitch = rs8_pitch_at(s, j-1);
        unsigned nx = w > 1 ? w/2 : 1, ny = h > 1 ? h/2 : 1;
        for (unsigned y = 0; y < ny; ++y) {
            unsigned cy = (2*y + 1)*h;
            if (filter == 1) {
                const uint8_t *row = src + (cy/(2*ny))*pitch;
                for (unsigned x = 0; x < nx; ++x)
                    rs8_mip_write(dst, x, step, rs8_mip_read(row, ((2*x+1)*w)/(2*nx), step));
            } else if (2*nx == w && 2*ny == h) {
                const uint8_t *row = src + 2*y*pitch;
                for (unsigned x = 0; x < nx; ++x) {
                    unsigned a = rs8_mip_read(row, 2*x, step), b = rs8_mip_read(row, 2*x+1, step);
                    unsigned c = rs8_mip_read(row+pitch, 2*x, step), d = rs8_mip_read(row+pitch, 2*x+1, step);
                    rs8_mip_write(dst, x, step, rs8_mip_half(a,b,c,d,first) | rs8_mip_half(a,b,c,d,second));
                }
            } else {
                unsigned sy = cy - ny;
                const uint8_t *top = src + (sy / (2*ny))*pitch;
                const uint8_t *bottom = sy % (2*ny) ? top + pitch : top;
                for (unsigned x = 0; x < nx; ++x) {
                    unsigned sx = (2*x+1)*w - nx, i = sx / (2*nx), u = sx % (2*nx), right = i + !!u;
                    unsigned value = rs8_linear_packed(rs8_mip_read(top, i, step), rs8_mip_read(top, right, step),
                        rs8_mip_read(bottom, i, step), rs8_mip_read(bottom, right, step),
                        s->format, u, sy % (2*ny), 2*nx, 2*ny);
                    rs8_mip_write(dst, x, step, value);
                }
            }
            dst += rs8_pitch_at(s, j);
        }
        w = nx;
        h = ny;
    }
}

// G16R16 and A16B16G16R16 use one or two pairs of halfwords. Both
// A2 formats have the same field sizes. Work in memory order so the
// channels, including the two alpha bits, never pass through 8-bit RGB.
static inline uint32_t rs8_mip_wide_half(unsigned a, unsigned b, unsigned c, unsigned d, unsigned bits)
{
    // Shift the second set down first so the sum of four fits in a word.
    unsigned even = bits == 10 ? 0x3ff003ffu : 0xffffu;
    unsigned odd = bits == 10 ? 0x003003ffu : 0xffffu;
    return rs8_mip_half(a,b,c,d,even) |
           (rs8_mip_half(a >> bits,b >> bits,c >> bits,d >> bits,odd) << bits);
}

static inline uint32_t rs8_mip_wide_linear(unsigned a, unsigned b, unsigned c, unsigned d,
                                            unsigned bits, unsigned u, unsigned v, unsigned dx, unsigned dy)
{
    if (bits == 16)
        return rs8_auto_component(a,b,c,d,0,65535,u,v,dx,dy) |
               rs8_auto_component(a,b,c,d,16,65535,u,v,dx,dy);
    return rs8_auto_component(a,b,c,d,0,1023,u,v,dx,dy) |
           rs8_auto_component(a,b,c,d,10,1023,u,v,dx,dy) |
           rs8_auto_component(a,b,c,d,20,1023,u,v,dx,dy) |
           rs8_auto_component(a,b,c,d,30,3,u,v,dx,dy);
}

static inline void rs8_downsample_unorm(uint32_t *ram, const RS8Image *s, unsigned filter,
                                        unsigned bits, unsigned words)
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
                for (unsigned x = 0; x < nx; ++x) {
                    unsigned i = ((2*x+1)*w) / (2*nx);
                    for (unsigned k = 0; k < words; ++k) dst[x*words+k] = row[i*words+k];
                }
            } else if (2*nx == w && 2*ny == h) {
                const uint32_t *row = src + 2*y*pitch;
                for (unsigned x = 0; x < nx; ++x)
                    for (unsigned k = 0; k < words; ++k) {
                        const uint32_t *p = row + 2*x*words + k;
                        dst[x*words+k] = rs8_mip_wide_half(p[0], p[words], p[pitch], p[pitch+words], bits);
                    }
            } else {
                unsigned sy = cy - ny;
                const uint32_t *a = src + (sy / (2*ny)) * pitch;
                const uint32_t *b = sy % (2*ny) ? a + pitch : a;
                for (unsigned x = 0; x < nx; ++x) {
                    unsigned sx = (2*x+1)*w - nx;
                    unsigned i = sx / (2*nx), u = sx % (2*nx), right = i + !!u;
                    for (unsigned k = 0; k < words; ++k)
                        dst[x*words+k] = rs8_mip_wide_linear(a[i*words+k], a[right*words+k],
                            b[i*words+k], b[right*words+k], bits, u, sy % (2*ny), 2*nx, 2*ny);
                }
            }
            dst += rs8_pitch_at(s, j) / 4;
        }
        w = nx;
        h = ny;
    }
}

// Use double for the weighted sum. Adding four finite R32F values can
// overflow a float even when their average is representable.
static inline void rs8_mip_store_float(uint8_t *dst, unsigned size, double value)
{
    float f = (float)value;
    if (size == 4) {
        memcpy(dst, &f, sizeof f);
        return;
    }
    // Avoid double rounding when the first conversion landed exactly
    // halfway between two binary16 values. Preserve the side of the
    // midpoint using an odd low bit before rounding to nearest-even.
    uint32_t bits;
    memcpy(&bits, &f, sizeof bits);
    if (!(bits & 1) && (bits & 0x7f800000u) != 0x7f800000u && f != value)
        bits += (value > f) == !(bits >> 31) ? 1 : -1;
    uint16_t half = rs8_pack_half(bits);
    memcpy(dst, &half, sizeof half);
}

// Sign-extend each field before interpolation. The two lowest SNORM
// codes both mean -1, whereas luminance, alpha and the unused X byte
// remain unsigned. CxV8U8 reconstructs Z later, at texture lookup.
static inline int rs8_mip_field(uint64_t texel, unsigned mask, unsigned sign)
{
    int value = (int)(((unsigned)texel & mask) ^ sign) - (int)sign;
    return sign && value == -(int)sign ? value + 1 : value;
}

static inline void rs8_mip_vector(uint8_t *out, const uint8_t *p, unsigned pitch, unsigned step,
                                  unsigned format, unsigned u, unsigned v, unsigned dx, unsigned dy)
{
    uint64_t a = 0, b = 0, c = 0, d = 0, word = 0;
    unsigned right = u ? step : 0, below = v ? pitch : 0;
    memcpy(&a, p, step);
    memcpy(&b, p + right, step);
    memcpy(&c, p + below, step);
    memcpy(&d, p + below + right, step);
    unsigned bits = format == RS8_L6V5U5 ? 5 : format == RS8_A2W10V10U10 ? 10 :
                    format == RS8_V16U16 || format == RS8_Q16W16V16U16 ? 16 : 8;
    unsigned channels = format == RS8_Q8W8V8U8 || format == RS8_Q16W16V16U16 ? 4 :
                        format == RS8_A2W10V10U10 ? 3 : 2;
    unsigned extra = format == RS8_L6V5U5 ? 6 : format == RS8_A2W10V10U10 ? 2 : 8;
    int64_t w = dx, h = dy, area = w*h;
    for (unsigned shift = 0; shift < 8*step; ) {
        unsigned width = shift < bits*channels ? bits : extra;
        unsigned mask = (1u << width) - 1, sign = shift < bits*channels ? 1u << (width-1) : 0;
        int64_t top = rs8_mip_field(a >> shift, mask, sign) * (w-u) +
                      rs8_mip_field(b >> shift, mask, sign) * (int64_t)u;
        int64_t bottom = rs8_mip_field(c >> shift, mask, sign) * (w-u) +
                         rs8_mip_field(d >> shift, mask, sign) * (int64_t)u;
        int64_t sum = top * (h-v) + bottom * v;
        // Round once, taking half units away from zero on both sides.
        int64_t value = (sum + (sum < 0 ? -area/2 : area/2)) / area;
        word |= ((uint64_t)value & mask) << shift;
        shift += width;
    }
    memcpy(out, &word, step);
}

// A nonzero size is the floating-point channel width in bytes. Signed
// vectors use packed integer fields and share the same sampling grid.
static inline void rs8_downsample_vector(uint8_t *ram, const RS8Image *s, unsigned filter,
                                         unsigned size)
{
    unsigned w = s->width, h = s->height, step = rs8_pixel_bytes(s->format);
    for (unsigned j = 1; j < s->levels; ++j) {
        const uint8_t *src = ram + rs8_offset_at(s, j-1);
        uint8_t *dst = ram + rs8_offset_at(s, j);
        unsigned pitch = rs8_pitch_at(s, j-1);
        unsigned nx = w > 1 ? w/2 : 1, ny = h > 1 ? h/2 : 1;
        unsigned dx = 2*nx, dy = 2*ny;
        for (unsigned y = 0; y < ny; ++y) {
            unsigned cy = (2*y+1)*h;
            if (filter == 1) {
                // Preserve all bits, including NaN payloads and the -1 aliases.
                const uint8_t *row = src + cy/dy*pitch;
                for (unsigned x = 0; x < nx; ++x)
                    memcpy(dst + x*step, row + ((2*x+1)*w/dx)*step, step);
            } else if (!size) {
                const uint8_t *row = src + (cy-ny)/dy*pitch;
                for (unsigned x = 0; x < nx; ++x) {
                    unsigned sx = (2*x+1)*w - nx;
                    if (dx == w && dy == h)
                        rs8_mip_vector(dst+x*step, row+2*x*step, pitch, step, s->format, 1, 1, 2, 2);
                    else
                        rs8_mip_vector(dst+x*step, row+(sx/dx)*step, pitch, step, s->format,
                                       sx % dx, (cy-ny) % dy, dx, dy);
                }
            } else if (dx == w && dy == h) {
                const uint8_t *row = src + 2*y*pitch;
                for (unsigned x = 0; x < nx; ++x)
                    for (unsigned k = 0; k < step; k += size) {
                        const uint8_t *p = row + 2*x*step + k;
                        double a = rs8_read_channel(p, size), b = rs8_read_channel(p+step, size);
                        double c = rs8_read_channel(p+pitch, size), d = rs8_read_channel(p+pitch+step, size);
                        rs8_mip_store_float(dst+x*step+k, size, ((a+b)+(c+d)) * .25);
                    }
            } else {
                unsigned v = (cy-ny) % dy;
                const uint8_t *row = src + ((cy-ny)/dy)*pitch;
                for (unsigned x = 0; x < nx; ++x) {
                    unsigned sx = (2*x+1)*w - nx, u = sx % dx;
                    const uint8_t *p = row + (sx/dx)*step;
                    if (!u && !v) {
                        memcpy(dst+x*step, p, step);
                        continue;
                    }
                    // Exclude zero-weight neighbours, even for a 1-pixel
                    // edge. Reading infinity and multiplying by 0 yields NaN.
                    for (unsigned k = 0; k < step; k += size) {
                        double a = rs8_read_channel(p+k, size) * (double)(dx-u);
                        if (u) a += rs8_read_channel(p+k+step, size) * (double)u;
                        double sum = a * (dy-v);
                        if (v) {
                            double b = rs8_read_channel(p+k+pitch, size) * (double)(dx-u);
                            if (u) b += rs8_read_channel(p+k+pitch+step, size) * (double)u;
                            sum += b * v;
                        }
                        rs8_mip_store_float(dst+x*step+k, size, sum / (dx*dy));
                    }
                }
            }
            dst += rs8_pitch_at(s, j);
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
    unsigned version = rs8_auto_version(q->format);
    if (!version || q->version != version || q->size != sizeof *q || q->filter < 1 || q->filter > 3 ||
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
        unsigned step = rs8_pixel_bytes(q.format);
        if (rs8_float_bytes(q.format))
            rs8_downsample_vector((uint8_t *)d->pixels, images + j, q.filter, q.format < RS8_R32F ? 2 : 4);
        else if (rs8_auto_signed(q.format))
            rs8_downsample_vector((uint8_t *)d->pixels, images + j, q.filter, 0);
        else if (step == 1) rs8_downsample_packed((uint8_t *)d->pixels, images + j, q.filter, 1);
        else if (step == 2) rs8_downsample_packed((uint8_t *)d->pixels, images + j, q.filter, 2);
        else if (q.format == RS8_ABGR16) rs8_downsample_unorm(d->pixels, images + j, q.filter, 16, 2);
        else if (q.format == RS8_G16R16) rs8_downsample_unorm(d->pixels, images + j, q.filter, 16, 1);
        else if (rs8_unorm_target(q.format)) rs8_downsample_unorm(d->pixels, images + j, q.filter, 10, 1);
        else rs8_downsample9(d->pixels, images + j, q.filter);
        // Include the final level in snapshots. The last narrow texel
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
