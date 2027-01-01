// Integrated multisample transfers. Keep individual samples through
// EndScene, target switches and partial clears. Store the resolved
// colour separately so a flip or blit never exposes a sample plane.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "profile8.h"

static void rs8_resolve_row(void *dst, const void *src, unsigned width, unsigned bytes, unsigned n)
{
    // Dividing a packed sum by nine would leak the high channel's
    // remainder into the low channel. Divide each component separately.
    if (n == 9) {
        // Legacy resolves truncate 8-bit RGB after summing all nine taps.
        // Keep nearest rounding for alpha, RGB565 and the standard profile.
        const unsigned bias = rs8_legacy_profile && bytes == 4 ? 0 : 4;
        for (unsigned x = 0; x < width; ++x) {
            unsigned r = bias, g = bias, b = bias, a = 4;
            if (bytes == 4) {
                const uint32_t *p = src;
                for (unsigned i = 0; i < 9; ++i) {
                    unsigned pixel = p[x + i * (ND2_GPU_BYTES / 4)];
                    r += (pixel >> 16) & 255;
                    g += (pixel >> 8) & 255;
                    b += pixel & 255;
                    a += pixel >> 24;
                }
                ((uint32_t *)dst)[x] = (a/9 << 24) | (r/9 << 16) | (g/9 << 8) | (b/9);
            } else {
                const uint16_t *p = src;
                for (unsigned i = 0; i < 9; ++i) {
                    unsigned pixel = p[x + i * (ND2_GPU_BYTES / 2)];
                    r += pixel >> 11;
                    g += (pixel >> 5) & 63;
                    b += pixel & 31;
                }
                ((uint16_t *)dst)[x] = (uint16_t)((r/9 << 11) | (g/9 << 5) | (b/9));
            }
        }
        return;
    }
    // For 2x and 4x the sum of non-adjacent channels fits together
    // with the rounding bias, including packed RGB565.
    unsigned shift = n == 2 ? 1 : 2;
    if (bytes == 4) {
        const uint32_t *p = src;
        uint32_t *out = dst;
        const unsigned mask = 0x00ff00ffu, step = ND2_GPU_BYTES / 4;
        for (unsigned x = 0; x < width; ++x) {
            unsigned rb = (n / 2) * 0x10001u, ga = rb;
            for (unsigned i = 0; i < n; ++i) {
                unsigned pixel = p[x + i * step];
                rb += pixel & mask;
                ga += (pixel >> 8) & mask;
            }
            out[x] = ((rb >> shift) & mask) | (((ga >> shift) & mask) << 8);
        }
    } else {
        const uint16_t *p = src;
        uint16_t *out = dst;
        const unsigned step = ND2_GPU_BYTES / 2;
        for (unsigned x = 0; x < width; ++x) {
            unsigned rb = (n / 2) * 0x801u, g = (n / 2) * 0x20u;
            for (unsigned i = 0; i < n; ++i) {
                unsigned pixel = p[x + i * step];
                rb += pixel & 0xf81fu;
                g += pixel & 0x07e0u;
            }
            out[x] = (uint16_t)(((rb >> shift) & 0xf81fu) | ((g >> shift) & 0x07e0u));
        }
    }
}

#ifdef RS8_DEFER
static bool rs8_may_defer_samples(const ND2 *, uint32_t);
static void rs8_defer_samples(ND2 *, XpdmSamples, unsigned);
#endif

// A Glide 3 display chain remains lockable. Each pair of H5 samples
// has private backing at the same byte offsets as the guest page.
// A page flip rotates colour addresses but leaves the auxiliary address
// in place. Keep their restore decisions independent.
static inline uint16_t rs8_pair16(unsigned a, unsigned b, bool five)
{
    // Clear the bottom bit in each field of the difference before
    // shifting. Each component rounds up, including the one-bit alpha.
    return (uint16_t)((a | b) - (((a ^ b) & (five ? 0x7bdeu : 0xf7deu)) >> 1));
}

static inline uint32_t rs8_pair32(uint32_t a, uint32_t b)
{
    return (a | b) - (((a ^ b) & 0xfefefefeu) >> 1);
}

// Resolve all four samples at once. Averaging two rounded pairs
// can be one level too bright, especially for the one-bit alpha.
static inline unsigned rs8_average4(unsigned a, unsigned b, unsigned c, unsigned d,
                                    unsigned mask, unsigned units)
{
    return (((a & mask) + (b & mask) + (c & mask) + (d & mask) + 2 * units) >> 2) & mask;
}

static inline uint16_t rs8_quad16(unsigned a, unsigned b, unsigned c, unsigned d, bool five)
{
    unsigned rb = rs8_average4(a, b, c, d, five ? 0x7c1fu : 0xf81fu, five ? 0x401u : 0x801u);
    unsigned ga = rs8_average4(a, b, c, d, five ? 0x83e0u : 0x7e0u, five ? 0x8020u : 0x20u);
    return (uint16_t)(rb | ga);
}

