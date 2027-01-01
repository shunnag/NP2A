// Private fixed-function extension of the RS PCI pair. Bytes in guest
// memory are valid only during a synchronous command. No host pointers.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "channels8.h"

// Bit 31 of cards requests independent shading for each Glide
// sample. On an H5 chain, bit 30 selects the four-chip 8x grid
// with the same four-bit T-buffer mask as a 4x chain.
#define RS8_GLIDE_SS (1u << 31)
#define RS8_GLIDE_EIGHT (1u << 30)
#define RS8_GLIDE_SS2 RS8_GLIDE_SS

// Bit 29 of cards selects D32F_LOCKABLE in the existing 32-bit
// transfer plane. Old hosts reject the card count before drawing.
#define RS8_FLOAT_DEPTH (1u << 29)
// Bit 28 selects a non-lockable 20e4 surface with eight stencil bits.
// The 32-bit transfer and the low stencil byte are shared with D24S8.
#define RS8_D24FS8 (1u << 28)
// D32 stores all 32 bits as normalized depth. The format flags
// are mutually exclusive and do not overlap the nine-sample mask.
#define RS8_D32 (1u << 27)

// Bit 31 of op selects a 16-bit Z/S surface, independent of cards.
// The transfer layout is D16. Only the draw and clear distinguish it.
#define RS8_D15S1 (1u << 31)

