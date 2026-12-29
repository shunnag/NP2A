/* Voodoo2 linear frame buffer. CVG specification §§5.21, 9.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_LFB_H
#define RS_V2_LFB_H

enum {
    V2_LFB_PIPE = 1 << 8, V2_LFB_BGR = 1 << 9, V2_LFB_LAST = 1 << 10,
    V2_LFB_SWAP = 1 << 11, V2_LFB_SWIZZLE = 1 << 12, V2_LFB_FLIP = 1 << 13,
    V2_LFB_W_ZA = 1 << 14, V2_LFB_READ_SWAP = 1 << 15, V2_LFB_READ_SWIZZLE = 1 << 16
};

typedef struct {
    uint16_t *rgb, *aux;
    unsigned x, y, buffer, count;
} V2Lfb;

// Coordinates come from the aperture, not the pitch of the tiled surface.
// Reads always address two 16-bit values, even with a 32-bit write format.
static inline unsigned v2_lfb_y(const V2Card *c, unsigned line, bool flip)
{
    return flip ? ((c->reg[V2_INIT3/4] >> 22) - line) & 1023 : line;
}

// Packet 5 preflights every destination before submitting the first word.
// A row owned by the other card is a valid write with no local destination.
static bool v2_lfb_target(V2Card *c, unsigned off, bool write, V2Lfb *dst)
{
    V2Surface s;
    uint32_t mode = c->reg[V2_LFB_MODE/4];
    unsigned fmt = mode & 15;
    if (!v2_surface(c, &s) || (mode & ~0x1ffffu) || (mode & 32) || (mode & 192) == 192 ||
        (write && ((mode & V2_LFB_PIPE) || fmt == 3 || (fmt >= 6 && fmt < 12)))) return false;
    bool wide = write && fmt >= 4 && fmt != 15;
    unsigned addr = (off - V2_LFB) >> (wide ? 2 : 1);
    unsigned x = addr & 1023, line = addr >> 10;
    unsigned y = v2_lfb_y(c, line, mode & V2_LFB_FLIP);
    unsigned count = wide ? 1 : 2;
    if (x + count > s.width || line >= 1024 || y >= s.height) return false;
    bool aux = write ? fmt >= 12 || ((fmt == 2 || fmt == 5) && (c->reg[V2_FBZ/4] & V2_ALPHA_PLANES))
                     : (mode & V2_READ_Z) != 0;
    if (aux && s.words > V2_WORDS / 3) return false;
    dst->rgb = dst->aux = NULL;
    if (y % s.step != s.phase) return write;
    unsigned buf = c->front ^ !!(mode & (write ? 16 : 64)) ^ (write && c->pending);
    dst->x = x;
    dst->y = y;
    dst->buffer = buf;
    dst->count = count;
    dst->rgb = c->frame + v2_index(&s, buf, x, y);
    if (aux) dst->aux = c->frame + v2_index(&s, 2, x, y);
    return true;
}

static inline uint16_t v2_lfb_bgr(uint16_t p)
{
    return (uint16_t)(((p & 31) << 11) | (p & 0x07e0) | (p >> 11));
}

static bool v2_lfb_read(V2Card *c, unsigned off, uint32_t *value)
{
    V2Lfb dst;
    if (!v2_lfb_target(c, off, false, &dst)) return false;
    uint32_t mode = c->reg[V2_LFB_MODE/4];
    const uint16_t *p = dst.aux ? dst.aux : dst.rgb;
    uint32_t raw = p[0] | ((uint32_t)p[1] << 16);
    if (!dst.aux && (mode & V2_LFB_BGR))
        raw = v2_lfb_bgr(p[0]) | ((uint32_t)v2_lfb_bgr(p[1]) << 16);
    unsigned order = (mode & V2_LFB_READ_SWAP ? V2_TDATA_SWAP : 0) |
                     (mode & V2_LFB_READ_SWIZZLE ? V2_TDATA_SWIZZLE : 0);
    *value = v2_download_lanes(order, raw);
    return true;
}

// Convert a single host pixel to the FBI's ARGB input. The high half of
// formats 12-14 carries depth and must never enter the colour lane selector.
static inline uint32_t v2_lfb_argb(const V2Card *c, uint32_t mode, uint32_t data)
{
    unsigned fmt = mode & 15;
    uint32_t argb;
    if (fmt == 15) argb = c->reg[V2_COLOR1/4];
    else {
        if (fmt == 4 || fmt == 5)
            argb = mode & V2_LFB_LAST ? (data >> 8) | (data << 24) : data;
        else if (fmt == 0 || fmt == 12) argb = v2_expand565((uint16_t)data);
        else {
            uint16_t p = (uint16_t)data;
            if (mode & V2_LFB_LAST) p = (uint16_t)((p >> 1) | (p << 15));
            argb = v2_argb(V2_1555, p);
        }
        if (mode & V2_LFB_BGR)
            argb = (argb & 0xff00ff00u) | ((argb & 255) << 16) | ((argb >> 16) & 255);
    }
    if (fmt != 2 && fmt != 5 && fmt != 14)
        argb = (argb & 0xffffffu) | (c->reg[V2_ZA/4] & 0xff000000u);
    return argb;
}

static bool v2_lfb_write(V2Card *c, unsigned off, uint32_t data, uint32_t mask)
{
    V2Lfb dst;
    if (!mask || !v2_lfb_target(c, off, true, &dst)) return false;
    if (!dst.rgb) return true;
    uint32_t mode = c->reg[V2_LFB_MODE/4];
    unsigned fmt = mode & 15;
    unsigned order = (mode & V2_LFB_SWIZZLE ? V2_TDATA_SWIZZLE : 0) |
                     ((mode & V2_LFB_SWAP) && fmt != 4 && fmt != 5 ? V2_TDATA_SWAP : 0);
    data = v2_download_lanes(order, data);
    mask = v2_download_lanes(order, mask);
    // Only native 565 and depth have a lossless backing word for byte
    // writes. Validate both lanes before touching either pixel.
    if (mask != UINT32_MAX && (dst.count == 1 ||
        (fmt && fmt != 15 && mask != 0xffffu && mask != 0xffff0000u))) return false;
    unsigned fbz = c->reg[V2_FBZ/4], pixels = 0;
    for (unsigned i = 0; i < dst.count; ++i, data >>= 16, mask >>= 16) {
        uint16_t bits = (uint16_t)mask;
        if (!bits) continue;
        if (bits != 0xffff) {
            uint16_t old = fmt ? dst.aux[i] : dst.rgb[i];
            if (!fmt && (mode & V2_LFB_BGR)) old = v2_lfb_bgr(old);
            data = (data & ~0xffffu) | (data & bits) | (old & ~bits);
        }
        if (fmt == 15) {
            dst.aux[i] = (uint16_t)data;
            continue;
        }
        if (!fmt && (bits != 0xffff || !(fbz & V2_DITHER))) {
            uint16_t p = (uint16_t)data;
            dst.rgb[i] = mode & V2_LFB_BGR ? v2_lfb_bgr(p) : p;
        } else {
            uint32_t argb = v2_lfb_argb(c, mode, data);
            dst.rgb[i] = v2_output565(fbz, dst.x+i, dst.y, argb);
            if (dst.aux) {
                bool alpha = (fbz & V2_ALPHA_PLANES) && (fmt == 2 || fmt == 5 || fmt == 14);
                dst.aux[i] = (uint16_t)(alpha ? argb >> 24 : data >> 16);
            }
        }
        ++pixels;
    }
    c->stores += dst.count;
    if (pixels) {
        v2_count(c, V2_PIX_OUT, pixels);
        ++c->generation[dst.buffer];
    }
    return true;
}
#endif