static inline uint32_t rs8_quad32(unsigned a, unsigned b, unsigned c, unsigned d)
{
    unsigned rb = rs8_average4(a, b, c, d, 0xff00ffu, 0x10001u);
    unsigned ga = rs8_average4(a >> 8, b >> 8, c >> 8, d >> 8, 0xff00ffu, 0x10001u);
    return rb | (ga << 8);
}

// Guest reads see the first D24S8 sample. An LFB write to Z must
// retain each sample's stencil, and vice versa.
static inline uint32_t rs8_reload_zs(uint32_t pixel, uint32_t first, uint32_t second)
{
    uint32_t changed = pixel ^ first;
    uint32_t mask = (changed & 0xffffff00u ? 0xffffff00u : 0) | (changed & 255 ? 255u : 0);
    return (pixel & mask) | (second & ~mask);
}

// Sum all eight H5 values before rounding, including one-bit alpha.
// Even at eight samples the sums of the two lanes cannot overlap.
static inline unsigned rs8_eight_color(void *const saved[8], unsigned x, bool wide, bool five)
{
    if (wide) {
        unsigned rb = 4 * 0x10001u, ga = rb;
        for (unsigned i = 0; i < 8; ++i) {
            unsigned p = ((const uint32_t *)saved[i])[x];
            rb += p & 0xff00ffu;
            ga += (p >> 8) & 0xff00ffu;
        }
        return ((rb >> 3) & 0xff00ffu) | (((ga >> 3) & 0xff00ffu) << 8);
    }
    unsigned rb = 4 * (five ? 0x401u : 0x801u), ga = 4 * (five ? 0x8020u : 0x20u);
    unsigned rb_mask = five ? 0x7c1fu : 0xf81fu, ga_mask = five ? 0x83e0u : 0x7e0u;
    for (unsigned i = 0; i < 8; ++i) {
        unsigned p = ((const uint16_t *)saved[i])[x];
        rb += p & rb_mask;
        ga += p & ga_mask;
    }
    return ((rb >> 3) & rb_mask) | ((ga >> 3) & ga_mask);
}

