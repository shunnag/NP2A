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
        (write && (fmt == 3 || (fmt >= 6 && fmt < 12)))) return false;
    bool wide = write && fmt >= 4 && fmt != 15;
    unsigned addr = (off - V2_LFB) >> (wide ? 2 : 1);
    unsigned x = addr & 1023, line = addr >> 10;
    bool pipe = write && (mode & V2_LFB_PIPE);
    unsigned fbz = c->reg[V2_FBZ/4];
    unsigned y = v2_lfb_y(c, line, pipe ? (fbz & V2_Y_FLIP) : (mode & V2_LFB_FLIP));
    unsigned count = wide ? 1 : 2;
    if (x + count > s.width || line >= 1024 || y >= s.height) return false;
    bool aux;
    if (pipe) {
        bool alpha = (fbz & V2_ALPHA_PLANES) != 0;
        if ((alpha && (fbz & V2_TEST_Z)) || !v2_blend_valid(c->reg[V2_ALPHA/4], alpha))
            return false;
        aux = (fbz & (V2_TEST_Z | V2_WRITE_Z)) || (alpha && (c->reg[V2_ALPHA/4] & 16));
    } else if (write) {
        aux = fmt >= 12 || ((fmt == 2 || fmt == 5) && (fbz & V2_ALPHA_PLANES));
    } else aux = (mode & V2_READ_Z) != 0;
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

// LFB presents a packed depth, even with W buffering. It bypasses
// interpolation, depth conversion and bias on the write and compare paths.
// The separate fog input has its high 16 fractional bits selected by bit 14.
static inline uint32_t v2_lfb_fog(const V2Card *c, unsigned mode, unsigned fbz, uint32_t rgb,
                                   uint16_t z, unsigned x, unsigned y)
{
    unsigned fog = c->reg[V2_FOG/4];
    if (!(fog & V2_FOG_ENABLE)) return rgb;
    unsigned factor = 0;
    if (!(fog & V2_FOG_CONSTANT)) {
        switch ((fog >> 3) & 3) {
        case 0: {
            unsigned w = mode & V2_LFB_W_ZA ? (uint16_t)c->reg[V2_ZA/4] : z;
            int bias = fbz & V2_Z_BIAS ? (int16_t)c->reg[V2_ZA/4] : 0;
            factor = v2_fog_table(c, fog, v2_w_value((int64_t)w << 18, bias), x, y);
            break;
        }
        case 2: factor = z >> 8; break;
        // LFB has no iterated alpha and the integer part of W is zero.
        }
    }
    return v2_fog_apply(c, fog, rgb, factor);
}

static inline bool v2_lfb_pixel(V2Card *c, const V2Lfb *dst, unsigned i, unsigned mode, uint32_t data)
{
    unsigned fbz = c->reg[V2_FBZ/4], x = dst->x + i, y = dst->y;
    if (fbz & 1) {
        unsigned lr = c->reg[V2_CLIP_X/4], tb = c->reg[V2_CLIP_Y/4];
        if (x < ((lr >> 16) & 4095) || x >= (lr & 4095) ||
            y < ((tb >> 16) & 4095) || y >= (tb & 4095)) return false;
    }
    bool rotate = !(fbz & V2_STIPPLE_PATTERN);
    if (!v2_stipple_pass(&c->reg[V2_STIPPLE/4], rotate, x, y) && (fbz & V2_STIPPLE_ENABLE))
        return false;
    unsigned fmt = mode & 15;
    uint16_t depth = (uint16_t)(fmt == 15 ? data : fmt >= 12 ? data >> 16 : c->reg[V2_ZA/4]);
    if ((fbz & V2_TEST_Z) && !v2_depth_pass(c, fbz, depth, dst->aux[i])) {
        v2_count(c, V2_Z_FAIL, 1);
        ++c->rejected;
        return false;
    }
    uint32_t rgb = v2_lfb_argb(c, mode, data);
    if ((fbz & V2_CHROMA) && v2_chroma_match(c, rgb)) {
        v2_count(c, V2_CHROMA_FAIL, 1);
        return false;
    }
    unsigned alpha = c->reg[V2_ALPHA/4], a = rgb >> 24;
    if (((fbz & V2_ALPHA_MASK) && !(a & 1)) || !v2_alpha_pass(alpha, a)) {
        v2_count(c, V2_ALPHA_FAIL, 1);
        return false;
    }
    bool aux = (fbz & V2_ALPHA_PLANES) != 0;
    unsigned da = aux && dst->aux ? dst->aux[i] & 255 : 255;
    if (fbz & V2_WRITE_Z)
        dst->aux[i] = aux ? (uint16_t)v2_alpha_result(alpha, a, da) : depth;
    if (fbz & V2_RGB) {
        uint32_t prefog = rgb;
        rgb = v2_lfb_fog(c, mode, fbz, rgb, depth, x, y);
        if (alpha & 16) {
            unsigned adjust = (fbz & V2_DITHER_SUB) ? v2_dither_sub(x, y) : 0;
            rgb = v2_blend(alpha, a, rgb, dst->rgb[i], da, adjust, prefog);
        }
        dst->rgb[i] = v2_output565(fbz, x, y, rgb);
    }
    return true;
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
    bool pipe = (mode & V2_LFB_PIPE) != 0;
    if (mask != UINT32_MAX && (dst.count == 1 ||
        ((pipe || (fmt && fmt != 15)) && mask != 0xffffu && mask != 0xffff0000u))) return false;
    unsigned fbz = c->reg[V2_FBZ/4], pixels = 0;
    for (unsigned i = 0; i < dst.count; ++i, data >>= 16, mask >>= 16) {
        uint16_t bits = (uint16_t)mask;
        if (!bits) continue;
        if (pipe) {
            pixels += v2_lfb_pixel(c, &dst, i, mode, data);
            continue;
        }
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
        if (!pipe || (fbz & V2_RGB)) ++c->generation[dst.buffer];
    }
    return true;
}
#endif