enum {
    RS8_COMMAND = 0x38445352, RS8_VERSION = 0x10000, RS8_VERSION_XRGB = 0x10001,
    RS8_VERSION_AA565 = 0x10002, // hidden multisample target on XRGB, never scanout
    RS8_PROBE = 0, RS8_CLEAR, RS8_DRAW, RS8_END, RS8_TARGET_PROBE = 24, RS8_POINT_PROBE,
    RS8_SKIN_PROBE, RS8_SCISSOR_PROBE, RS8_PS13_PROBE, RS8_PS14_PROBE, RS8_PS14_DRAW,
    RS8_CASCADE6, RS8_VS20_PROBE, RS8_NPOT_PROBE,
    RS8_PS20_PROBE, RS8_PS20_DRAW, RS8_OUTPUT_PROBE, RS8_OUTPUT9_PROBE, RS8_CASCADE8,
    // Draw modifier. Without it, the rectangle may be stale from an
    // earlier clear, including on every driver through 0.7.13.
    RS8_SCISSOR = 0x100, RS8_GATHER = 0x200,
    RS8_SEPARATE_FOG = 0x400, RS8_FVF_FOG = 0x2000, RS8_FOG_FACTOR = 2,
    // Only for already transformed DDI 9 vertices. The runtime can
    // send float colours even with fixed-function pixel processing.
    RS8_FVF_DIFFUSE4 = 0x1000, RS8_FVF_SPECULAR4 = 0x8000,
    RS8_SHADE_PERSPECTIVE = 6, // DDI 9 Gouraud with COLORPERSPECTIVE
    RS8_OUTPUT = 0x800, RS8_OUTPUT9 = 0x1000, RS8_D24S8 = 0x2000,
    // Preserve target alpha on a 32-bit offscreen draw or clear.
    // The display format and the layout of both planes stay unchanged.
    RS8_ARGB = 0x4000, RS8_SRGB_WRITE = 0x8000,
    RS8_USER_CLIP = 0x10000, RS8_USER_PLANES = 6,
    // A successful counted draw returns its sample count in the input
    // address register (0x34). The next packet always supplies a new address.
    RS8_COUNT_SAMPLES = 0x20000,
    RS8_MRT = 0x40000, RS8_TARGET_COUNT = 4,
    // Optional integrated target. Clear always resets every sample.
    // Draws select samples independently of the coverage toggle.
    RS8_AA2 = 0x80000, RS8_AA4 = 0x100000, RS8_AA_CENTER = 0x200000,
    // Decoded on the host only. Never accept both count bits on the wire.
    RS8_H5_AA8 = RS8_AA2 | RS8_AA4,
    RS8_AA_SHIFT = 22, RS8_AA_MASK = 15u << RS8_AA_SHIFT,
    // Nine samples need a wider enable mask. Only in this mode, bits
    // 16..24 of cards carry the mask (zero on clears). The integrated
    // adapter is always a single card. No existing packet changes size.
    RS8_AA9 = 1u << 30, RS8_AA9_SHIFT = 16, RS8_AA9_MASK = 511u << RS8_AA9_SHIFT,
    RS8_AA = RS8_AA2 | RS8_AA4 | RS8_AA_CENTER | RS8_AA_MASK | RS8_AA9,
    RS8_GLIDE_FOG = 1u << 26, RS8_FOG_FBI = 0x400, RS8_FOG_PREFOG = 0x800,
    RS8_TABLE_FOG = 1u << 27, RS8_FOG_PIXEL = 8, RS8_FOG_W = 4,
    RS8_CLIP_TL = 1u << 28, // DDI 9 post-transform Z clip before bias, depth and stencil
    RS8_FLOAT_TARGETS = 1u << 29, // RS8OutputFP9 on draw, targets + formats on clear
    RS8_POINT_PLANES = 2, // bit 1 of RS8PointState.scale, independent of distance attenuation
    RS8_STREAMS = 8, RS8_FIELDS = 16,
    RS8_SINGLE = 1, RS8_STRIP, RS8_FAN, RS8_POINTS,
    RS8_LINES, RS8_LINE_STRIP, RS8_LINES_LAST, RS8_LINE_STRIP_LAST, RS8_MAX_POINT_SIZE = 256,
    // Combine with SINGLE, STRIP or FAN. The original topology and
    // orientation are needed for clipping, culling and slope bias.
    RS8_FILL_POINT = 16, RS8_FILL_WIRE = 32,
    // TRIANGLEFAN_IMM carries the 32-bit perimeter mask in index_stride.
    RS8_WIRE_FAN = 64 | RS8_FAN,
    // Optional bit in the topology. Consumed before decoding ranges.
    RS8_LINE_AA = 128,
    // Internal material marker after culling. Never accepted on the wire.
    RS8_SMOOTH_CULL = 4,
    RS8_BUMP = 22, RS8_BUMP_LUMINANCE, RS8_DOT3,
    RS8_565 = 1, RS8_X1555, RS8_1555, RS8_4444, RS8_X8888, RS8_8888,
    RS8_V8U8, RS8_L6V5U5, RS8_X8L8V8U8,
    RS8_DXT1, RS8_DXT2, RS8_DXT3, RS8_DXT4, RS8_DXT5,
    // DP2 records use a 16-bit count, not a 16-bit byte length.
    // A list can carry three WORD indices and a WORD of edge flags
    // per triangle. A DDI 9 list can instead carry three DWORDs.
    // Keep the WORD span and the staged mesh limit independent of
    // the largest addressable DWORD index.
    RS8_MAX_COMMAND = 1024 * 1024, RS8_MAX_PRIMITIVES = 65535,
    RS8_MAX_VERTICES = 65536, RS8_MAX_STRIDE = 256,
    RS8_INDEX32_VERTICES = 262144, RS8_MAX_INDICES = RS8_MAX_PRIMITIVES * 12,
    RS8_LODS = 9, RS8_LARGE_LODS = 12, RS8_WIDE_LODS = 13,
    RS8_HANDLES = 4096, RS8_TEXTURE_MAX = 4096,
    RS8_TEXTURE_PITCH = 4 * RS8_TEXTURE_MAX
};

// Keep the triangle encodings intact for older drivers. The latter
// two line modes include the terminal sample (D3DRS_LASTPIXEL).
static inline unsigned rs8_is_line(unsigned kind)
{
    return kind >= RS8_LINES && kind <= RS8_LINE_STRIP_LAST;
}

static inline unsigned rs8_polygon_fill(unsigned kind)
{
    if (kind == RS8_WIRE_FAN) return RS8_FILL_WIRE;
    unsigned mode = kind & ~3u;
    return (kind & 3u) && (mode == RS8_FILL_POINT || mode == RS8_FILL_WIRE) ? mode : 0;
}

// RS8_GATHER selects a descriptor in the NT driver instead of a user
// vertex buffer. Each source is a separate, pinned user span starting
// at MinIndex. The low part of count gives the number of fields
// concatenated into the packet stride. For fixed-function tweening,
// one or two additional FLOAT3 fields follow, position before normal.
// They never change the output FVF or occupy space in the snapshot.
enum { RS8_TWEEN_POSITION = 0x100, RS8_TWEEN_NORMAL = 0x200,
       RS8_TWEEN_MASK = RS8_TWEEN_POSITION | RS8_TWEEN_NORMAL };