static void rs8_exchange_glide(ND2 *d, const XpdmTarget *t, unsigned n, bool depth)
{
    unsigned base = depth ? t->depth : t->base;
    unsigned pitch = depth ? t->z_pitch : t->pitch;
    bool store = t->code == XPDM_STORE, wide = t->format == XPDM_XRGB;
    unsigned restore = depth ? XPDM_SS2_AUX : XPDM_SS2_COLOR;
    unsigned bytes = wide ? 4 : 2, length = t->width * bytes;
    uint8_t *samples = (uint8_t *)d->gpu;
    if (wide) samples += depth ? 0 : 4 * ND2_GPU_WORDS;
    else if (depth) samples += 2 * ND2_GPU_WORDS;
    for (unsigned y = 0; y < t->height; ++y) {
        unsigned at = base + y * pitch;
        void *row = (uint8_t *)d->pixels + at;
        uint8_t *plane = samples + y * ND2_GPU_PITCH * bytes;
        void *saved[8] = {d->banks9->data[0] + at, d->banks9->data[1] + at};
        if (n >= 4) {
            saved[2] = d->banks4->data[0] + at;
            saved[3] = d->banks4->data[1] + at;
            if (n == 8)
                for (unsigned i = 0; i < 4; ++i) saved[i+4] = d->banks8->data[i] + at;
        }
        if (store) {
            for (unsigned i = 0; i < n; ++i) memcpy(saved[i], plane + i * ND2_GPU_BYTES, length);
            if (depth) memcpy(row, plane, length);
            else if (n == 8) {
                for (unsigned x = 0; x < t->width; ++x) {
                    unsigned color = rs8_eight_color(saved, x, wide, d->argb1555);
                    if (wide) ((uint32_t *)row)[x] = color;
                    else ((uint16_t *)row)[x] = (uint16_t)color;
                }
            } else if (wide || !d->argb1555) rs8_resolve_row(row, plane, t->width, bytes, n);
            else {
                uint16_t *out = row, *src = (uint16_t *)plane;
                const unsigned step = ND2_GPU_BYTES / 2;
                for (unsigned x = 0; x < t->width; ++x)
                    out[x] = n == 2 ? rs8_pair16(src[x], src[x+step], true) :
                        rs8_quad16(src[x], src[x+step], src[x+2*step], src[x+3*step], true);
            }
        } else if (!(t->version & restore)) {
            for (unsigned i = 0; i < n; ++i) memcpy(plane + i * ND2_GPU_BYTES, row, length);
        } else if (n == 8) {
            for (unsigned x = 0; x < t->width; ++x) {
                unsigned pixel = wide ? ((const uint32_t *)row)[x] : ((const uint16_t *)row)[x];
                unsigned first = wide ? ((const uint32_t *)saved[0])[x] : ((const uint16_t *)saved[0])[x];
                bool keep = pixel == (depth ? first : rs8_eight_color(saved, x, wide, d->argb1555));
                for (unsigned i = 0; i < 8; ++i) {
                    uint8_t *dst = plane + i * ND2_GPU_BYTES;
                    if (wide) {
                        uint32_t value = ((const uint32_t *)saved[i])[x];
                        ((uint32_t *)dst)[x] = keep ? value : depth ? rs8_reload_zs(pixel, first, value) : pixel;
                    } else ((uint16_t *)dst)[x] = keep ? ((const uint16_t *)saved[i])[x] : (uint16_t)pixel;
                }
            }
        } else if (wide) {
            uint32_t *out = (uint32_t *)plane;
            const unsigned step = ND2_GPU_BYTES / 4;
            const uint32_t *in = row, *a = saved[0], *b = saved[1], *c = saved[2], *e = saved[3];
            for (unsigned x = 0; x < t->width; ++x) {
                uint32_t pixel = in[x];
                if (depth) {
                    out[x] = pixel;
                    out[x+step] = rs8_reload_zs(pixel, a[x], b[x]);
                    if (n == 4) {
                        out[x+2*step] = rs8_reload_zs(pixel, a[x], c[x]);
                        out[x+3*step] = rs8_reload_zs(pixel, a[x], e[x]);
                    }
                    continue;
                }
                bool keep = pixel == (n == 2 ? rs8_pair32(a[x], b[x]) :
                                               rs8_quad32(a[x], b[x], c[x], e[x]));
                out[x] = keep ? a[x] : pixel;
                out[x+step] = keep ? b[x] : pixel;
                if (n == 4) {
                    out[x+2*step] = keep ? c[x] : pixel;
                    out[x+3*step] = keep ? e[x] : pixel;
                }
            }
        } else {
            // A lock or a blit can change part of the visible surface
            // between scenes. Broadcast edits, retain untouched edges.
            uint16_t *out = (uint16_t *)plane;
            const unsigned step = ND2_GPU_BYTES / 2;
            const uint16_t *in = row, *a = saved[0], *b = saved[1], *c = saved[2], *e = saved[3];
            for (unsigned x = 0; x < t->width; ++x) {
                uint16_t pixel = in[x];
                bool keep = pixel == (depth ? a[x] : n == 2 ? rs8_pair16(a[x], b[x], d->argb1555) :
                                         rs8_quad16(a[x], b[x], c[x], e[x], d->argb1555));
                out[x] = keep ? a[x] : pixel;
                out[x+step] = keep ? b[x] : pixel;
                if (n == 4) {
                    out[x+2*step] = keep ? c[x] : pixel;
                    out[x+3*step] = keep ? e[x] : pixel;
                }
            }
        }
    }
    if (store) {
        nd2_mark_banks9(d->banks9, base, base + t->height * pitch);
        if (n >= 4) nd2_mark_banks9(d->banks4, base, base + t->height * pitch);
        if (n == 8) nd2_mark_pages(d->banks8->bits, base, base + t->height * pitch);
    }
}

// All addresses and strides have been checked as one transaction.
// A deferred page swap owns a copy of the packet, never a guest pointer.
static void rs8_transfer_samples(ND2 *d, XpdmSamples m, unsigned high)
{
    const XpdmTarget *t = &m.target;
    unsigned n = m.samples, bytes = t->format == XPDM_XRGB ? 4 : 2;
    bool packed = t->version == XPDM_VERSION_AA_D24S8;
    bool store = t->code == XPDM_STORE;
    uint8_t *ram = (uint8_t *)d->pixels;
    uint8_t *color = (uint8_t *)d->gpu + (bytes == 4 ? ND2_GPU_WORDS * 4 : 0);
    unsigned zbytes = packed ? 4 : 2;
    uint8_t *depth = packed ? (uint8_t *)rs8_packed_plane(d, bytes == 4, ND2_GPU_WORDS) :
                              (uint8_t *)(d->gpu + ND2_GPU_WORDS);
    unsigned planes = xpdm_sample_planes(n);
    uint8_t *rgb[9], *ds[9];
    for (unsigned i = 0; i < n; ++i) {
        unsigned j = i < planes ? i : i % 3;
        uint8_t *page = i < planes ? ram : d->banks9->data[i / 3 - 1];
        rgb[i] = page + m.color + j * t->height * t->pitch;
        ds[i] = page + t->depth + j * m.z_rows * t->z_pitch;
    }
    for (unsigned y = 0; y < t->height; ++y) {
        uint8_t *row = color + y * ND2_GPU_PITCH * bytes;
        uint8_t *z = depth + y * ND2_GPU_PITCH * zbytes;
        for (unsigned i = 0; i < n; ++i) {
            uint8_t *c = rgb[i] + y * t->pitch, *p = ds[i] + y * t->z_pitch;
            if (store) {
                memcpy(c, row + i * ND2_GPU_BYTES, t->width * bytes);
                if (t->depth) memcpy(p, z + i * ND2_GPU_BYTES, t->width * zbytes);
            } else {
                memcpy(row + i * ND2_GPU_BYTES, c, t->width * bytes);
                if (t->depth) memcpy(z + i * ND2_GPU_BYTES, p, t->width * zbytes);
            }
        }
        if (store) rs8_resolve_row(ram + t->base + y * t->pitch, row, t->width, bytes, n);
    }
    if (store) {
        if (n == 9) {
            nd2_mark_banks9(d->banks9, m.color, m.color + planes * t->height * t->pitch);
            if (t->depth) nd2_mark_banks9(d->banks9, t->depth, t->depth + planes * m.z_rows * t->z_pitch);
        }
        d->texture_epoch = 0;
        if (d->written < high) d->written = high;
    } else {
        d->gpu_samples = n;
        d->gpu_aa565 = t->format == RS8_565;
        d->gpu_layout = ND2_GPU_STANDARD;
        d->gpu_used = true;
    }
}

