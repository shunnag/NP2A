/* A deliberately narrow, software model of Voodoo2 scan-line interleave.
 * Register offsets and field definitions follow 3Dfx spec 1.16 §§4–6,9–11.
 * See Docs/RS/voodoo2.md for the supported subset and explicit deviations.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_RASTER_H
#define RS_V2_RASTER_H
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum {
    V2_STATUS = 0, V2_AX = 8, V2_RED = 0x20, V2_Z = 0x2c, V2_A = 0x30, V2_S = 0x34, V2_T = 0x38, V2_W = 0x3c,
    V2_TRI = 0x80, V2_COLOR_PATH = 0x104, V2_FBZ = 0x110, V2_LFB_MODE = 0x114,
    V2_CLIP_X = 0x118, V2_CLIP_Y = 0x11c, V2_NOP = 0x120, V2_FILL = 0x124,
    V2_SWAP = 0x128, V2_ZA = 0x130, V2_COLOR1 = 0x148, V2_DIM = 0x20c,
    V2_PIX_IN = 0x14c, V2_CHROMA_FAIL = 0x150, V2_Z_FAIL = 0x154, V2_ALPHA_FAIL = 0x158,
    V2_PIX_OUT = 0x15c, V2_TRI_OUT = 0x25c,
    V2_FOG = 0x108, V2_ALPHA = 0x10c, V2_FOG_COLOR = 0x12c, V2_STIPPLE = 0x140, V2_COLOR0 = 0x144,
    V2_CLUT = 0x228, V2_BLT_DST = 0x2e4, V2_BLT_SIZE = 0x2e8, V2_BLT_COLOR = 0x2f0,
    V2_BLT_CMD = 0x2f8, V2_Z_BIAS = 1 << 16, V2_Y_FLIP = 1 << 17,
    V2_ALPHA_PLANES = 1 << 18, V2_DITHER_SUB = 1 << 19,
    V2_COMPARE_ZA = 1 << 20,
    V2_FOG_TABLE = 0x160,
    V2_CMD_BASE = 0x1e0, V2_CMD_BUMP = 0x1e4, V2_CMD_READ = 0x1e8,
    V2_CMD_MIN = 0x1ec, V2_CMD_MAX = 0x1f0, V2_CMD_DEPTH = 0x1f4, V2_CMD_HOLES = 0x1f8,
    V2_INIT0 = 0x210, V2_INIT1 = 0x214, V2_INIT2 = 0x218, V2_INIT6 = 0x248,
    V2_INIT3 = 0x21c, V2_INIT4 = 0x200, V2_INIT5 = 0x244, V2_DAC = 0x22c,
    V2_VBEAM = 0x204, V2_PORCH = 0x208, V2_HSYNC = 0x220, V2_VSYNC = 0x224, V2_BEAM = 0x240,
    V2_DAC_REMAP = 4, V2_CABLE = 1 << 14, V2_DITHER = 1 << 8, V2_SMALL = 1 << 11,
    V2_TEX_MODE = 0x300, V2_TEX_BASE = 0x30c,
    V2_BASE1 = 0x310, V2_BASE2 = 0x314, V2_BASE38 = 0x318, V2_TREX0 = 0x31c, V2_TREX1 = 0x320,
    V2_3D = 1, V2_GFX_RESET = 2, V2_FIFO_RESET = 4, V2_VIDEO_RESET = 1 << 8, V2_VIDEO_BLANK = 1 << 12,
    V2_OUTPUT = (1 << 13) | (1 << 15) | (1 << 16), /* data, H/V sync, DCLK */
    V2_INIT7 = 0x24c, V2_EN = 1 << 8, V2_OFFSCREEN = 1 << 9, V2_MANUAL = 1 << 10,
    V2_CMD = 0x200000, V2_SWIZZLE = 1 << 18, V2_PCI_FIFO = 1 << 1,
    V2_LFB = 0x400000, V2_TEX = 0x800000, V2_TMU_APERTURE = 0x200000,
    V2_STIPPLE_ENABLE = 1 << 2, V2_STIPPLE_PATTERN = 1 << 12,
    V2_RGB = 1 << 9, V2_BACK = 1 << 14, V2_SLI = 1 << 23, V2_SYNC = 3 << 9, V2_MASTER = 1 << 8,
    V2_USE_W = 1 << 3, V2_TEST_Z = 1 << 4, V2_LT = 1 << 5, V2_EQ = 1 << 6, V2_GT = 1 << 7, V2_WRITE_Z = 1 << 10,
    V2_READ_Z = 2 << 6, V2_CLAMP = 1 << 28,
    V2_TEX_COLOR = (1 << 27) | 1,
    V2_MUL_RGB = V2_TEX_COLOR | (1 << 10) | (1 << 13),
    V2_MUL_TEX = (1 << 27) | (5 << 10) | (1 << 13),
    V2_565 = 10 << 8, V2_1555 = 11 << 8, V2_4444 = 12 << 8,
    V2_REPLACE = (1 << 12) | (1 << 18),
    V2_PCI_INIT = 1, V2_PCI_SELECT = 1 << 10, V2_PCI_SLAVE = 1 << 11, V2_PCI_SNOOP = 1 << 23,
    V2_WORDS = 4 * 1024 * 1024 / 2
};

typedef struct { int x, y; } V2Point;
typedef struct {
    V2Point at;
    int32_t value[8]; /* RGB with split alpha, Z, ST, TMU 1/W, FBI 1/W */
} V2Vertex;

typedef struct {
    unsigned base, capacity, read, high, stored; /* byte base, then counts in dwords */
    uint32_t valid[65536 / 32];
    unsigned packets[8], jumps, writes;
    V2Vertex previous[2];
    unsigned vertices, setup, culled, degenerate;
} V2Fifo;

typedef struct {
    uint8_t port[8], pll[16][2], latch, read, write;
} V2Dac;