static inline unsigned rs8_tween_fields(unsigned flags)
{
    return !!(flags & RS8_TWEEN_POSITION) + !!(flags & RS8_TWEEN_NORMAL);
}

typedef struct { unsigned base, bytes, stride; } RS8Source;
typedef struct { unsigned stream, offset, size; } RS8Field;
typedef struct {
    unsigned count;
    RS8Source source[RS8_STREAMS];
    RS8Field field[RS8_FIELDS];
} RS8Gather;
_Static_assert(sizeof(RS8Gather) <= 4096, "RS3D stream descriptor");

// Each mip level is a separate DirectDraw allocation. A single
// chain uses one format and halves both dimensions down to 1.
typedef struct {
    unsigned width, height, format, levels;
    unsigned offset[RS8_LODS];
    union {
        unsigned pitch[RS8_LODS];
        // Retain the 512/1024 layout. Addresses 9 and 10 immediately follow
        // offset[], 12 halfword strides use six words, and the address for
        // level 11 occupies the last free word. Metal uses the same indices.
        struct {
            unsigned tail[2];
            unsigned short pitch[RS8_LARGE_LODS];
            unsigned last;
        } large;
        // Only a 4096 edge needs a thirteenth level. Preserve all
        // thirteen addresses, including unrelated DirectDraw surfaces.
        // Store 1..4096 units of max(4, bytes per texel), minus one.
        struct {
            unsigned tail[4];
            unsigned char low[13], high[7];
        } full;
    };
} RS8Image;

_Static_assert(sizeof(RS8Image) == 88 && sizeof(unsigned short) == 2, "RS3D image layout");
static inline int rs8_large(const RS8Image *s)
{
    return (s->width | s->height) >= 512;
}
static inline int rs8_full(const RS8Image *s)
{
    return (s->width | s->height) >= 4096;
}
static inline unsigned rs8_level_limit(const RS8Image *s)
{
    return rs8_full(s) ? RS8_WIDE_LODS : rs8_large(s) ? RS8_LARGE_LODS : RS8_LODS;
}
static inline unsigned rs8_offset_at(const RS8Image *s, unsigned i)
{
    if (i < RS8_LODS) return s->offset[i];
    if (rs8_full(s)) return s->full.tail[i - RS8_LODS];
    return i == RS8_LARGE_LODS - 1 ? s->large.last : s->large.tail[i - RS8_LODS];
}
static inline unsigned rs8_pitch_at(const RS8Image *s, unsigned i)
{
    if (rs8_full(s)) {
        unsigned hi = (s->full.high[i >> 1] >> (4 * (i & 1))) & 15;
        return (1 + s->full.low[i] + (hi << 8)) << (2 + rs8_pitch_shift(s->format));
    }
    return rs8_large(s) ? (unsigned)s->large.pitch[i] << rs8_pitch_shift(s->format) : s->pitch[i];
}
static inline void rs8_assign_offset(RS8Image *s, unsigned i, unsigned address)
{
    if (i < RS8_LODS) s->offset[i] = address;
    else if (rs8_full(s)) s->full.tail[i - RS8_LODS] = address;
    else if (i == RS8_LARGE_LODS - 1) s->large.last = address;
    else s->large.tail[i - RS8_LODS] = address;
}
static inline int rs8_append_level(RS8Image *s, unsigned address, unsigned pitch)
{
    unsigned i = s->levels;
    unsigned shift = rs8_pitch_shift(s->format);
    if (i >= rs8_level_limit(s) || pitch > ((unsigned)RS8_TEXTURE_PITCH << shift)) return 0;
    if (rs8_large(s)) {
        if (pitch & ((1u << shift) - 1)) return 0;
        pitch >>= shift;
    }
    if (rs8_full(s)) {
        if (!pitch || (pitch & 3)) return 0;
        unsigned code = (pitch >> 2) - 1;
        s->full.low[i] = (unsigned char)code;
        if (i & 1) s->full.high[i >> 1] |= (unsigned char)((code >> 8) << 4);
        else s->full.high[i >> 1] = (unsigned char)(code >> 8);
    } else if (rs8_large(s)) s->large.pitch[i] = (unsigned short)pitch;
    else s->pitch[i] = pitch;
    rs8_assign_offset(s, i, address);
    ++s->levels;
    return 1;
}