static unsigned rs8_exchange_samples(ND2 *d, unsigned op, const XpdmTarget *t, unsigned w, unsigned h)
{
    XpdmSamples m;
    bool defer = false;
#ifdef RS8_DEFER
    defer = rs8_may_defer_samples(d, op);
#endif
    if (!nd2_paged(d->state.active) || (d->fence && !defer) || d->swap.request || d->lfb.window ||
        t->size != sizeof m || !nd2_request(d, &m, sizeof m) ||
        memcmp(t, &m.target, sizeof *t)) return ND2_INVALID;
    unsigned n = m.samples, bytes = d->state.active == ND2_RGB565 ? 2 : 4;
    bool aa565 = t->format == RS8_565;
    // A typed attachment uses heap storage for its resolved image and
    // every sample. It cannot be presented or cover any byte of scanout.
    if (aa565 && (d->state.active != ND2_XRGB || m.present)) return ND2_INVALID;
    bool packed = t->version == XPDM_VERSION_AA_D24S8;
    bool store = op == XPDM_STORE;
    if ((n != 2 && n != 4 && n != 9) || n > d->gpu_capacity || (n == 9 && !d->banks9) ||
        (store && (d->gpu_samples != n || d->gpu_aa565 != aa565)) ||
        m.present > (unsigned)store || (!aa565 && t->format != (bytes == 2 ? XPDM_565 : XPDM_XRGB)) ||
        (t->depth ? m.z_rows < t->height || m.z_rows > 768 : packed || t->z_pitch || m.z_rows))
        return ND2_INVALID;

    // Validate the complete allocation before touching any destination.
    // The primary may start at zero only if the other page is visible.
    unsigned first[3], end[3], high = 0;
    for (unsigned k = 0; k < (t->depth ? 3u : 2u); ++k) {
        bool z = k == 2;
        CopyRequest p = {z && packed ? XPDM_VERSION_D24S8 : XPDM_VERSION, sizeof p,
                         z ? XPDM_Z : aa565 ? XPDM_565 : t->format, 1, z ? t->depth : k ? m.color : t->base,
                         z ? t->z_pitch : t->pitch, t->width, z ? m.z_rows : t->height};
        if (!valid_copy(&p, k || aa565 ? XPDM_HEAP : 0, XPDM_BYTES)) return ND2_INVALID;
        unsigned rows = p.height * (k ? xpdm_sample_planes(n) : 1);
        if (rows > (XPDM_BYTES - p.base) / p.pitch ||
            !xpdm_hidden(aa565 ? XPDM_Z : p.code, p.base, p.pitch, p.width, rows, w, h, d->scan_base, bytes))
            return ND2_INVALID;
        first[k] = p.base;
        end[k] = p.base + rows * p.pitch;
        for (unsigned j = 0; j < k; ++j)
            if (first[k] < end[j] && first[j] < end[k]) return ND2_INVALID;
        if (high < end[k]) high = end[k];
    }

    bool image = m.present && t->width == w && t->height == h && t->pitch == w * bytes;
#ifdef RS8_DEFER
    if (defer) {
        if (image) {
            rs8_defer_samples(d, m, high);
            return ND2_OK;
        }
        nd2_sync(d);
    }
#endif
    rs8_transfer_samples(d, m, high);
    if (image && d->display_event) d->display_event(d, ND2_DISPLAY_RENDER, t->base);
    return ND2_OK;
}