// Host PCI writes waiting for a synchronized direct swap. The packet
// FIFO lives in card memory and has a separate parser and read pointer.
enum { V2_HOST_SIZE = 65536, V2_HOST_LFB = 1 << 11, V2_HOST_TEX = 1 << 12, V2_HOST_EN = 1 << 13 };
typedef struct { uint32_t off, value, mask; } V2HostWrite;
typedef struct {
    uint32_t head, used, swaps;
    V2HostWrite entries[V2_HOST_SIZE];
} V2Host;

typedef struct {
    uint32_t base, pci;
    uint8_t enabled;
    unsigned front, pending;
    uint32_t reg[256], mode[2], texbase[2], trex[2][2];
    int32_t fbi_w[3]; /* 2.30 W start, dW/dX and dW/dY */
    uint32_t lod[2], ncc[2][2][12];
    V2Dac dac;
    uint64_t stores, triangles, fragments, downloads, rejected;
    uint64_t generation[2]; /* colour writes per physical buffer */
    V2Fifo fifo;
    uint16_t frame[V2_WORDS];
    uint16_t texture[2][V2_WORDS];
    V2Host host;
    // Keep the entire pre-palette save image as a prefix.
    uint32_t palette[2][256];
    uint32_t mipbase[2][3]; // 16-bit word offsets, just like texbase
} V2Card;

typedef struct {
    unsigned width, height, stride, words;
    unsigned step, phase;
} V2Surface;

static bool v2_surface(const V2Card *c, V2Surface *s)
{
    uint32_t dim = c->reg[V2_DIM/4], init = c->reg[V2_INIT1/4];
    unsigned tiles = ((init >> 4) & 15) | (((init >> 24) & 1) << 4);
    unsigned pages = (c->reg[V2_INIT2/4] >> 11) & 511;
    s->width = 1 + (dim & 1023);
    s->height = (dim >> 16) & 1023;
    s->stride = tiles * 64 + ((c->reg[V2_INIT6/4] >> 30) & 1) * 32;
    s->words = pages * 2048;
    s->step = (init & V2_SLI) ? 2 : 1;
    s->phase = s->step == 2 && (c->pci & V2_PCI_SLAVE);
    // SLI programs two additional sync lines beyond the active display.
    unsigned origin = c->reg[V2_INIT3/4] >> 22;
    if (s->step == 2 && origin && s->height == origin + 2) s->height = origin;
    // The chip can render with the video timing generator held in reset.
    // At power-up the driver sizes RAM before programming videoDimensions.
    if (!dim && (init & V2_VIDEO_RESET) && s->stride) {
        s->width = s->stride;
        s->height = (s->words / s->stride) * s->step;
        if (s->height > 1024) s->height = 1024;
    }
    /* Host memory is linear. Honor the chip's programmed tile pitch
       and buffer separation, without simulating its internal bank order. */
    return s->height && s->width <= s->stride && s->stride <= 1024 &&
           s->stride * ((s->height + s->step - 1) / s->step) <= s->words &&
           s->words * 2 <= V2_WORDS;
}

static inline unsigned v2_index(const V2Surface *s, unsigned buffer, unsigned x, unsigned y)
{
    return buffer * s->words + (y / s->step) * s->stride + x;
}