typedef struct {
    unsigned color, color1, color2, alpha, alpha1, alpha2;
    unsigned u, v, mag, min, mip, coord;
} RS8Stage;

// The upper nibble is negotiated independently of TEXCOORDINDEX.
// The fixed-size packet and the generated-coordinate selector are unchanged.
static inline unsigned rs8_coord_index(unsigned coord) { return coord & 0x0fffffffu; }
static inline unsigned rs8_wrap_flags(const RS8Stage *s) { return s->coord >> 28; }
static inline void rs8_set_wrap(RS8Stage *s, unsigned flags)
{
    s->coord = rs8_coord_index(s->coord) | ((flags & 15u) << 28);
}

// Keep the original stage and draw packet sizes. The low bytes of
// ARG1/ARG2 still hold the public arguments. ARG0, RESULTARG and the
// per-stage ARGB colour live in their otherwise unused upper bits.
enum { RS8_TEMP_RESULT = 0x4000, RS8_MULTIPLYADD = 25, RS8_LERP = 26 };

static inline int rs8_ternary(unsigned op)
{
    return op == RS8_MULTIPLYADD || op == RS8_LERP;
}

static inline int rs8_argument(unsigned a)
{
    return !(a & ~0x3fu) && (a & 15) <= 6; // DIFFUSE through CONSTANT
}

static inline int rs8_uses_constant(const RS8Stage *t)
{
    return (t->color1 & 15) == 6 || (t->color2 & 15) == 6 ||
           (t->alpha1 & 15) == 6 || (t->alpha2 & 15) == 6 ||
           ((t->color1 >> 8) & 15) == 6 || ((t->alpha1 >> 8) & 15) == 6;
}

static inline void rs8_set_operands(RS8Stage *t, unsigned color0, unsigned alpha0, unsigned result,
                                    unsigned argb)
{
    t->color1 = (t->color1 & 255u) | (rs8_ternary(t->color) ? color0 << 8 : 0) |
                (result == 5 ? RS8_TEMP_RESULT : 0);
    t->alpha1 = (t->alpha1 & 255u) | (rs8_ternary(t->alpha) ? alpha0 << 8 : 0);
    t->color2 &= 255u;
    t->alpha2 &= 255u;
    if (rs8_uses_constant(t)) {
        t->color2 |= argb << 16;
        t->alpha2 |= argb & 0xffff0000u;
    }
}

static inline int rs8_operands_valid(const RS8Stage *t)
{
    unsigned c = (t->color1 & ~RS8_TEMP_RESULT) >> 8, a = t->alpha1 >> 8;
    return rs8_argument(t->color1 & 255u) && rs8_argument(t->color2 & 65535u) &&
           rs8_argument(t->alpha1 & 255u) && rs8_argument(t->alpha2 & 65535u) &&
           (rs8_ternary(t->color) ? rs8_argument(c) : c == 0) &&
           (rs8_ternary(t->alpha) ? rs8_argument(a) : a == 0) &&
           (!((t->color2 | t->alpha2) >> 16) || rs8_uses_constant(t));
}

#include "mip8.h"

// Keep the stage layout and the original WRAP and CLAMP words intact.
// BORDER shares its ARGB across the unused high halves of the two axes.
static inline void rs8_set_border(RS8Stage *s, unsigned argb)
{
    s->u &= 65535u;
    s->v &= 65535u;
    if ((s->u & 255u) == 4 || s->v == 4) {
        s->u |= argb << 16;
        s->v |= argb & 0xffff0000u;
    }
}

static inline void rs8_set_sampler(RS8Stage *s, unsigned argb, unsigned srgb)
{
    s->u = (s->u & ~RS8_SRGB_READ) | (srgb ? RS8_SRGB_READ : 0);
#if !defined(RS_XPDM_GUEST) || defined(RS_XPDM_DDI9)
    // Clear the bit from a preceding draw before checking for BORDER.
    s->v &= ~RS8_SRGB_CHANNELS_V;
    rs8_set_border(s, argb);
    if (srgb == 2) s->v |= RS8_SRGB_CHANNELS_V;
#else
    rs8_set_border(s, argb);
#endif
}

