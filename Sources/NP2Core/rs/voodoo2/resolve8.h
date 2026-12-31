// Integrated multisample transfers. Keep individual samples through
// EndScene, target switches and partial clears. Store the resolved
// colour separately so a flip or blit never exposes a sample plane.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

static void rs8_resolve_row(void *dst, const void *src, unsigned width, unsigned bytes, unsigned n)
{
    // Dividing a packed sum by nine would leak the high channel's
    // remainder into the low channel. Round each component separately.
    if (n == 9) {
        for (unsigned x = 0; x < width; ++x) {
            unsigned r = 4, g = 4, b = 4, a = 4;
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

// A Glide 3 display chain remains lockable. The two H5 samples have
// private backing at the same offsets in the two existing side banks.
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

// Guest reads see the first D24S8 sample. An LFB write to Z must
// leave the stencil of the second sample intact, and vice versa.
static inline uint32_t rs8_reload_zs(uint32_t pixel, uint32_t first, uint32_t second)
{
    uint32_t changed = pixel ^ first;
    uint32_t mask = (changed & 0xffffff00u ? 0xffffff00u : 0) | (changed & 255 ? 255u : 0);
    return (pixel & mask) | (second & ~mask);
}

static void rs8_exchange_pair(ND2 *d, const XpdmTarget *t, bool depth)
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
        void *a = plane, *b = plane + ND2_GPU_BYTES;
        void *first = d->banks9->data[0] + at, *second = d->banks9->data[1] + at;
        if (store) {
            memcpy(first, a, length);
            memcpy(second, b, length);
            if (depth) memcpy(row, a, length);
            else if (wide) rs8_resolve_row(row, a, t->width, 4, 2);
            else {
                uint16_t *out = row, *src0 = a, *src1 = b;
                for (unsigned x = 0; x < t->width; ++x)
                    out[x] = rs8_pair16(src0[x], src1[x], d->argb1555);
            }
        } else if (!(t->version & restore)) {
            memcpy(a, row, length);
            memcpy(b, row, length);
        } else if (wide) {
            uint32_t *dst0 = a, *dst1 = b;
            const uint32_t *in = row, *saved0 = first, *saved1 = second;
            for (unsigned x = 0; x < t->width; ++x) {
                uint32_t pixel = in[x], s0 = saved0[x], s1 = saved1[x];
                bool keep = !depth && pixel == rs8_pair32(s0, s1);
                dst0[x] = keep ? s0 : pixel;
                dst1[x] = depth ? rs8_reload_zs(pixel, s0, s1) : keep ? s1 : pixel;
            }
        } else {
            // A lock or a blit can change part of the visible surface
            // between scenes. Broadcast edits, retain untouched edges.
            uint16_t *dst0 = a, *dst1 = b;
            const uint16_t *in = row, *saved0 = first, *saved1 = second;
            for (unsigned x = 0; x < t->width; ++x) {
                uint16_t pixel = in[x], s0 = saved0[x], s1 = saved1[x];
                bool keep = pixel == (depth ? s0 : rs8_pair16(s0, s1, d->argb1555));
                dst0[x] = keep ? s0 : pixel;
                dst1[x] = keep ? s1 : pixel;
            }
        }
    }
    if (store) nd2_mark_banks9(d->banks9, base, base + t->height * pitch);
}

// All addresses and strides have been checked as one transaction.
// A deferred page swap owns a copy of the packet, never a guest pointer.
static void rs8_transfer_samples(ND2 *d, XpdmSamples m, unsigned high)
{
    const XpdmTarget *t = &m.target;
    unsigned n = m.samples, bytes = d->state.active == ND2_RGB565 ? 2 : 4;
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
        d->gpu_tall = false;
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
    bool packed = t->version == XPDM_VERSION_AA_D24S8;
    bool store = op == XPDM_STORE;
    if ((n != 2 && n != 4 && n != 9) || n > d->gpu_capacity || (n == 9 && !d->banks9) ||
        (store && d->gpu_samples != n) ||
        m.present > (unsigned)store || t->format != (bytes == 2 ? XPDM_565 : XPDM_XRGB) ||
        (t->depth ? m.z_rows < t->height || m.z_rows > 768 : packed || t->z_pitch || m.z_rows))
        return ND2_INVALID;

    // Validate the complete allocation before touching any destination.
    // The primary may start at zero only if the other page is visible.
    unsigned first[3], end[3], high = 0;
    for (unsigned k = 0; k < (t->depth ? 3u : 2u); ++k) {
        bool z = k == 2;
        CopyRequest p = {z && packed ? XPDM_VERSION_D24S8 : XPDM_VERSION, sizeof p,
                         z ? XPDM_Z : t->format, 1, z ? t->depth : k ? m.color : t->base,
                         z ? t->z_pitch : t->pitch, t->width, z ? m.z_rows : t->height};
        if (!valid_copy(&p, k ? XPDM_HEAP : 0, XPDM_BYTES)) return ND2_INVALID;
        unsigned rows = p.height * (k ? xpdm_sample_planes(n) : 1);
        if (rows > (XPDM_BYTES - p.base) / p.pitch ||
            !xpdm_hidden(p.code, p.base, p.pitch, p.width, rows, w, h, d->scan_base, bytes))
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