static inline uint16_t v2_rgb(uint32_t rgb)
{
    return (uint16_t)(((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x07e0) | ((rgb >> 3) & 31));
}

static inline int64_t v2_side(V2Point a, V2Point b, V2Point p)
{
    return (int64_t)(b.x - a.x) * (p.y - a.y) - (int64_t)(b.y - a.y) * (p.x - a.x);
}

// At an X-major diamond tangent, include the lower corner even
// on a positive slope. Left and horizontal edges use the ordinary
// triangle convention. The same predicate is used to bin GPU faces.
static inline bool v2_line_tie(V2Point a, V2Point b)
{
    int dx = b.x - a.x, dy = b.y - a.y;
    return dy > 0 ? dx >= dy : dy < 0 && dx <= dy;
}

/* On one row the signed edge function at pixel x is d0 - step*dy*x.
 * Edges going up and horizontal edges going right include equality.
 * Use positive integer divisions so negative vertices and exact sample
 * centers keep the top/left rule. Never approximate slopes with floats. */
static inline bool v2_span_rule(const V2Point *v, V2Point p, int step, unsigned *first, unsigned *end, bool line)
{
    for (unsigned i = 0; i < 3; ++i) {
        V2Point a = v[i], b = v[(i + 1) % 3];
        int dy = b.y - a.y;
        int64_t d = v2_side(a, b, p);
        if (line && v2_line_tie(a, b)) d += dy > 0 ? 1 : -1;
        if (dy > 0) {
            if (d <= 0) return false;
            int64_t x = 1 + (d - 1) / (step * dy);
            if (x < *end) *end = (unsigned)x;
        } else if (dy < 0) {
            if (d < 0) {
                // A nearly horizontal edge can intersect the scanline
                // farther than UINT_MAX pixels away at 8 fractional bits.
                int64_t x = 1 + (-d - 1) / (-step * dy);
                if (x >= *end) return false;
                if (x > *first) *first = (unsigned)x;
            }
        } else if (d < 0 || (d == 0 && b.x <= a.x)) {
            return false;
        }
    }
    return *first < *end;
}

static inline bool v2_span_grid(const V2Point *v, V2Point p, int step, unsigned *first, unsigned *end)
{
    return v2_span_rule(v, p, step, first, end, false);
}

static inline bool v2_span(const V2Point *v, int y16, unsigned *first, unsigned *end)
{
    // Native SST vertices use 12.4 fixed point and half-pixel centres.
    return v2_span_grid(v, (V2Point){8, y16}, 16, first, end);
}

static inline int64_t v2_raw_plane(const V2Card *c, unsigned offset, int x16, int y16)
{
    const uint32_t *r = &c->reg[offset/4];
    int64_t u = (int64_t)(int32_t)r[0] * 16 + (int64_t)(int32_t)r[8] * x16 +
                (int64_t)(int32_t)r[16] * y16;
    return u;
}

static inline int64_t v2_plane(const V2Card *c, unsigned offset, int x16, int y16, unsigned frac)
{
    return v2_raw_plane(c, offset, x16, y16) >> (4 + frac);
}

#include "texture.h"
#include "video.h"
#include "alpha.h"

static inline uint32_t v2_shade(const V2Card *c, int dx, int dy)
{
    unsigned rgb = 0;
    for (unsigned k = 0; k < 3; ++k) {
        int64_t value = v2_plane(c, V2_RED + k * 4, dx, dy, 12);
        rgb = (rgb << 8) | (value < 0 ? 0 : value > 255 ? 255 : (unsigned)value);
    }
    return rgb;
}

// fbzColorPath, Voodoo2 §5. The multiplier adds one to the selected
// unsigned byte before multiplying. The two input orders are not identical.
static inline unsigned v2_modulation(uint32_t path)
{
    unsigned pass = path & (0x1ff03u | (1u << 27));
    if (pass == V2_MUL_RGB && !(path & 0x90)) return 1; // local is iterated RGB
    if (pass == V2_MUL_TEX) return 2; // other is iterated RGB
    return 0;
}

#ifdef V2_BATCH
#include "collect.h"
#endif

static inline uint32_t v2_modulate(uint32_t color, uint32_t factor)
{
    unsigned rgb = 0;
    for (unsigned k = 0; k < 24; k += 8) {
        unsigned n = ((color >> k) & 255) * (1 + ((factor >> k) & 255));
        rgb |= (n >> 8) << k;
    }
    return rgb;
}

static inline uint32_t v2_texel(const V2Card *c, unsigned unit, int dx, int dy, unsigned combine,
                                const V2Mip *map)
{
    uint32_t image = v2_sample(c, unit, dx, dy, map);
    if (!combine) return image;
    uint32_t shade = v2_shade(c, dx, dy);
    return combine == 1 ? v2_modulate(image, shade) : v2_modulate(shade, image);
}

// fbzMode bits 8 and 11 apply to the final 24-bit colour. Keep low
// bits across interpolation, texture modulation and depth tests.
static inline uint16_t v2_output565(unsigned fbz, unsigned x, unsigned y, uint32_t rgb)
{
    return fbz & V2_DITHER ? v2_dither(rgb, x, y, !!(fbz & V2_SMALL)) : v2_rgb(rgb);
}

static inline uint16_t v2_z_value(int64_t z, bool clamp, int bias)
{
    // With RGBZW clamping disabled, a 20.12 iterator wraps except at
    // the two adjacent guard values. Signed depth bias saturates last.
    if (!clamp) {
        unsigned bits = (uint32_t)z & 0xfffff;
        z = bits == 0x10000 ? 65535 : bits == 0xfffff ? 0 : (bits & 65535);
    } else if (z < 0) z = 0;
    else if (z > 65535) z = 65535;
    z += bias;
    return z < 0 ? 0 : z > 65535 ? 65535 : (uint16_t)z;
}

// §5.20. The unrounded 2.30 W plane still carries four subpixel
// bits here. One represents the near plane. Below one, each halving
// adds 4096 to depth, with decreasing W inside each exponent bucket.
// As in MAME's Voodoo measurements, negative W maps to near.
static inline uint16_t v2_w_value(int64_t raw, int bias)
{
    int d;
    if ((uint64_t)raw >= (1ull << 34)) d = 0;
    else if (raw < (1 << 18)) d = 65535;
    else {
        unsigned e = (unsigned)__builtin_clzll((uint64_t)raw) - 30;
        unsigned fraction = (unsigned)(raw >> (21 - e)) & 4095;
        d = (int)((e + 1) * 4096 - fraction);
        if (d > 65535) d = 65535;
    }
    d += bias;
    return d < 0 ? 0 : d > 65535 ? 65535 : (uint16_t)d;
}

static inline int64_t v2_fbi_w(const V2Card *c, int dx, int dy)
{
    const int32_t *w = c->fbi_w;
    return (int64_t)w[0] * 16 + (int64_t)w[1] * dx + (int64_t)w[2] * dy;
}

#include "fog.h"

static inline uint16_t v2_depth_sample(const V2Card *c, unsigned fbz, int dx, int dy, bool clamp, int bias)
{
    if (fbz & V2_USE_W) return v2_w_value(v2_fbi_w(c, dx, dy), bias);
    return v2_z_value(v2_plane(c, V2_Z, dx, dy, 12), clamp, bias);
}

// §5.20. Bit 20 selects only the comparator input. The auxiliary
// write still takes the interpolator result, including any signed bias.
static inline bool v2_depth_pass(const V2Card *c, unsigned fbz, uint16_t sample, uint16_t stored)
{
    if (!(fbz & V2_TEST_Z)) return true;
    uint16_t ref = fbz & V2_COMPARE_ZA ? (uint16_t)c->reg[V2_ZA/4] : sample;
    return (fbz & (ref < stored ? V2_LT : ref > stored ? V2_GT : V2_EQ)) != 0;
}

// §§5.34–39. Keep the resettable 24-bit counters separate from the
// monotonically increasing host diagnostics. A fast fill contributes only
// to pixels out. The RGB write mask does not inhibit this statistic.
static inline void v2_count(V2Card *c, unsigned reg, unsigned n)
{
    c->reg[reg/4] = (c->reg[reg/4] + n) & 0xffffffu;
}

static inline void v2_count_pixels(V2Card *c, unsigned in, unsigned zfail, unsigned out)
{
    v2_count(c, V2_PIX_IN, in);
    v2_count(c, V2_Z_FAIL, zfail);
    v2_count(c, V2_PIX_OUT, out);
}

static inline uint32_t v2_stipple_advance(uint32_t word, unsigned pixels)
{
    unsigned bits = pixels & 31;
    return bits ? (word << bits) | (word >> (32 - bits)) : word;
}

static bool v2_draw(V2Card *c, bool triangle, uint32_t cmd)
{
    V2Surface s;
    if (!v2_surface(c, &s)) return false;
    uint32_t fbz = c->reg[V2_FBZ/4], path = c->reg[V2_COLOR_PATH/4];
    bool clamp = (path & V2_CLAMP) != 0;
    int bias = (fbz & V2_Z_BIAS) ? (int16_t)c->reg[V2_ZA/4] : 0;
    bool aux = (fbz & V2_ALPHA_PLANES) != 0;
    if (aux && (fbz & V2_TEST_Z)) return false;
    bool adjust = (fbz & V2_DITHER_SUB) != 0;
    fbz &= ~(V2_Z_BIAS | V2_ALPHA_PLANES | V2_DITHER_SUB);
    if (fbz & ~(V2_STIPPLE_ENABLE | V2_STIPPLE_PATTERN | V2_RGB | V2_BACK | V2_Y_FLIP |
                1u | V2_DITHER | V2_SMALL | V2_USE_W |
                V2_TEST_Z | V2_LT | V2_EQ | V2_GT | V2_WRITE_Z | V2_COMPARE_ZA))
        return false;
    bool depth = (fbz & (V2_WRITE_Z | (triangle ? V2_TEST_Z : 0))) != 0;
    // A read-only destination factor also needs a full third page.
    if (aux && triangle) depth = true;
    if (depth && s.words > V2_WORDS / 3) return false;
    path &= ~V2_CLAMP;
    if (!(fbz & (V2_RGB | V2_WRITE_Z))) return false;
    // Commands following a synchronized swap target the pages as they
    // will be after that swap. Direct PCI register writes can start the
    // next frame before retrace. Preserve the just-completed back page.
    // The packet FIFO instead pauses on the swap and drains at vblank.
    unsigned buf = c->front ^ !!(fbz & V2_BACK) ^ c->pending;
    uint64_t before = c->fragments;
    uint32_t lr = c->reg[V2_CLIP_X/4], tb = c->reg[V2_CLIP_Y/4];
    unsigned l = 0, t = 0, r = s.width, b = s.height;
    if (!triangle || (fbz & 1)) {
        l = (lr >> 16) & 4095;
        t = (tb >> 16) & 4095;
        if ((lr & 4095) < r) r = lr & 4095;
        if ((tb & 4095) < b) b = tb & 4095;
    }
    // clipLowYHighY stays in monitor coordinates for triangles.
    // FASTFILL alone takes the rectangle in the selected Y origin.
    unsigned screen_top = 0, screen_end = s.height;
    if (triangle && (fbz & V2_Y_FLIP)) {
        screen_top = t;
        screen_end = b;
        t = 0;
        b = 1024; // fbiInit3 has a 10-bit subtraction value
    }
    uint32_t flat = c->reg[V2_COLOR1/4];
    // The RGB adder can select local RGB directly, regardless of the
    // other source and the unused alpha combiner. Bits 26 and 28 affect
    // interpolation and clamping, not the selection of a colour source.
    if (triangle && (path & 0x1df80u) == 0x4100u) {
        if (path & 16) flat = c->reg[V2_COLOR0/4];
        path = (path & 16) ? 2 : 0;
    }
    // RGB pass-through uses bits 1:0 (other) and 16:8 (combiner).
    // The unused local and alpha sources may still be programmed.
    unsigned pass = path & (0x1ff03u | (1u << 27));
    unsigned combine = v2_modulation(path);
    if (combine) path = V2_TEX_COLOR;
    else if (pass == V2_TEX_COLOR || pass == 0 || pass == 2) path = pass;
    if (triangle && path == V2_TEX_COLOR && (c->trex[0][1] & (1 << 18))) {
        if (combine) return false;
        flat = v2_tex_config(c);
        path = 2;
    }
    unsigned alpha = c->reg[V2_ALPHA / 4];
    unsigned fog = triangle && (c->reg[V2_FOG/4] & V2_FOG_ENABLE) ? c->reg[V2_FOG/4] : 0;
    bool blend = triangle && (aux || (alpha & 17));
    if (blend && !v2_alpha_valid(c->reg[V2_COLOR_PATH / 4], alpha, path == V2_TEX_COLOR, aux))
        return false;
    if (blend && !aux && path == 2 && v2_opaque_constant(c, alpha)) blend = false;
    uint16_t solid = v2_rgb(flat);
    V2Point v[3];
    unsigned unit = 0;
    V2Mip level;
    const V2Mip *map = NULL;
    if (triangle) {
        int xmin = 32767, xmax = -32768, ymin = 32767, ymax = -32768;
        for (int i = 0; i < 3; ++i) {
            int x = (int16_t)c->reg[V2_AX/4 + i*2];
            int y = (int16_t)c->reg[V2_AX/4 + i*2 + 1];
            v[i] = (V2Point){x, y};
            if (x < xmin) xmin = x;
            if (x > xmax) xmax = x;
            if (y < ymin) ymin = y;
            if (y > ymax) ymax = y;
        }
        if (path == V2_TEX_COLOR) {
            unit = (c->mode[0] & 0x001ff000) == 0;
            if (!v2_tex_setup(c, unit, v)) return false;
            unsigned lod = c->lod[unit], low = lod & 63, high = (lod >> 6) & 63;
            unsigned fmt = c->mode[unit] & 0xf00;
            if (low || !v2_square_base(lod) || (fmt != V2_565 && fmt != V2_1555 && fmt != V2_4444)) {
                unsigned index = low >> 2;
                if ((low & 3) || low > high || index > 8) return false;
                // For a split chain the two chips sample adjacent levels.
                // LOD 7 is the final resident level of an odd chain.
                if (!v2_resident(lod, index)) index = index < 8 ? index + 1 : 7;
                if (!v2_mip_level(c, unit, index, &level)) return false;
                map = &level;
            }
        } else if (path != 0 && path != 2) return false;
        int64_t area = v2_side(v[0], v[1], v[2]);
        if (!area || xmax <= 0 || ymax <= 0) return true;
        if ((cmd >> 31) != (area < 0)) return false;
        if (area < 0) { V2Point swap = v[1]; v[1] = v[2]; v[2] = swap; }
        if (xmin > (int)l * 16) l = (unsigned)xmin / 16;
        if (ymin > (int)t * 16) t = (unsigned)ymin / 16;
        if (xmax < (int)r * 16) r = ((unsigned)xmax + 15) / 16;
        if (ymax < (int)b * 16) b = ((unsigned)ymax + 15) / 16;
        c->triangles++;
        v2_count(c, V2_TRI_OUT, 1);
    }
    if (l >= r || t >= b) return true;
    // FASTFILL bypasses stippling. In rotate mode the register advances
    // even when bit 2 is off. A rotating mask needs traversal order.
    bool mask = triangle && (fbz & V2_STIPPLE_ENABLE);
    bool rotate = triangle && !(fbz & V2_STIPPLE_PATTERN);
    uint32_t stipple = c->reg[V2_STIPPLE/4];
#ifdef V2_BATCH
    if (v2_collect) return !fog && !aux && !blend && !(mask && rotate) &&
                           v2_record(c, &s, triangle ? v : NULL);
#endif
    unsigned pixels = 0, alpha_fail = 0, masked = 0;
    uint64_t rejected = c->rejected;
    unsigned origin = c->reg[V2_INIT3/4] >> 22;
    unsigned phase = s.phase ^ ((fbz & V2_Y_FLIP) && s.step == 2 && (origin & 1));
    if (t % s.step != phase) ++t;
    for (unsigned line = t; line < b; line += s.step) {
        unsigned y = (fbz & V2_Y_FLIP) ? ((origin - line) & 1023) : line;
        if (y < screen_top || y >= screen_end) continue;
        uint16_t *row = c->frame + v2_index(&s, buf, 0, y);
        unsigned first = l, end = r;
        int y16 = (int)line * 16 + 8;
        if (triangle && !v2_span(v, y16, &first, &end)) continue;
        pixels += end - first;
        if (blend || mask || fog) {
            uint16_t *z = depth ? c->frame + v2_index(&s, 2, 0, y) : NULL;
            for (unsigned x = first; x < end; ++x) {
                if (mask) {
                    // Pixel X=0 selects the high bit of the low byte on
                    // row 0. Rotate reads bit 31 before advancing one bit.
                    unsigned bit = rotate ? 31 : ((y & 3) << 3) | (7 - (x & 7));
                    bool pass = (stipple >> bit) & 1u;
                    if (rotate) stipple = v2_stipple_advance(stipple, 1);
                    if (!pass) {
                        ++masked;
                        continue;
                    }
                }
                int dx = (int)x * 16 + 8 - v[0].x, dy = y16 - v[0].y;
                uint16_t src = 0;
                if (z && !aux) {
                    src = v2_depth_sample(c, fbz, dx, dy, clamp, bias);
                    if (!v2_depth_pass(c, fbz, src, z[x])) {
                        c->rejected++;
                        continue;
                    }
                }
                uint32_t texel = path == V2_TEX_COLOR ? v2_sample(c, unit, dx, dy, map) : 0;
                unsigned a = blend ? v2_alpha_source(c, texel >> 24, dx, dy) : 255;
                if (blend && !v2_alpha_pass(alpha, a)) {
                    ++alpha_fail;
                    continue;
                }
                // Neither plane changes if the alpha comparison fails.
                unsigned da = aux ? z[x] & 255 : 255;
                if (z && (fbz & V2_WRITE_Z))
                    z[x] = aux ? (uint16_t)v2_alpha_result(alpha, a, da) : src;
                if (!(fbz & V2_RGB)) continue;
                uint32_t rgb = path == 2 ? flat : path == V2_TEX_COLOR ? texel : v2_shade(c, dx, dy);
                if (combine) {
                    uint32_t shade = v2_shade(c, dx, dy);
                    rgb = combine == 1 ? v2_modulate(texel, shade) : v2_modulate(shade, texel);
                }
                uint32_t prefog = rgb;
                if (fog) rgb = v2_fog_rgb(c, fog, rgb, dx, dy, x, y, clamp, bias);
                // The dither correction can carry into the result even
                // at alpha 255. At zero the final quantizer still runs.
                if (blend && (alpha & 16))
                    rgb = v2_blend(alpha, a, rgb, row[x], da, adjust ? v2_dither_sub(x, y) : 0, prefog);
                row[x] = v2_output565(fbz, x, y, rgb);
                c->fragments++;
            }
            continue;
        }
        if (depth) {
            uint16_t *z = c->frame + v2_index(&s, 2, 0, y);
            if (!triangle) {
                /* FASTFILL ignores the comparison, obeys both write masks. */
                if (fbz & V2_WRITE_Z) for (unsigned x = first; x < end; ++x)
                    z[x] = (uint16_t)(c->reg[V2_ZA/4] >> (aux ? 24 : 0));
                if (!(fbz & V2_RGB)) continue;
            } else {
                for (unsigned x = first; x < end; ++x) {
                    int dx = (int)x * 16 + 8 - v[0].x, dy = y16 - v[0].y;
                    uint16_t src = v2_depth_sample(c, fbz, dx, dy, clamp, bias);
                    if (!v2_depth_pass(c, fbz, src, z[x])) {
                        c->rejected++;
                        continue;
                    }
                    if (fbz & V2_WRITE_Z) z[x] = src;
                    if (fbz & V2_RGB) {
                        uint32_t rgb = path == 2 ? flat : path == V2_TEX_COLOR ?
                                       v2_texel(c, unit, dx, dy, combine, map) : v2_shade(c, dx, dy);
                        row[x] = v2_output565(fbz, x, y, rgb);
                        c->fragments++;
                    }
                }
                continue;
            }
        }
        c->fragments += end - first;
        if (!triangle || path == 2) {
            if (fbz & V2_DITHER) {
                // The ordered pattern repeats every four pixels. Keep
                // the phase of the clipped left edge and scalar tail.
                unsigned x = first;
                if (end - x >= 8) {
                    uint16_t pattern[4];
                    for (unsigned k = 0; k < 4; ++k)
                        pattern[k] = v2_dither(flat, x+k, y, !!(fbz & V2_SMALL));
                    for (; x + 4 <= end; x += 4) memcpy(row+x, pattern, sizeof pattern);
                }
                for (; x < end; ++x) row[x] = v2_dither(flat, x, y, !!(fbz & V2_SMALL));
            } else for (unsigned x = first; x < end; ++x) row[x] = solid;
            continue;
        }
        int dy = y16 - v[0].y;
        if (path == V2_TEX_COLOR) {
            for (unsigned x = first; x < end; ++x) {
                int dx = (int)x * 16 + 8 - v[0].x;
                row[x] = v2_output565(fbz, x, y, v2_texel(c, unit, dx, dy, combine, map));
            }
        } else {
            for (unsigned x = first; x < end; ++x) {
                int dx = (int)x * 16 + 8 - v[0].x;
                row[x] = v2_output565(fbz, x, y, v2_shade(c, dx, dy));
            }
        }
    }
    if (rotate) {
        // No per-pixel work on the ordinary unmasked path.
        c->reg[V2_STIPPLE/4] = mask ? stipple : v2_stipple_advance(stipple, pixels);
    }
    unsigned zfail = (unsigned)(c->rejected - rejected);
    if (alpha_fail) v2_count(c, V2_ALPHA_FAIL, alpha_fail);
    v2_count_pixels(c, triangle ? pixels : 0, zfail, pixels - masked - zfail - alpha_fail);
    if (c->fragments != before) ++c->generation[buf];
    return true;
}

/* The same address checks apply to direct writes and packet 5. A line
   owned by the partner is a valid write with no local destination. */
static bool v2_lfb_target(V2Card *c, unsigned off, bool write, uint16_t **dest)
{
    V2Surface s;
    uint32_t fmt = c->reg[V2_LFB_MODE/4];
    if (!v2_surface(c, &s) || (fmt & ~0xdfu) || (fmt & 0xc0) == 0xc0 ||
        ((fmt & 15) && (fmt & 15) != 15)) return false;
    unsigned x = (off >> 1) & 1023, y = (off - V2_LFB) >> 11;
    if (x + 1 >= s.width || y >= s.height) return false;
    if (y % s.step != s.phase) {
        *dest = NULL;
        return write;
    }
    unsigned buf = c->front ^ !!(fmt & (write ? 16 : 64)) ^ (write && c->pending);
    if (write ? (fmt & 15) == 15 : (fmt & V2_READ_Z) != 0) {
        if (s.words > V2_WORDS / 3) return false;
        buf = 2;
    }
    *dest = c->frame + v2_index(&s, buf, x, y);
    return true;
}

static inline void v2_lfb_store(V2Card *c, uint16_t *p, uint32_t value, unsigned pixels)
{
    p[0] = (uint16_t)value;
    p[1] = (uint16_t)(value >> 16);
    c->stores += 2;
    if (!(c->reg[V2_LFB_MODE/4] & 15)) {
        v2_count(c, V2_PIX_OUT, pixels);
        ++c->generation[c->front ^ !!(c->reg[V2_LFB_MODE/4] & 16) ^ c->pending];
    }
}

static bool v2_linear(V2Card *c, unsigned off, bool write, uint32_t *value)
{
    uint16_t *p;
    if (!v2_lfb_target(c, off, write, &p)) return false;
    if (!p) return true;
    if (write) v2_lfb_store(c, p, *value, 2);
    else *value = p[0] | ((uint32_t)p[1] << 16);
    return true;
}

static uint16_t *v2_tex_target(V2Card *c, unsigned off)
{
    unsigned unit = (off - V2_TEX) / V2_TMU_APERTURE;
    /* Square 256x256, level 0, two 16-bit texels per store. */
    if (unit >= 2 || (off & 0x1e0003) || v2_texel_bytes(c->mode[unit]) != 2 ||
        !v2_square_base(c->lod[unit])) return NULL;
    unsigned where = (c->texbase[unit] + ((off >> 1) & 65535)) & (V2_WORDS - 1);
    return &c->texture[unit][where];
}

// CVG §§5.101–106. Glide clears whole rows of tiles with the SGRAM
// command, then uses fastfill for sub-tile edges. A column spans 64 bits.
// Only entire rows map contiguously to the linear backing store.
static bool v2_sgram_fill(V2Card *c, uint32_t cmd)
{
    V2Surface s;
    if (cmd != 0x80000003u || !v2_surface(c, &s)) return false;
    uint32_t dest = c->reg[V2_BLT_DST/4], size = c->reg[V2_BLT_SIZE/4];
    if ((dest & 0xffff) || (size & 0xffff) != 511) return false;
    unsigned start = (dest >> 16) * 2048, count = ((size >> 16) + 1) * 2048;
    if (start >= V2_WORDS || count > V2_WORDS - start ||
        ((c->reg[V2_INIT7/4] & V2_EN) && start + count > c->fifo.base / 2)) return false;
    unsigned row = s.stride * 32;
    if ((start % s.words) % row || count % row) return false;
    uint16_t color = (uint16_t)c->reg[V2_BLT_COLOR/4];
    for (unsigned i = 0; i < count; ++i) c->frame[start + i] = color;
    for (unsigned i = 0; i < 2; ++i)
        if (start < (i+1) * s.words && start + count > i * s.words) ++c->generation[i];
    return true;
}

static bool v2_issue(V2Card *c, unsigned off, uint32_t val)
{
#ifdef V2_BATCH
    if (v2_collect && off != V2_COLOR1 && off != V2_ZA && off != V2_FILL && off != V2_TRI &&
        !(off == V2_SWAP && val == 1)) return false;
#endif
    if (off & 3 || off >= 0x1000000) return false;
    if (off >= V2_TEX) {
        uint16_t *p = v2_tex_target(c, off);
        if (!p) return v2_store_mip(c, off, val);
        p[0] = (uint16_t)val;
        p[1] = (uint16_t)(val >> 16);
        c->downloads += 2;
        return true;
    }
    if (off >= V2_LFB) return v2_linear(c, off, true, &val);
    if (off & 0x300000) return false;
    unsigned chip = (off >> 10) & 15, reg = off & 1023;
    if (reg == V2_TEX_MODE || (reg >= V2_TEX_BASE && reg <= V2_TREX1)) {
        if (chip && !(chip & 6)) return false;
        for (unsigned i = 0; i < 2; ++i) {
            if (chip && !(chip & (2u << i))) continue;
            if (reg == V2_TEX_MODE) c->mode[i] = val;
            else if (reg == V2_TEX_BASE) c->texbase[i] = (val & 0x7ffff) * 4;
            else if (reg <= V2_BASE38) c->mipbase[i][(reg - V2_BASE1)/4] = (val & 0x7ffff) * 4;
            else c->trex[i][(reg - V2_TREX0) / 4] = val;
        }
        return true;
    }
    if (reg == V2_W || reg == V2_W + 32 || reg == V2_W + 64) {
        if (chip && !(chip & 7)) return false;
        if (!chip || (chip & 1)) c->fbi_w[(reg - V2_W) / 32] = (int32_t)val;
        if (!chip || (chip & 6)) c->reg[reg / 4] = val;
        return true;
    }
    if (reg == V2_TLOD || (reg >= V2_NCC0 && reg < V2_NCC1 + 48)) {
        if (chip && !(chip & 6)) return false;
        unsigned index = reg == V2_TLOD ? 0 : (reg - V2_NCC0) / 4;
        // Only table 0 I/Q aliases the palette. Bit 31 selects the
        // port; the register address supplies the low index bit.
        bool palette = index >= 4 && index < 12 && (val >> 31);
        if (!palette && index % 12 >= 4 && (val & 0xf8000000)) return false;
        for (unsigned i = 0; i < 2; ++i) {
            if (chip && !(chip & (2u << i))) continue;
            if (reg == V2_TLOD) c->lod[i] = val;
            else if (palette) c->palette[i][((val >> 23) & 254) | (index & 1)] = val & 0xffffff;
            else c->ncc[i][index/12][index%12] = val;
        }
        return true;
    }
    if (reg == 0x308) return !chip || (chip & 6); // tDetail
    if (chip && !(chip & 1))
        return (chip & 6) && (reg == 0x134 || reg == 0x138); // per-TMU chroma key/range (disabled)
    switch (reg) {
    case V2_NOP:
        if (val & 1) for (unsigned r = V2_PIX_IN; r <= V2_PIX_OUT; r += 4) c->reg[r/4] = 0;
        if (val & 2) c->reg[V2_TRI_OUT/4] = 0;
        return true;
    case V2_BLT_CMD: return v2_sgram_fill(c, val);
    case V2_BLT_DST: case V2_BLT_SIZE: case V2_BLT_COLOR:
    case V2_FOG: case V2_ALPHA: case V2_FOG_COLOR: case V2_STIPPLE: case V2_COLOR0:
    case 0x134: case 0x138: case V2_CLUT: break;
    case V2_FILL: return v2_draw(c, false, val);
    case V2_TRI: return v2_draw(c, true, val);
    case V2_SWAP:
        if (c->pending || val > 1) return false;
        if (val) c->pending = 1;
        else c->front ^= 1;
        return true;
    case V2_DAC: return v2_dac(c, val);
    case V2_INIT0: case V2_INIT1: case V2_INIT2: case V2_INIT3:
    case V2_INIT4: case V2_INIT5: case V2_INIT6: case V2_DIM:
    case V2_PORCH: case V2_HSYNC: case V2_VSYNC:
        if (!(c->pci & V2_PCI_INIT)) return false;
        if (reg == V2_INIT0 && (val & (V2_GFX_RESET | V2_FIFO_RESET))) {
            if (val & V2_GFX_RESET) c->pending = c->front = 0;
            if (c->host.used) memset(&c->host, 0, sizeof c->host);
        }
        if (reg == V2_INIT5) val = (val & ~V2_CABLE) | (c->reg[reg/4] & V2_CABLE);
        break;
    case V2_CLIP_X: case V2_CLIP_Y: case V2_FBZ: case V2_COLOR_PATH:
    case V2_LFB_MODE: case V2_COLOR1: case V2_ZA: break;
    default: {
        if (reg >= V2_FOG_TABLE && reg < V2_CMD_BASE) break;
        // Position followed by RGB, Z, A, S, T, W and their X/Y slopes.
        if (reg < V2_AX || reg >= V2_TRI) return false;
        break;
    }
    }
    c->reg[reg/4] = val;
    return true;
}

#include "fifo.h"
#include "direct.h"

static bool v2_put(V2Card *c, unsigned off, uint32_t val)
{
    if (off & 3 || off >= 0x1000000) return false;
    if (off == V2_INIT7 && (val & V2_EN) && c->host.used) return false;
    if (off == V2_INIT7 || (off >= V2_CMD_BASE && off <= V2_CMD_HOLES))
        return v2_fifo_control(c, off, val);
    if (c->reg[V2_INIT7/4] & V2_EN) {
        if (off >= V2_CMD && off < V2_LFB)
            return v2_fifo_write(c, off - V2_CMD, val);
        // The display relay and reset pins live outside the command stream.
        // Geometry and drawing state cannot bypass the packet parser.
        if (off < V2_CMD && off != V2_INIT0) return false;
    } else if (off < V2_LFB && !(off & 0x100000) &&
               (off & 1023) >= V2_AX && (off & 1023) <= 0x100 &&
               ((off & V2_CMD) || (off & 1023) >= 0x88)) {
        return v2_direct(c, off, val);
    }
    return v2_issue(c, off, val);
}

#include "posted.h"

static bool v2_get(V2Card *c, unsigned off, uint32_t *value)
{
    if (off & 3 || off >= V2_TEX || off == V2_CMD_BUMP) return false;
    if (off >= V2_LFB) return v2_linear(c, off, false, value);
    if (off >= 1024) return false; // v2_target_count already arbitrated this read
    if (off == V2_INIT2 && (c->pci & V2_DAC_REMAP)) {
        *value = c->dac.latch;
        return true;
    }
    *value = off ? c->reg[off/4] : v2_host_status(c);
    return true;
}

static bool v2_linked(const V2Card *a, const V2Card *b)
{
    return a->enabled && b->enabled && a->base && b->base && a->base != b->base &&
           !(a->pci & V2_PCI_SLAVE) && (b->pci & V2_PCI_SLAVE) &&
           (b->pci & V2_PCI_SNOOP) && (b->pci & 0xff000000u) == a->base &&
           (a->reg[V2_INIT1/4] & b->reg[V2_INIT1/4] & V2_SLI) &&
           (a->reg[V2_INIT2/4] & V2_SYNC) == V2_SYNC &&
           (b->reg[V2_INIT2/4] & V2_SYNC) == V2_SYNC &&
           (a->reg[V2_INIT6/4] & V2_MASTER) && !(b->reg[V2_INIT6/4] & V2_MASTER) &&
           a->reg[V2_DIM/4] == b->reg[V2_DIM/4] &&
           // The clock delays, output drivers and filtering are board-local.
           !((a->reg[V2_INIT1/4] ^ b->reg[V2_INIT1/4]) & (0x010000f0u | V2_VIDEO_RESET)) &&
           !((a->reg[V2_INIT6/4] ^ b->reg[V2_INIT6/4]) & (1u << 30)) &&
           !((a->reg[V2_INIT2/4] ^ b->reg[V2_INIT2/4]) & (511u << 11)) &&
           a->front == b->front && a->pending == b->pending;
}

/* Writes to the primary BAR are visible to an enabled snooping board.
   One board owns each read. Never combine two different PCI responses. */
static unsigned v2_target_count(const V2Card *cards, unsigned count, uint32_t address, bool write)
{
    unsigned mask = 0;
    uint32_t page = address & 0xff000000u;
    if (!page) return 0;
    // CVG linear reads on the shared aperture address the interleaved
    // display directly. Software locks a range once and copies consecutive
    // rows without switching PCI register ownership in between.
    if (!write && count == 2 && page == cards[0].base &&
        (address & 0xc00000u) == V2_LFB && v2_linked(cards, cards+1))
        return 1u << ((address >> 11) & 1u);
    for (unsigned i = 0; i < count; ++i) {
        const V2Card *c = cards + i;
        if (!c->enabled || !c->base) continue;
        if (c->base == page || ((c->pci & V2_PCI_SNOOP) && (c->pci & 0xff000000u) == page)) {
            // With PCI FIFO writes disabled, only a direct BAR write
            // programs the local clock, reset and video output drivers.
            if (write && c->base != page && !(c->pci & V2_PCI_FIFO) &&
                (address & 0xffffffu) >= V2_INIT4 && (address & 0xffffffu) <= V2_INIT6) continue;
            // Selection arbitrates reads on the shared aperture only. The
            // slave's own BAR is used to poll it while establishing SLI.
            if (!write && (!(c->pci & V2_PCI_SLAVE) || c->base != page) &&
                (c->reg[V2_INIT1/4] & V2_SLI) &&
                !!(c->pci & V2_PCI_SELECT) != !!(c->pci & V2_PCI_SLAVE)) continue;
            mask |= 1u << i;
        }
    }
    return mask;
}

#include "upload.h"

static inline unsigned v2_target(const V2Card *cards, uint32_t address, bool write)
{
    return v2_target_count(cards, 2, address, write);
}

static bool v2_vblank(V2Card *a, V2Card *b)
{
    if (b && !v2_linked(a, b)) return false;
    if (a->pending) {
        a->pending = 0;
        a->front ^= 1;
        if (b) {
            b->pending = 0;
            b->front ^= 1;
        }
        // Complete pending swaps on the same edge before accepting any
        // commands that draw to the next back buffer.
        if (a->host.used) v2_host_drain(a);
        if (b && b->host.used) v2_host_drain(b);
        if (a->reg[V2_INIT7/4] & V2_EN) (void)v2_fifo_drain(a);
        if (b && (b->reg[V2_INIT7/4] & V2_EN)) (void)v2_fifo_drain(b);
    }
    return true;
}

static inline bool v2_scanout(const V2Card *a, const V2Card *b, uint16_t *dest, unsigned capacity)
{
    V2Surface view;
    if (!v2_surface(a, &view) || view.width * view.height > capacity ||
        view.step != 1u + (b != NULL) || (b && !v2_linked(a, b))) return false;
    for (unsigned y = 0; y < view.height; ++y) {
        const V2Card *src = b && (y & 1) ? b : a;
        memcpy(dest + y * view.width, src->frame + v2_index(&view, src->front, 0, y),
               view.width * sizeof(*dest));
    }
    return true;
}
#endif