// The live DP2 stage can already carry an earlier bias. Rebuild its
// extension from the independently recorded state after each change.
static inline void rs8_set_levels(RS8Stage *s, unsigned bias, unsigned finest)
{
    s->mip &= 3u;
    s->u &= ~RS8_MIP_BITS;
    if (!(bias & 0x7fffffffu) && !finest) return;
    if (finest >= RS8_WIDE_LODS) finest = RS8_WIDE_LODS - 1;
    s->u |= RS8_MIP_EXT | (finest << 11) | ((bias & 3) << 9);
    s->mip |= bias & ~3u;
}

static inline void rs8_set_anisotropy(RS8Stage *s, unsigned degree)
{
    if (s->min < 3) return;
    if (!degree) degree = 1;
    s->min = 2 + (degree < RS8_MAX_ANISOTROPY ? degree : RS8_MAX_ANISOTROPY);
}

static inline int rs8_mip_valid(const RS8Stage *s)
{
    if (!(s->u & RS8_MIP_EXT)) return s->mip <= 3 && !(s->u & RS8_MIP_BITS);
    return rs8_max_mip(s->u) < RS8_WIDE_LODS && (s->mip & 0x7f800000u) != 0x7f800000u;
}

static inline int rs8_address_valid(const RS8Stage *s)
{
    unsigned u = s->u & 255u, v = s->v & (65535u ^ RS8_GLIDE_MIP_BITS);
#if !defined(RS_XPDM_GUEST) || defined(RS_XPDM_DDI9)
    if (v & RS8_SRGB_CHANNELS_V) {
        if (!(s->u & RS8_SRGB_READ) || (s->v & RS8_GLIDE_MIP_BITS)) return 0;
        v &= ~RS8_SRGB_CHANNELS_V;
    }
#endif
    unsigned glide = s->v & RS8_GLIDE_MIP_BITS;
    return u >= 1 && u <= 5 && v >= 1 && v <= 5 &&
           (!glide || (glide != RS8_GLIDE_MIP_BITS && (s->mip & 3) == 2)) &&
           (!(s->u & RS8_MIP_BITS) || (s->u & RS8_MIP_EXT)) &&
           (u == 4 || v == 4 || ((s->u | s->v) >> 16) == 0);
}

// A live colour stage may use just CURRENT, DIFFUSE, SPECULAR or
// TFACTOR. Do not sample a dummy image or require a UV for it. The
// runtime terminates the cascade if COLORARG1 is an absent texture.
// Keep the original DXT and no-texture codes stable on the wire.
enum { RS8_COLOR_ONLY = 15, RS8_Q8W8V8U8, RS8_V16U16 };
// MODULATE*_ADD* operate on RGB only. PREMODULATE (17) selects
// ARG1 here and changes CURRENT arguments at the following stage.
static inline int rs8_alpha_op(unsigned op)
{
    return op <= 17 || op == RS8_DOT3 || rs8_ternary(op);
}

static inline int rs8_color_op(unsigned op)
{
    return rs8_alpha_op(op) || (op >= 18 && op <= 21);
}

static inline int rs8_untextured_op(unsigned op, unsigned a, unsigned b)
{
    if (op <= 1) return 1;
    // BLENDTEXTUREALPHA and its premultiplied variant always need
    // the texel, even when neither selected argument references it.
    if (!rs8_color_op(op) || op == 13 || op == 15) return 0;
    if (rs8_ternary(op) && ((a >> 8) & 15) == 2) return 0;
    return (op == 3 || (a & 15) != 2) && (op == 2 || op == 17 || (b & 15) != 2);
}

static inline int rs8_untextured(const RS8Stage *t)
{
    return t->color > 1 && (t->color1 & 15) != 2 && rs8_alpha_op(t->alpha) &&
           rs8_untextured_op(t->color, t->color1, t->color2) &&
           rs8_untextured_op(t->alpha, t->alpha1, t->alpha2);
}

static inline int rs8_active(const RS8Image *image)
{
    return image->levels || image->format == RS8_COLOR_ONLY;
}

