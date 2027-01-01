// Integer and float formats. CPU, NT5 and MSL use the same wire codes
// and byte counts. The signed and DXT formats retain their original IDs.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS8_CHANNEL_CODE
#define RS8_CHANNEL_CODE(...) __VA_ARGS__
#endif
RS8_CHANNEL_CODE(
// Sampler bit in Stage.u. Keep the border in the high halves and
// ignore the bit on signed and mixed formats. See stream.h codes.
enum { RS8_SRGB_READ = 0x100, RS8_SRGB_CHANNELS_V = 0x800 };
static inline int rs8_srgb_format(unsigned format)
{
    return format == 5 || format == 6 || (format >= 10 && format <= 14);
}

enum {
    RS8_L8 = 18, RS8_A8, RS8_A4L4, RS8_R332,
    RS8_A8L8, RS8_A8332, RS8_X4444, RS8_L16,
    RS8_ABGR8, RS8_XBGR8,
    RS8_A2B10G10R10, RS8_G16R16, RS8_A2R10G10B10, RS8_ABGR16, RS8_CHANNEL_END
};
// Only negotiated D3D9 draws set Stage.v bit 11. Older drivers can
// request sRGB for an unsupported format and expect it to be ignored.
static inline int rs8_srgb_channels(unsigned f)
{
    return (f >= 1 && f <= 4) || (f >= RS8_L8 && f < RS8_CHANNEL_END && f != RS8_A8);
}
static inline int rs8_srgb_sampler(unsigned f, unsigned u, unsigned v)
{
    return (u & RS8_SRGB_READ) && (rs8_srgb_format(f) ||
           ((v & RS8_SRGB_CHANNELS_V) && rs8_srgb_channels(f)));
}

static inline unsigned rs8_channel_bytes(unsigned f)
{
    if (f < RS8_L8 || f >= RS8_CHANNEL_END) return 0;
    return f <= RS8_R332 ? 1u : f <= RS8_L16 ? 2u : f == RS8_ABGR16 ? 8u : 4u;
}

// Floating-point textures carry unclamped shader inputs. The three
// formats of each precision store R, RG or RGBA in memory order.
enum {
    RS8_R16F = 32, RS8_G16R16F, RS8_ABGR16F, RS8_R32F, RS8_G32R32F, RS8_ABGR32F, RS8_FLOAT_END
};
static inline unsigned rs8_float_bytes(unsigned f)
{
    if (f < RS8_R16F || f >= RS8_FLOAT_END) return 0;
    return f < RS8_R32F ? 2u << (f - RS8_R16F) : 4u << (f - RS8_R32F);
}
static inline int rs8_float_alpha(unsigned f)
{
    return f == RS8_ABGR16F || f == RS8_ABGR32F;
}

// Additional render targets in local memory. Reuse the format slots
// and row layout of the DDI 9 floating point targets. Keep the mask
// that bypasses colour clamping exclusive to actual floats.
static inline int rs8_unorm_target(unsigned f)
{
    return f >= RS8_A2B10G10R10 && f <= RS8_ABGR16;
}
// R5G6B5 uses the original texture code (1) when it is an offscreen
// attachment of a 32-bit display. Format 0 still follows the display.
static inline int rs8_target_565(unsigned f)
{
    return f == 1;
}
static inline unsigned rs8_target_bytes(unsigned f)
{
    if (rs8_target_565(f)) return 2;
    return rs8_unorm_target(f) ? rs8_channel_bytes(f) : rs8_float_bytes(f);
}
static inline int rs8_target_alpha(unsigned f)
{
    return rs8_unorm_target(f) ? f != RS8_G16R16 : rs8_float_alpha(f);
}

// Component index is RGBA. The upper word of ABGR16 holds blue
// and alpha. Only the low word exists for the other three formats.
static inline unsigned rs8_unorm_word_channels(unsigned f)
{
    return f == RS8_G16R16 || f == RS8_ABGR16 ? 2u : 4u;
}
static inline unsigned rs8_unorm_limit(unsigned f, unsigned channel)
{
    if (f == RS8_G16R16 || f == RS8_ABGR16) return 65535u;
    return channel == 3 ? 3u : 1023u;
}
static inline unsigned rs8_unorm_shift(unsigned f, unsigned channel)
{
    if (f == RS8_G16R16 || f == RS8_ABGR16) return channel * 16;
    if (f == RS8_A2R10G10B10 && channel < 3) return (2 - channel) * 10;
    return channel * 10;
}


// High-precision signed vectors. Keep all earlier wire numbers and
// never classify these formats as writable floating-point surfaces.
enum { RS8_A2W10V10U10 = 38, RS8_Q16W16V16U16, RS8_CXV8U8, RS8_SNORM_END };
static inline unsigned rs8_snorm_bytes(unsigned f)
{
    return f == RS8_A2W10V10U10 ? 4u : f == RS8_Q16W16V16U16 ? 8u : f == RS8_CXV8U8 ? 2u : 0u;
}

// A single ARGB palette follows the padded rows of level zero. Decode
// every index before filtering. A8P8 replaces the palette alpha.
enum { RS8_P8 = 42, RS8_A8P8, RS8_PALETTE_BYTES = 256 * 4 };
static inline unsigned rs8_index_bytes(unsigned f)
{
    return f == RS8_P8 ? 1u : f == RS8_A8P8 ? 2u : 0u;
}
static inline unsigned rs8_palette_color(unsigned f, unsigned pixel, unsigned entry)
{
    return f == RS8_A8P8 ? ((pixel & 0xff00u) << 16) | (entry & 0x00ffffffu) : entry;
}

// A 32-bit word holds two pixels. Only the first four codes are on
// the wire. After validation the D3D pixel shader path requests raw
// R/G/B bytes so that filtering preserves both integer and half steps.
enum { RS8_YUY2 = 44, RS8_UYVY, RS8_RGBG, RS8_GRGB, RS8_RAW_RGBG, RS8_RAW_GRGB };
static inline int rs8_pair_format(unsigned f)
{
    return f >= RS8_YUY2 && f <= RS8_GRGB;
}
static inline int rs8_raw_rgb(unsigned f)
{
    return f == RS8_RAW_RGBG || f == RS8_RAW_GRGB;
}
static inline unsigned rs8_program_format(unsigned f)
{
    return f == RS8_RGBG || f == RS8_GRGB ? f + (RS8_RAW_RGBG - RS8_RGBG) : f;
}
// Only in a ps_1_x binding. In ps_2_0 and later bit 29 denotes volume sampler 13.
enum { RS8_PS_RANGE_255 = 1u << 29 };

// Single-level depth comparisons are a distinct sampler operation.
// D24X8, D24X4S4 and D24S8 all store depth in the top 24 bits.
enum { RS8_SHADOW16 = 50, RS8_SHADOW24, RS8_SHADOW15, RS8_SHADOW32F, RS8_SHADOW24F, RS8_SHADOW32 };
static inline int rs8_shadow_format(unsigned f)
{
    return f >= RS8_SHADOW16 && f <= RS8_SHADOW32;
}
static inline int rs8_shadow_wide(unsigned f)
{
    return f == RS8_SHADOW24 || f == RS8_SHADOW32F || f == RS8_SHADOW24F || f == RS8_SHADOW32;
}

// Match the NT5 StretchRect path: convert studio-range BT.601 to bytes,
// then filter the RGB samples. The first column of a crop can be odd.
static inline unsigned rs8_yuv_byte(int v)
{
    return v <= 0 ? 0 : v >= 255*256 ? 255 : (unsigned)(v + 128) >> 8;
}
static inline unsigned rs8_yuv_rgb(unsigned y, unsigned cb, unsigned cr)
{
    int c = 298 * ((int)y - 16), u = (int)cb - 128, v = (int)cr - 128;
    return 0xff000000u | (rs8_yuv_byte(c + 409*v) << 16) |
           (rs8_yuv_byte(c - 100*u - 208*v) << 8) | rs8_yuv_byte(c + 516*u);
}
static inline unsigned rs8_422_color(unsigned pair, unsigned x, int uyvy)
{
    unsigned shift = uyvy ? 0 : 8;
    return rs8_yuv_rgb((pair >> ((shift ^ 8) + 16*(x & 1))) & 255u,
                       (pair >> shift) & 255u, (pair >> (shift + 16)) & 255u);
}

// D3DFORMAT names list the high byte first in each 16-bit word.
// RGBG: G0 R G1 B in memory. GRGB: R G0 B G1.
static inline unsigned rs8_pair_color(unsigned pair, unsigned x, unsigned f)
{
    if (f == RS8_YUY2 || f == RS8_UYVY)
        return rs8_422_color(pair, x, f == RS8_UYVY);
    unsigned shift = f == RS8_RGBG || f == RS8_RAW_RGBG ? 8u : 0u;
    unsigned g = (pair >> ((shift ^ 8u) + 16*(x & 1u))) & 255u;
    unsigned rb = pair >> shift;
    return 0xff000000u | ((rb & 255u) << 16) | (g << 8) | ((rb >> 16) & 255u);
}

// Convert an IEEE binary32 word to binary16 with round-to-nearest-even.
// Integer rounding preserves signed zero and subnormal texels on GPUs
// that flush half arithmetic. Keep the sign and payload of quiet NaNs.
static inline unsigned rs8_pack_half(unsigned v)
{
    unsigned sign = (v >> 16) & 0x8000u, e = (v >> 23) & 255u, m = v & 0x7fffffu;
    if (e == 255 && m) return sign | 0x7e00u | (m >> 13);
    if (e >= 143) return sign | 0x7c00u;
    if (e < 102) return sign;
    unsigned shift = 13;
    if (e < 113) {
        shift += 113 - e;
        m |= 0x800000u;
    }
    unsigned halfway = 1u << (shift - 1);
    unsigned rounded = (m + halfway - 1 + ((m >> shift) & 1)) >> shift;
    return sign | ((e > 112 ? (e - 112) << 10 : 0) + rounded);
}

// Wide texels scale the packed pitch in RS8Image. Preserve the layout
// and every value for existing formats, including block compression.
static inline unsigned rs8_pitch_shift(unsigned f)
{
    return f == RS8_ABGR32F ? 2u :
           f == RS8_G32R32F || f == RS8_ABGR16F || f == RS8_ABGR16 || f == RS8_Q16W16V16U16 ? 1u : 0u;
}

// A8 has zero RGB. Luminance is broadcast to RGB. Undefined alpha
// is one. L16 stays in floating point until the final colour write.
static inline unsigned rs8_channel_argb(unsigned v, unsigned f)
{
    switch (f) {
    case RS8_A8: return v << 24;
    case RS8_L8: return 0xff000000u | (v * 0x010101u);
    case RS8_A8L8: return ((v & 255u) * 0x010101u) | (v << 16 & 0xff000000u);
    case RS8_A4L4: return ((v & 15u) * 0x111111u) | ((v >> 4) * 0x11000000u);
    case RS8_X4444: return 0xff000000u | ((((v & 0xf00u) << 8) | ((v & 0xf0u) << 4) | (v & 15u)) * 17u);
    case RS8_R332:
    case RS8_A8332: {
        unsigned r = (((v >> 5) & 7u) * 255u + 3u) / 7u;
        unsigned g = (((v >> 2) & 7u) * 255u + 3u) / 7u;
        unsigned a = f == RS8_R332 ? 255u : v >> 8;
        return (a << 24) | (r << 16) | (g << 8) | ((v & 3u) * 85u);
    }
    default:
        return (f == RS8_ABGR8 ? v & 0xff000000u : 0xff000000u) |
               ((v & 255u) << 16) | (v & 0xff00u) | ((v >> 16) & 255u);
    }
}
)
#undef RS8_CHANNEL_CODE