// A second sampler and combiner. Never extend the original wire packet
// in place. Older drivers submit exactly its 292 original bytes.
typedef struct {
    RS8Image image;
    RS8Stage stage;
} RS8Layer;

typedef struct {
    unsigned cull, shade, z, write_z, compare_z, bias;
    unsigned test, compare, reference, blend, source, destination;
    unsigned fog, fog_color, specular, factor, dither;
    RS8Stage stage;
} RS8Style;

typedef struct { unsigned left, top, right, bottom; } RS8Rect;

// RS8_TABLE_FOG changes style.fog from a boolean to a synchronous
// reference. The low two bits are the D3DFOGMODE, bit 2 selects W.
typedef struct { unsigned mode, start, end, density; } RS8PixelFog;
_Static_assert(sizeof(RS8PixelFog) == 16, "table fog layout");

static inline int rs8_eye_fog(unsigned fog)
{
    return (fog & (RS8_FOG_PIXEL | RS8_FOG_W)) == (RS8_FOG_PIXEL | RS8_FOG_W);
}

// RS8_OUTPUT9 carries a synchronous reference to this state instead
// of an inline mask. The depth states are IEEE 754 binary32 words.
typedef struct { unsigned channels, bias, slope, factor; } RS8Output9;

// Only on a negotiated RS8_OUTPUT9 draw to an ARGB surface. Three
// additional nibbles select the alpha operation and its two factors.
// Zero in all three keeps the original common blend equation.
static inline unsigned rs8_alpha_channels(unsigned op, unsigned src, unsigned dst)
{
    return (op << 8) | (src << 12) | (dst << 16);
}

static inline int rs8_blend_factor(unsigned value)
{
    return (value >= 1 && value <= 11) || value == 14 || value == 15;
}

// A D24S8 draw uses the extended output packet. A zero comparison
// disables the stencil test while preserving all eight stencil bits.
typedef struct {
    unsigned d24s8, func, fail, zfail, pass, reference, read_mask, write_mask;
} RS8Depth9;
// D24X4S4 uses the same physical plane. Tag only the per-draw copy
// of the write mask. A plain 0x0f mask still selects 8-bit arithmetic.
enum { RS8_STENCIL4 = 0x53340000u };
static inline RS8Depth9 rs8_stencil4(RS8Depth9 state)
{
    state.reference &= 15;
    state.read_mask &= 15;
    state.write_mask = RS8_STENCIL4 | (state.write_mask & 15);
    return state;
}
typedef struct { RS8Output9 output; RS8Depth9 depth; } RS8OutputDS9;
_Static_assert(sizeof(RS8OutputDS9) == 48, "D24S8 draw layout");

// Negotiated extension to RS8_OUTPUT9. Equations are raw float bits in
// world space (fixed function) or homogeneous clip space (vertex shader).
typedef struct {
    unsigned mask;
    unsigned equation[RS8_USER_PLANES][4];
} RS8Planes9;
typedef struct { RS8OutputDS9 state; RS8Planes9 planes; } RS8OutputClip9;
_Static_assert(sizeof(RS8OutputClip9) == 148, "user clipping draw layout");

// Additional colour surfaces live in the same local heap as RT0.
// A zero pitch unbinds a slot. The low four flag bits enable RGBA,
// bit 4 selects stored alpha. Only the draw may carry an alpha equation.
typedef struct { unsigned base, pitch, flags; } RS8ColorTarget9;
typedef struct {
    unsigned base, pitch, z, z_pitch;
    RS8ColorTarget9 extra[RS8_TARGET_COUNT - 1];
} RS8Targets9;
typedef struct { RS8OutputClip9 clip; RS8Targets9 targets; } RS8OutputMRT9;
_Static_assert(sizeof(RS8OutputMRT9) == 200, "multiple render target layout");

// The legacy packet is an exact prefix. A zero selects the display bit
// depth. A nonzero entry selects the RS8 floating-point texture format.
typedef struct {
    RS8OutputClip9 clip;
    RS8Targets9 targets;
    unsigned formats[RS8_TARGET_COUNT];
} RS8OutputFP9;
_Static_assert(sizeof(RS8OutputFP9) == 216, "floating render target layout");

// On a negotiated two-sided draw the low nibble of d24s8 remains
// one. The next four nibbles override just the test and operations
// on counterclockwise triangles. Both sides share masks and reference.
static inline unsigned rs8_two_sided(unsigned func, unsigned fail, unsigned zfail, unsigned pass)
{
    return 1u | (func << 4) | (fail << 8) | (zfail << 12) | (pass << 16);
}

typedef struct {
    unsigned version, size, op, cards;
    unsigned width, height;
    // Model draws use these clear fields for skin weights and an
    // optional table of additional world transforms.
    // For fixed XYZ without skinning or tweening, viewport_order can
    // instead request scaling before the vertex dot products.
    // Transformed Glide draws can reference 64 bytes here during
    // submission only. They never carry model-space blend weights.
    union { unsigned clear; unsigned weights; unsigned fog_table; unsigned viewport_order; };
    union { unsigned background; unsigned extra_world; unsigned tween_factor; };
    // RS8_OUTPUT stores channels inline. RS8_OUTPUT9 stores the guest
    // address of RS8Output9. In both cases the low four channel bits
    // select RGBA and bits 4..6 hold D3DBLENDOP (1..5).
    // After decoding a draw, bit 0 preserves winding and bit 1
    // expands bounds for samples. Bit 2 requests coverage alpha.
    union { unsigned clear_z; unsigned output; unsigned preserve_winding; };
    unsigned left, top, right, bottom;
    // Indexed streams may use a negative start (0u - minimum WORD index).
    union { unsigned vertices; unsigned clear_stencil; };
    unsigned bytes, stride, fvf;
    // On a colour clear, output shares a word with clear_z. Supply
    // RS8Targets9 separately so a combined colour/depth clear is atomic.
    union { unsigned indices; unsigned clear_targets; };
    unsigned index_stride, start, count, primitive;
    RS8Image image;
    RS8Style style;
} RS8Packet;

// Put the wide mask in the extension only during synchronous submission.
static inline unsigned rs8_sample_cards(unsigned op, unsigned cards, unsigned mask)
{
    if ((op & RS8_AA9) && (op & 255) != RS8_CLEAR)
        return cards | ((mask << RS8_AA9_SHIFT) & RS8_AA9_MASK);
    return cards;
}
// On XYZBn (never XYZRHW), the final beta slot may hold four
// matrix indices. In that case n includes the packed index slot.
enum {
    RS8_BETA_BYTES = 0x1000, RS8_BETA_COLOR = 0x8000,
    RS8_INDEXED_WEIGHTS = 0x100, RS8_WORLD_COUNT = 256,
    // This unused XYZ word can still hold a previous clear or XYZBn
    // weight count on older drivers. Accept only this exact marker.
    RS8_SCALE_MATRIX = 0x53434c45u
};

static inline unsigned rs8_index_format(unsigned fvf)
{
    unsigned kind = fvf & 15, tag = fvf & 0xf000;
    if ((kind & 1) || kind < 6 || kind > 12) return 0;
    return tag == RS8_BETA_BYTES || tag == RS8_BETA_COLOR ? tag : 0;
}

static inline unsigned rs8_beta_slots(unsigned fvf)
{
    if (rs8_index_format(fvf)) return ((fvf & 15) - 4) / 2;
    unsigned kind = fvf & 0xf00fu;
    return kind == 6 || kind == 8 || kind == 10 ? (kind - 4) / 2 : 0;
}
_Static_assert(sizeof(RS8Packet) == (22 + 22 + 29) * 4, "RS3D fixed packet layout");

// Keep the DDI 8 guest's descriptor checks and binary unchanged.
#if !defined(RS_XPDM_GUEST) || defined(RS_XPDM_DDI9)
#define RS8_TEXTURE_PAIRS 1
#endif

static inline unsigned rs8_pixel_bytes(unsigned format)
{
#ifdef RS8_TEXTURE_PAIRS
    if (rs8_pair_format(format)) return 2;
    if (rs8_shadow_format(format)) return rs8_shadow_wide(format) ? 4 : 2;
#endif
    if (format >= RS8_P8) return rs8_index_bytes(format);
    if (format >= RS8_A2W10V10U10) return rs8_snorm_bytes(format);
    if (format >= RS8_R16F) return rs8_float_bytes(format);
    if (format >= RS8_L8) return rs8_channel_bytes(format);
    if (format == RS8_Q8W8V8U8 || format == RS8_V16U16) return 4;
    if (format < RS8_565 || format > RS8_X8L8V8U8) return 0;
    return format == RS8_X8888 || format == RS8_8888 || format == RS8_X8L8V8U8 ? 4 : 2;
}

// DXT pitch is in bytes per 4x4 block row. Mips smaller than one
// block still reserve a whole block, even for a 1x1 tail.
static inline unsigned rs8_block_bytes(unsigned format)
{
    if (format < RS8_DXT1 || format > RS8_DXT5) return 0;
    return format == RS8_DXT1 ? 8 : 16;
}

static inline unsigned rs8_rows(unsigned format, unsigned height)
{
    return rs8_block_bytes(format) ? (height + 3) / 4 : height;
}

static inline int rs8_bump(unsigned op)
{
    return op == RS8_BUMP || op == RS8_BUMP_LUMINANCE;
}

static inline int rs8_matches_image(unsigned op, unsigned format)
{
    if (rs8_bump(op))
        return format >= (op == RS8_BUMP_LUMINANCE ? RS8_L6V5U5 : RS8_V8U8) && format <= RS8_X8L8V8U8;
#ifdef RS8_TEXTURE_PAIRS
    if (rs8_pair_format(format)) return 1;
#endif
    return (format >= RS8_565 && format <= RS8_8888) || rs8_block_bytes(format) ||
           rs8_channel_bytes(format) || rs8_float_bytes(format) || rs8_snorm_bytes(format) ||
           rs8_index_bytes(format);
}

static inline int rs8_extent(unsigned n)
{
    return n && n <= RS8_TEXTURE_MAX;
}

static inline int rs8_dimension(unsigned n)
{
    return rs8_extent(n) && !(n & (n - 1));
}

// Both Metal queues copy the same bytes that the CPU sampler can
// read. A palette update invalidates a cached snapshot like a texel edit.
static inline unsigned rs8_level_bytes(const RS8Image *s, unsigned level)
{
    unsigned h = s->height >> level;
    return rs8_pitch_at(s, level) * rs8_rows(s->format, h ? h : 1) +
           (!level && rs8_index_bytes(s->format) ? RS8_PALETTE_BYTES : 0);
}

// A system-memory upload carries just the indices. Only the device
// allocation holds a palette and can be used as a sampler descriptor.
static inline int rs8_image_layout(const RS8Image *s, unsigned first, unsigned end, int device)
{
    unsigned step = rs8_pixel_bytes(s->format), w = s->width, h = s->height;
    const unsigned block = rs8_block_bytes(s->format);
    if (block) step = block;
#ifdef RS8_TEXTURE_PAIRS
    if (rs8_shadow_format(s->format) && (!device || s->levels != 1 || w > 2048 || h > 2048)) return 0;
#endif
    if (!step || !rs8_extent(w) || !rs8_extent(h) || !s->levels || s->levels > rs8_level_limit(s))
        return 0;
    for (unsigned i = 0; i < s->levels; ++i) {
        unsigned base = rs8_offset_at(s, i), pitch = rs8_pitch_at(s, i);
        unsigned columns = block ? (w + 3) / 4 : w;
#ifdef RS8_TEXTURE_PAIRS
        if (rs8_pair_format(s->format)) {
            // Even the 1x1 mip owns a complete four-byte pair.
            if ((base | pitch) & 3u) return 0;
            columns += w & 1;
        }
#endif
        if (base < first || base > end || (base & ((block ? 4 : step) - 1)) || (pitch & (step - 1)) ||
            pitch < columns * step || pitch > ((unsigned)RS8_TEXTURE_PITCH << rs8_pitch_shift(s->format)) ||
            pitch * rs8_rows(s->format, h) > end - base) return 0;
        if (device && !i && rs8_index_bytes(s->format) &&
            (((base | pitch) & 3u) || RS8_PALETTE_BYTES > end - base - pitch * h)) return 0;
        if (w == 1 && h == 1 && i + 1 < s->levels) return 0;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
    }
    return 1;
}

static inline int rs8_image_valid(const RS8Image *s, unsigned first, unsigned end)
{
    return rs8_image_layout(s, first, end, 1);
}
