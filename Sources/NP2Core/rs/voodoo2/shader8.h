// One Metal lane owns both planes of a pixel. It runs all draws in
// original order, including failed alpha/Z comparisons and 565 rounding.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "glide8.h"
_Static_assert(RS8_GLIDE_ALPHA == 0x5805, "Metal auxiliary alpha mode");
_Static_assert(RS8_GLIDE_1555 == 0x47350000 && RS8_GLIDE_EQ565 == 0x47450000, "Metal Glide blending");
_Static_assert(RS8_GLIDE_2X2 == 0x47443232 && RS8_GLIDE_4X4 == 0x47443434, "Metal Glide dither modes");
_Static_assert(RS8_FOG_FBI == 0x400 && RS8_FOG_PREFOG == 0x800, "Metal Glide fog flags");
_Static_assert(RS8_GRID == 256, "Metal edge precision");
_Static_assert(RS8_STAT_BINS == 256 && RS8_STAT_EVENTS == 5 && RS8_PIXEL_STATS == 4194304 &&
               RS8_LEGACY_MSAA == (1u << 23) && RS8_POSITION_MASK == (8191u << 9),
               "Metal Glide statistics and sample position");
_Static_assert(RS8_SHADE_PERSPECTIVE == 6 && RS8_FOG_COLOR == 16, "Metal colour interpolation");
_Static_assert(RS8_CLIP_Z == 1u << 29, "Metal XYZRHW depth clip");
_Static_assert(RS8_SKIP_LAST == 1u << 31, "Metal line endpoint");
_Static_assert(RS8_565 == 1 && RS8_COLOR_ONLY == 15 && RS8_Q8W8V8U8 == 16 && RS8_V16U16 == 17, "Metal colour stage formats");
_Static_assert(RS8_DXT1 == 10 && RS8_DXT5 == 14 && RS8_8888 == 6, "Metal texture formats");
#define MSL8(...) @#__VA_ARGS__
_Static_assert(RS8_WIDE_TARGET == 32 && RS8_WIDE_DEPTH == 256 && RS8_PIXELS == 1048576 &&
               RS8_LARGE == 2048 && RS8_LARGE_PIXELS == 4194304, "Metal depth plane");
static NSString *const rs8_program = @"#include <metal_stdlib>\n"
    @"#pragma METAL fp contract(off)\n"
#define RS8_BLOCK_CODE(...) MSL8(__VA_ARGS__)
#include "block8.h"
#define RS8_ADDRESS_CODE(...) MSL8(__VA_ARGS__)
#include "address8.h"
#define RS8_CHANNEL_CODE(...) MSL8(__VA_ARGS__)
#include "channels8.h"
    MSL8(typedef metal::float4 RS8Color;)
#define RS8_UNORM_CODE(...) MSL8(__VA_ARGS__)
#include "unorm8.h"
#define RS8_SNORM_CODE(...) MSL8(__VA_ARGS__)
#include "snorm8.h"
    MSL8(enum { RS8_GLIDE_1555 = 0x47350000, RS8_GLIDE_EQ565 = 0x47450000, RS8_GLIDE_ALPHA = 0x5805, RS8_SHADE_PERSPECTIVE = 6, RS8_FOG_COLOR = 16, RS8_GLIDE_2X2 = 0x47443232, RS8_GLIDE_4X4 = 0x47443434 };)
#define V2_DITHER_CODE(...) MSL8(__VA_ARGS__)
#define V2_TABLE constant unsigned char
#include "../dither565.h"
#define V2_STIPPLE_CODE(...) MSL8(__VA_ARGS__)
#include "../stipple.h"
#define RS8_SRGB_CODE(...) MSL8(__VA_ARGS__)
#include "srgb8.h"
    MSL8(using namespace metal;)
#define RS8_MIP_CODE(...) MSL8(__VA_ARGS__)
#include "mip8.h"
    MSL8(
    constant uint pipelineKind [[function_constant(0)]];
    constant bool cachedProgram = (pipelineKind & 32u) != 0;
    constant uint variant = pipelineKind & 31u;
    constant bool diffuseOnly = variant == 7;
    constant bool tintARGB = variant == 12;
    constant bool directDXT5 = variant == 13;
    constant bool indexedPS14 = variant == 14;
    constant bool hasPS20 = variant == 15;
    constant bool indexedPS20 = variant == 16;
    constant bool legacyMSAA = variant == 17;
    constant bool usePS = variant == 5 || directDXT5 || indexedPS14 || hasPS20 || indexedPS20 || legacyMSAA;
    constant bool extendedFormat = variant == 1 || usePS || variant == 6 || variant == 8 || variant == 9 || variant == 11;
    constant bool baseOnly = variant == 2;
    constant bool rgb565 = variant == 3;
    constant bool levelZero = baseOnly || rgb565 || variant == 4;
    struct V { float x, y, z, rw; uint diffuse, secondary; float u, v, u1, v1, u2, v2, fogOrFar; };
    struct Face { V v[3]; ushort material, origin; float inverse, lod, lod1; uint lod2OrColors; int offset[3]; uint remainder; };
    static_assert(sizeof(V) == 52 && sizeof(Face) == 192, "projected face layout");
    struct Image { uint width, height, format, levels, offset[9], pitch[9]; };
    template<class I> inline bool activeStage(I &im) { return im.levels || im.format == 15; }
    struct Stage {
        uint color, color1, color2, alpha, alpha1, alpha2, u, v, mag, minFilter, mip, coord;
    };
    struct Style {
        uint cull, shade, z, writeZ, compareZ, bias;
        uint test, cmp, reference, blend, source, destination;
        uint fog, fogColor, specular, factor, dither;
        Stage t;
    };
    struct Output9 { uint channels, bias, slope, factor; };
    struct RS8Depth9 { uint d24s8, func, fail, zfail, pass, reference, read_mask, write_mask; };
    struct Material {
        Image image; Style s; Image second; Stage t1; Image third; Stage t2;
        float bump[6]; uint program, first, direct; Output9 output; RS8Depth9 depth;
        uint fogTable[16];
    };
    static_assert(sizeof(Material) == 624, "material layout");
    struct Region { uint left, top, width, height, cards, faces, tiled, features; uint4 scissor, targets, formats; uint stippled, stipple; };
    static_assert(sizeof(Region) == 96, "region layout");


    inline bool compare(uint op, uint a, uint b) {
        return ((op - 1) & (a < b ? 1u : a == b ? 2u : 4u)) != 0;
    }
    inline float4 rgba(uint c) {
        return float4((c >> 16) & 255, (c >> 8) & 255, c & 255, c >> 24) * (1.0f / 255);
    }
    inline float4 expand(uint p, uint f) {
        if (f == 1) {
            uint3 c = uint3(p >> 11, (p >> 5) & 63u, p & 31u);
            return float4(float3((c << uint3(3,2,3)) | (c >> uint3(2,4,2))), 255.0f) * (1.0f / 255);
        }
        if (f == 4)
            return float4(uint4((p >> 8) & 15, (p >> 4) & 15, p & 15, p >> 12) * 17u) * (1.0f / 255);
        uint3 c = uint3((p >> 10) & 31u, (p >> 5) & 31u, p & 31u);
        return float4(float3((c << 3) | (c >> 2)), f == 2 || p >= 32768 ? 255.0f : 0.0f) * (1.0f / 255);
    }
    inline uint encode(float4 color, uint2 p, uint dither) {
        uint3 c = uint3(saturate(color.rgb) * 255.0f + 0.5f);
        if (dither) {
            uint delta = v2_matrix(p.x, p.y, dither == RS8_GLIDE_2X2);
            c = (c * uint3(2,4,2) - c / 16u + c / uint3(128,64,128) + delta) / 16u;
        } else c >>= uint3(3,2,3);
        return (c.r << 11) | (c.g << 5) | c.b;
    }
    inline uint addressTexel(int p, int n, uint mode) {
        return uint(rs8_wrap(p, n, tintARGB || directDXT5 ? 1u : mode));
    }
    inline float4 texel(device const uchar *p, uint f) {
        if (extendedFormat && f >= RS8_R16F) {
            if (f == RS8_CXV8U8) return rs8_normal_uv(*(device const ushort *)p);
            if (f >= RS8_A2W10V10U10)
                return rs8_wide_snorm(*(device const uint *)p,
                                      f == RS8_Q16W16V16U16 ? *(device const uint *)(p + 4) : 0u, f);
            if (f == RS8_R16F) return float4(float(*(device const half *)p), 1, 1, 1);
            if (f == RS8_G16R16F) return float4(float2(*(device const packed_half2 *)p), 1, 1);
            if (f == RS8_ABGR16F) return float4(*(device const packed_half4 *)p);
            if (f == RS8_R32F) return float4(*(device const float *)p, 1, 1, 1);
            if (f == RS8_G32R32F) return float4(float2(*(device const packed_float2 *)p), 1, 1);
            return float4(*(device const packed_float4 *)p);
        }
        if (f >= RS8_L8) {
            uint n = rs8_channel_bytes(f);
            uint v = n == 1 ? *p : n == 2 ? *(device const ushort *)p : *(device const uint *)p;
            if (f >= RS8_A2B10G10R10)
                return rs8_wide_unorm(v, f == RS8_ABGR16 ? *(device const uint *)(p + 4) : 0u, f);
            if (f == RS8_L16) return float4(float3(float(v) * (1.0f / 65535)), 1);
            return rgba(rs8_channel_argb(v, f));
        }
        if (f == 16)
            return max(float4(*(device const char4 *)p) * (1.0f / 127), -1.0f);
        if (f == 17)
            return float4(max(float2(*(device const short2 *)p) * (1.0f / 32767), -1.0f), 1, 1);
        if (f >= 7) {
            uint v = f == 9 ? *(device const uint *)p : *(device const ushort *)p;
            uint bits = f == 8 ? 5 : 8, bias = 1u << (bits - 1), mask = bias * 2 - 1;
            int du = int((v & mask) ^ bias) - int(bias);
            int dv = int(((v >> bits) & mask) ^ bias) - int(bias);
            float scale = f == 8 ? 1.0f / 15 : 1.0f / 127;
            float l = f == 8 ? (v >> 10) * (1.0f / 63) : f == 7 ? 1.0f : ((v >> 16) & 255) * (1.0f / 255);
            return float4(max(-1.0f, float(du) * scale), max(-1.0f, float(dv) * scale), l, 1.0f);
        }
        if (f >= 5) return rgba(*(device const uint *)p | (f == 5 ? 0xff000000u : 0u));
        return expand(*(device const ushort *)p, f);
    }
    inline bool blockFormat(uint f) { return f >= 10 && f <= 14; }
    inline uint rs8_rows(uint f, uint h) { return blockFormat(f) ? (h + 3) / 4 : h; }
    inline float4 unpackTexel(device const uchar *p, uint f, uint pitch, uint x, uint y) {
        if (directDXT5) f = 14;
        if (variant == 9) f = 10;
        if (tintARGB || variant == 10 || (variant == 11 && f != 10))
            return rgba(*(device const uint *)(p + pitch * y + 4 * x));
        if (variant == 11) f = 10;
        if (rgb565) return expand(*(device const ushort *)(p + pitch * y + 2 * x), 1);
        if (!extendedFormat || !blockFormat(f)) {
            uint bytes = extendedFormat && f >= RS8_A2W10V10U10 ? rs8_snorm_bytes(f) :
                         extendedFormat && f >= RS8_R16F ? rs8_float_bytes(f) : f >= RS8_L8 ? rs8_channel_bytes(f) :
                         f == 5 || f == 6 || f == 9 || f > 15 ? 4 : 2;
            return texel(p + pitch * y + bytes * x, f);
        }
        uint bytes = f == 10 ? 8 : 16;
        device const uint *d = (device const uint *)(p + (x / 4) * bytes + (y / 4) * pitch);
        uint i = (y & 3) * 4 + (x & 3);
        if (f == 10) return rgba(rs8_decode_block(1, 0, 0, d[0], d[1], i));
        return rgba(rs8_decode_block(f - 9, d[0], d[1], d[2], d[3], i));
    }
    inline float4 readTexel(device const uchar *p, device const uint *table, uint f, uint pitch,
                            uint x, uint y, uint border, bool srgb) {
        if (!tintARGB && !directDXT5 && (x == ~0u || y == ~0u))
            return extendedFormat && rs8_raw_rgb(f) ? rs8_byte_rgb(border) : rgba(border);
        if (extendedFormat && (rs8_pair_format(f) || rs8_raw_rgb(f))) {
            uint pair = ((device const uint *)(p + y*pitch))[x/2];
            uint c = rs8_pair_color(pair, x, f);
            return rs8_raw_rgb(f) ? rs8_byte_rgb(c) : rgba(c);
        }
        if (extendedFormat && rs8_index_bytes(f)) {
            device const uchar *row = p + y * pitch;
            uint v = f == RS8_P8 ? row[x] : ((device const ushort *)row)[x];
            return rgba(rs8_palette_color(f, v, table[v & 255u]));
        }
        float4 c = unpackTexel(p, f, pitch, x, y);
        return srgb ? rs8_linear_texel(c, f) : c;
    }
    template<class I> inline uint imagePitch(I &im, uint level) {
        uint extent = im.width | im.height;
        bool full = extent >= 4096;
        uint pitch;
        if (full) {
            uint byte = 13 + (level >> 1);
            uint low = (im.pitch[4 + (level >> 2)] >> (8 * (level & 3))) & 255u;
            uint high = (im.pitch[4 + (byte >> 2)] >> (8 * (byte & 3) + 4 * (level & 1))) & 15u;
            pitch = (1 + low + (high << 8)) << 2;
        } else {
            pitch = extent >= 512 ? (im.pitch[2 + (level >> 1)] >> ((level & 1) * 16)) & 65535u : im.pitch[level];
        }
        if (extendedFormat && extent >= 512) pitch <<= rs8_pitch_shift(im.format);
        return pitch;
    }
    template<class I, class S>
    inline float4 fetchMip(device const uchar *ram, I &im, S &state,
                           float2 uv, uint level, bool linear, bool fiveBits = false) {
        int2 dim = max(int2(im.width, im.height) >> level, int2(1));
        float2 pos = uv * float2(dim) - (linear ? 0.5f : 0.0f);
        if (linear && fiveBits)
            pos = float2(rs8_five_bit_position(pos.x), rs8_five_bit_position(pos.y));
        int2 p = int2(floor(pos));
        bool full = (im.width | im.height) >= 4096;
        uint pitch = imagePitch(im, level);
        uint x = addressTexel(p.x, dim.x, state.u);
        uint y = addressTexel(p.y, dim.y, state.v);
        device const uchar *base = ram + (level < 9 ? im.offset[level] : im.pitch[!full && level == 11 ? 8 : level - 9]);
        device const uint *table = nullptr;
        if (extendedFormat && rs8_index_bytes(im.format))
            table = (device const uint *)(ram + im.offset[0] + imagePitch(im, 0) * im.height);
        uint border = rs8_border(state.u, state.v);
        bool srgb = !tintARGB && !directDXT5 && rs8_srgb_sampler(im.format, state.u, state.v);
        float4 a = readTexel(base, table, im.format, pitch, x, y, border, srgb);
        if (!linear) return a;
        uint right = addressTexel(p.x + 1, dim.x, state.u);
        uint below = addressTexel(p.y + 1, dim.y, state.v);
        float2 t = pos - float2(p);
        a += (readTexel(base, table, im.format, pitch, right, y, border, srgb) - a) * t.x;
        float4 b = readTexel(base, table, im.format, pitch, x, below, border, srgb);
        b += (readTexel(base, table, im.format, pitch, right, below, border, srgb) - b) * t.x;
        return a + (b - a) * t.y;
    }
    template<class I, class S>
    inline float4 filterMip(device const uchar *ram, I &im, S &state, float2 uv, RS8Mip p,
                            bool fiveBits = false) {
        if (abs(uv.x) >= 2048.0f) uv.x = rs8_reduce(uv.x, state.u);
        if (abs(uv.y) >= 2048.0f) uv.y = rs8_reduce(uv.y, state.v);
        float4 a = fetchMip(ram, im, state, uv, p.level, p.linear != 0, fiveBits);
        if (p.fraction == 0.f) return a;
        return a + (fetchMip(ram, im, state, uv, p.level + 1, p.linear != 0, fiveBits) - a) * p.fraction;
    }
    template<class I, class S>
    inline float4 filtered(device const uchar *ram, I &im, S &state,
                           float2 uv, float lod, bool fiveBits = false) {
        if (!im.levels) return float4(0);
        if (tintARGB || directDXT5) {
            if (abs(uv.x) >= 2048.f) uv.x -= floor(uv.x);
            if (abs(uv.y) >= 2048.f) uv.y -= floor(uv.y);
            uint level = lod > 0.f ? uint(min(lod, float(im.levels - 1)) + 0.5f) : 0u;
            return fetchMip(ram, im, state, uv, level, true, fiveBits);
        }
        RS8Mip p = rs8_choose_mip(state.u, state.v, state.mip, state.minFilter, state.mag,
                                  levelZero ? 0u : im.levels - 1, lod);
        float4 value = filterMip(ram, im, state, uv, p, fiveBits);
        return extendedFormat ? rs8_complete_sample(im.format, value) : value;
    }

    )
#define RS8_COMBINE_CODE(...) MSL8(__VA_ARGS__)
#include "combiner8.h"
    MSL8(
    typedef float2 RS8UV;
    struct RS8PSInstruction { uint op, dst, src[3]; };
    struct RS8PSProgram {
        uint count, addressing, coords, samples;
        RS8PSInstruction inst[44];
        uint writes_depth, phase14, address14, bump14;
    };
    struct RS8PSMap {
        Image face[6]; Stage stage; float bump[6];
        ushort depth, address_w;
        uint border, sampling;
    };
    struct RS8PSState {
        RS8PSProgram program;
        uint cubes, transform[2], model20;
        uint textureMatrices[2][16];
        RS8PSMap map[6];
        uint projection, legacy_steps;
        float4 constants[8];
    };
    enum { RS8_FIXED_WIDE = 3 };
    struct RS8PS20State {
        RS8PSState base;
        float4 constants[32];
        RS8PSMap extra[10];
        uint textureMatrices[2][16], transform[2], helpers, outputs;
        uint centroid[2];
        RS8PSInstruction inst[512];
        float4 high[192];

    };
    enum { RS8_PS2A_QUAD = 1u << 16, RS8_PS20_COLOR = 32, RS8_PS20_DEPTH, RS8_PS20_V, RS8_PS20_T = 36, RS8_PS20_C = 44 };
    enum { RS8_PS2F_REP = 4, RS8_PS2F_CALL = 4, RS8_PS2F_EXEC = 65535, RS8_PS2D_DEPTH = 24, RS8_PS2D_VARY = 256 };
    enum { RS8_PS30_EXEC = 65536, RS8_PS30_REL = 512, RS8_PS30_LOOP = 512,
           RS8_PS30_POS = 510, RS8_PS30_FACE = 511, RS8_PS30_INPUTS = 10, RS8_PS20_CONSTANTS = 32 };
    struct RS8PSUV { float4 t[10]; };
    struct RS8PSFace { RS8PSUV v[3]; float4 lod; };
    // Indexed draws receive interpolated quad values, while projected
    // triangles use the device-space overload in pixel_math14.h.
    inline float4 rs8_ps14_coord(thread const RS8PSUV *q, uint unit, float4, int, float4, uint lane) {
        return q[lane].t[unit];
    }
    static_assert(sizeof(RS8PSState) == 4864 && sizeof(RS8PS20State) == 24960 &&
                  sizeof(RS8PSFace) == 496, "pixel layout");
    // Match the CPU reciprocal before reducing perspective differences.
    // A one-bit change can cross a mip or RGB565 rounding boundary.
    inline float gradientReciprocal(float d) {
        float r = 1.f / d;
        return fma(fma(-r, d, 1.f), r, r);
    }
    template<class T> inline T projectedDivide(T numerator, float d) {
        T q = numerator / d;
        return fma(fma(-q, T(d), numerator), T(1.f / d), q);
    }
    )
#define RS8_GRADIENT(...) MSL8(__VA_ARGS__)
#define GRAD_MATH
#define GRAD_BITS(x) as_type<uint>(x)
#define GRAD_RECIP gradientReciprocal
#define GRAD_MAX max
#define GRAD_MIN min
#include "gradient8.h"
    MSL8(typedef float4 RS8Weights;)
#define RS8_SAMPLE_CODE(...) MSL8(__VA_ARGS__)
#define SAMPLE_MATH
#include "centroid8.h"
#define RS8_ANISO_CODE(...) MSL8(__VA_ARGS__)
#include "aniso8.h"
#define RS8_SMOOTH_CODE(...) MSL8(__VA_ARGS__)
#include "smooth_line8.h"
    MSL8(
    template<class I, class S>
    inline float4 filteredGrad(device const uchar *ram, I &im, S &s, float2 uv, float lod,
                               float4 gradient, float bias = 0.f, bool fiveBits = false) {
        if (!tintARGB && !directDXT5 && s.minFilter > 3 && im.levels) {
            RS8AnisoSpan span = rs8_aniso_span(gradient, im.width, im.height, s.minFilter - 2);
            if (span.taps > 1) {
                RS8Mip p = rs8_choose_mip(s.u, s.v, s.mip, 2, 2, levelZero ? 0u : im.levels - 1, span.lod + bias);
                float4 value = rs8_average_span(ram, im, s, uv, span, p);
                return extendedFormat ? rs8_complete_sample(im.format, value) : value;
            }
        }
        return filtered(ram, im, s, uv, lod + bias, fiveBits);
    }
    )
#define RS8_PIXEL_CODE(...) MSL8(__VA_ARGS__)
#define PS_MIN_FILTER(t) ((t).minFilter)
#define PS_DIVIDE projectedDivide
#define PS_DIRECT directDXT5
#define PS_COORD_TEMPLATE template<class CoordSource>
#define PS_COORD_SOURCE CoordSource
#define PS20_CALL(op) op
#define PS20_MIN min
#define PS20_MAX max
#define PS20_ABS abs
#define PS20_FLOOR floor
#define PS_SHARED device
#define PS_LOCAL thread
#define PS_MATH
#define PS_SPLAT(x) float4(x)
#define PS_LIMIT(x, lo, hi) clamp(x, lo, hi)
#define PS_ABS(x) abs(x)
#define PS_FILTER(ram, m, i, uv, lod, g, b) \
        filteredGrad(ram, (m)->face[i], (m)->stage, uv, lod, g, b, ((m)->sampling & RS8_FILTER_5) != 0)
#define PS_FILTER_MIP(ram, m, uv, p) filterMip(ram, (m)->face[0], (m)->stage, uv, p)
// The GPU runs pixel shaders. Vertex texture lookups run on the host.
#define PS_SLICE(ram, m, uv, level, linear, vs_sample) fetchMip(ram, (m)->face[0], (m)->stage, uv, level, (linear) != 0)
#define PS_RGBA rgba
#define PS_FLOOR floor
#define PS_PITCH(im) imagePitch(im, 0)
#define PS_FLOAT_BITS(word) as_type<float>(word)
#define RS8_H5_CODE(...) MSL8(__VA_ARGS__)
#include "glide_h5_math.h"
#include "pixel_math8.h"
#define RS8_BLEND_CODE(...) MSL8(__VA_ARGS__)
#define BLEND_SPLAT(v) float4(v)
#define BLEND_MIN min
#define BLEND_MAX max
#define BLEND_ABS abs
#define BLEND_RGBA rgba
#include "blend8.h"
#define RS8_DEPTH_CODE(...) MSL8(__VA_ARGS__)
#define DS_COMPARE compare
#include "depth9.h"
    MSL8(
    template<class M> inline float depthOffset(M &m) {
        return as_type<float>(m.output.bias) - float(as_type<int>(m.s.bias)) *
               (rs8_is_s1(m.depth) ? 1.f/32767 : m.depth.d24s8 ? 1.f/16777215 : 1.f/65535);
    }
    template<class M> inline uint encodeDepth(M &m, float z) {
        if (rs8_is_float_z(m.depth)) return rs8_z32f(z);
        if (rs8_is_z32u(m.depth)) return rs8_z32u(z);
        if (rs8_is_z20e4(m.depth)) return rs8_pack20e4(rs8_z32f(z));
        return rs8_is_s1(m.depth) ? rs8_z15(z) : m.depth.d24s8 ? rs8_z24(z) : rs8_z(z);
    }
    template<class M> inline uint depthRejection(M &m, uint z, thread uint &depth, bool back, uint features) {
        if (m.depth.d24s8) {
            RS8Depth9 ds = rs8_stencil_side(m.depth, back);
            uint refZ = rs8_depth_ref(z, m.s.z, m.s.bias);
            RS8DepthResult r = rs8_test_ds_ref(ds, depth, z, refZ, m.s.z ? m.s.compareZ : 0, m.s.writeZ);
            depth = r.value;
            // Event 5 counts an input without a Z, alpha or key failure.
            if ((features & 4194304u) && !r.stencil_passed) return 5;
            return r.passed ? 0 : 2;
        }
        if (m.s.z && m.s.writeZ) depth = z;
        return 0;
    }
    inline uint glidePack(float4 src) {
        uint4 v = uint4(saturate(src) * 255.f + .5f);
        return (v.x << 16) | (v.y << 8) | v.z | (v.w << 24);
    }
    template<class M> inline uint finishOutput(M &m, float4 src, uint dst, bool wide, uint2 xy, uint blend, uint factor) {
        auto &s = m.s;
        uint op = blend & 7;
        if (op && !wide && (s.dither == RS8_GLIDE_4X4 || s.dither == RS8_GLIDE_2X2)) {
            bool small = s.dither == RS8_GLIDE_2X2;
            uint c = glidePack(src);
            c = rs8_glide_blend(c, dst, s.source, s.destination, small ? 0u : v2_dither_sub(xy.x, xy.y));
            return rs8_color_write(blend, dst, v2_dither(c, xy.x, xy.y, small), false);
        }
        if (op) src = rs8_blend_result(blend, s.source, s.destination, src,
                                       wide ? rgba(dst | rs8_opaque_mask(blend)) : expand(dst, 1), factor);
        uint rgb;
        if (wide) {
            if (blend & RS8_POST_SRGB) src = rs8_srgb_output(src);
            uint4 v = uint4(saturate(src) * 255.f + .5f);
            rgb = (v.x << 16) | (v.y << 8) | v.z | ((v.w << 24) & ~rs8_opaque_mask(blend));
        } else rgb = encode(src, xy, s.dither);
        return rs8_color_write(blend, dst, rgb, wide);
    }
    template<class M> inline void finishExtended(M &m, float4 src, device uint *dst, uint f, uint blend) {
        if (blend & 7u)
            src = rs8_blend_result(blend, m.s.source, m.s.destination, src,
                                   texel((device const uchar *)dst, f), m.output.factor);
        if (rs8_unorm_target(f)) {
            for (uint i = 0; i < rs8_channel_bytes(f) / 4; ++i)
                dst[i] = rs8_unorm_word(dst[i], f, blend, src, i);
            return;
        }
        uint size = f >= RS8_R32F ? 4u : 2u;
        for (uint i = 0; i < rs8_float_bytes(f) / size; ++i) {
            if (blend & (8u << i)) continue;
            if (size == 4) dst[i] = as_type<uint>(src[i]);
            else ((device ushort *)dst)[i] = rs8_pack_half(as_type<uint>(src[i]));
        }
    }
    template<class M> inline uint finishColor(M &m, float4 src, uint dst, bool wide, uint2 xy) {
        return finishOutput(m, src, dst, wide, xy, m.s.blend, m.output.factor);
    }
    template<class T> inline int2 grid(T &v) {
        return int2(float2(v.x, v.y) * 256.0f);
    }
    inline int side(int2 d, int2 p, int offset) {
        return d.x * p.y - d.y * p.x + offset;
    }
    inline uint3 edgeTail(int3 e, uint low) {
        uint3 lo = uint3(low, low >> 9, low >> 18) & 511u;
        return (uint3(e) & 255u) * 256u + lo;
    }
    template<class F>
    inline RS8Footprint coarseGroup(F &f, uint2 xy, RS8Basis b, uint extent, bool affine, uint pass) {
        auto &v = f.v;
        float2 a(v[0].x, v[0].y), p(v[1].x, v[1].y), q(v[2].x, v[2].y);
        // Undo rs8_move_faces for the shared mip footprint only.
        if (pass) {
            RS8Offset sample = rs8_offset(pass);
            float2 shift = float2(sample.x, sample.y) * (1.f / 256.f);
            a += shift;
            p += shift;
            q += shift;
        }
        uint origin = f.origin ? f.origin & 3u : rs8_legacy_origin(a, p, q, extent);
        return rs8_coarse_group(origin, xy.x, xy.y, a, float4(v[0].rw, v[1].rw, v[2].rw, 0.f),
                                b.x1, b.y1, b.x2, b.y2, b.inverse, affine);
    }
    template<class F>
    inline float4 projectedSteps(F &f, float3 w, uint2 xy, RS8Basis b) {
        auto &v = f.v;
        return rs8_quad_steps(xy.x, xy.y, float4(w, 0.f), float4(v[0].rw, v[1].rw, v[2].rw, 0.f),
                              b.x1, b.y1, b.x2, b.y2, b.inverse);
    }
    template<class I, class S>
    inline bool varyingLod(I &im, S &s) {
        return rs8_lod_varies(im.levels, s.mip, s.minFilter, s.mag);
    }
    // Coverage and early depth tests can mask the other fragment in a
    // quad. Use the unmodified source footprint for both neighbour reads.
    template<class I, class S, class M>
    inline float4 bumpGradient(device const uchar *ram, I &im, S &s, M &m, uint2 xy,
                               float2 uv, float4 t, float lod, float4 source, float4 surface) {
        float2 u = uv + ((xy.x & 1) ? -source.xy : source.xy);
        float2 v = uv + ((xy.y & 1) ? -source.zw : source.zw);
        float4 across = filteredGrad(ram, im, s, u, lod, source);
        float4 down = filteredGrad(ram, im, s, v, lod, source);
        float4 matrix = float4(m.bump[0], m.bump[1], m.bump[2], m.bump[3]);
        return rs8_bump_gradient(surface, matrix, t, across, down, xy.x, xy.y);
    }
    // The compute path also counts PCI board events. The render path
    // runs exactly this depth, pixel-program and blend math in tile memory.
    template<class F, class M>
    inline uint shadeFragment(F &f, M &m,
                              device const uchar *ram, uint index, uint2 xy, constant Region &region,
                              thread uint &rgb, thread uint &depth, thread float4 *extra, thread uint &written, uint fp) {
        uint features = region.features;
        bool wide = (features & 32u) != 0;
        int2 p = int2(xy);
        auto &v = f.v;
        int2 a = grid(v[0]), b = grid(v[1]), c = grid(v[2]);
        int3 e = int3(side(c-b, p, f.offset[0]), side(a-c, p, f.offset[1]), side(b-a, p, f.offset[2]));
        if (any(e < 0)) return 0;
        if (f.remainder & (1u << 31)) {
            uint axis = (f.remainder >> 30) & 1u;
            if (p[axis] == ((a[axis] + 127) >> 8)) return 0;
        }
        // Both parts are exactly representable. Round just once,
        // as in the CPU conversion of each 64-bit edge to float.
        uint3 tail = edgeTail(e, f.remainder);
        float3 w = (float3(e >> 8) * 65536.f + float3(tail)) * f.inverse;
        auto &s = m.s;
        bool smooth = s.cull == 4u;
        RS8Basis basis = rs8_screen_basis(v[1].x-v[0].x, v[1].y-v[0].y,
                                          v[2].x-v[0].x, v[2].y-v[0].y, f.inverse * 65536.f, smooth);
        float coverage = 1.f;
        if (smooth) {
            RS8SmoothLine hit = rs8_smooth_line(a.x, a.y, b.x, b.y, c.x, c.y, p.x*256, p.y*256);
            if (hit.alpha == 0.f) return 0;
            coverage = hit.alpha;
            w = float3(1.f - hit.u, hit.u, 0.f);
        }
        device const RS8PSState *ps = usePS && m.program ?
            reinterpret_cast<device const RS8PSState *>(ram + (m.program - 1)) : nullptr;
        uint z = 0;
        // Clip before stencil, even with depth testing off or a shader
        // that writes its own depth. Coverage still uses the original
        // triangle, preserving the 2x2 helper quad across the new edge.
        if (f.remainder & (1u << 29)) {
            float p = rs8_depth_plane(v[0].z, v[1].z, v[2].z, w.x, w.y, w.z);
            if (p < 0.f || p > 1.f) return 0;
        }
        if (region.stippled && !((region.stipple >> v2_stipple_bit(xy.x, xy.y)) & 1u)) return 5;
        bool auxAlpha = s.z == RS8_GLIDE_ALPHA;
        if (s.z && !auxAlpha && !(ps && ps->program.writes_depth)) {
            float dz = depthOffset(m);
            if (m.output.slope)
                dz += as_type<float>(m.output.slope) * rs8_depth_slope(v[1].x - v[0].x, v[1].y - v[0].y,
                    v[2].x - v[0].x, v[2].y - v[0].y, v[1].z - v[0].z, v[2].z - v[0].z, f.inverse * 65536.f);
            bool farZ = (f.remainder & (1u << 28)) != 0;
            float plane = farZ
                ? rs8_depth_plane(v[0].fogOrFar, v[1].fogOrFar, v[2].fogOrFar, w.x, w.y, w.z)
                : rs8_depth_plane(v[0].z, v[1].z, v[2].z, w.x, w.y, w.z);
            z = rs8_is_float_z(m.depth) ? rs8_plane32f(plane, dz, farZ) :
                rs8_is_z32u(m.depth) ? rs8_plane32u(plane, dz, farZ) :
                rs8_is_z20e4(m.depth) ? rs8_pack20e4(rs8_plane32f(plane, dz, farZ)) :
                rs8_is_s1(m.depth) ? rs8_plane15(plane, dz, farZ) :
                farZ && m.depth.d24s8 ?
                rs8_far24_plane(v[0].fogOrFar, v[1].fogOrFar, v[2].fogOrFar, w.x, w.y, w.z, dz) :
                s.z <= 1 ? rs8_plane_depth(plane, dz, farZ, m.depth.d24s8) :
                m.depth.d24s8 ? rs8_glide_depth24(plane, s.z, s.bias) : rs8_glide_depth(plane, s.z, s.bias);
            if (!m.depth.d24s8 && !compare(s.compareZ, rs8_depth_ref(z, s.z, s.bias), depth)) {
                return 2;
            }
        }
        float3 pixel = w, sampleWeights = w;
        float4 interior = 0.f;
        uint pass = (hasPS20 || legacyMSAA) ? (features >> 9) & 8191u : 0u;
        bool fixedCenter = pass && (features & (1u << 23)) && (!ps || !ps->program.count);
        float4 hi, lo;
        if (pass) {
            RS8SampleEdge u = {e.x >> 8, int(tail.x), c.x-b.x, c.y-b.y};
            RS8SampleEdge t = {e.y >> 8, int(tail.y), a.x-c.x, a.y-c.y};
            RS8SampleEdge l = {e.z >> 8, int(tail.z), b.x-a.x, b.y-a.y};
            float4 rhw = float4(v[0].rw,v[1].rw,v[2].rw,1.f);
            RS8Interpolants sample = rs8_interpolants(u,t,l,pass,f.inverse,rhw);
            pixel = sample.center.xyz;
            w = fixedCenter ? pixel : sample.interior.xyz;
            if (hasPS20 && ps && ps->model20) {
                interior = sample.interior;
                if (v[0].rw != v[1].rw || v[1].rw != v[2].rw) interior *= rhw;
            }
            hi = sample.high;
            lo = sample.low;
        }
        // Clipping across the eye may extrapolate colors outside 0..1.
        // The optional plane is in normalized face order and already
        // incorporates flat shading and the independent fog ramp.
        bool plane = !m.third.levels && f.lod2OrColors;
        float4 d0, d1, d2, s0, s1, s2;
        if (plane) {
            auto c = reinterpret_cast<device const float4 *>(ram + f.lod2OrColors);
            d0 = c[0]; d1 = c[1]; d2 = c[2];
            s0 = c[3]; s1 = c[4]; s2 = c[5];
        } else {
            uint j = s.shade == 1 ? 0 : 1, k = j * 2;
            d0 = rgba(v[0].diffuse); d1 = rgba(v[j].diffuse); d2 = rgba(v[k].diffuse);
            s0 = rgba(v[0].secondary); s1 = rgba(v[j].secondary); s2 = rgba(v[k].secondary);
            if (s.shade == 1 && s.fog == 1) {
                s1.w = rgba(v[1].secondary).w;
                s2.w = rgba(v[2].secondary).w;
            }
        }
        // Match CPU replay when interpolation would perturb a constant.
        bool single = !plane && v[0].diffuse == v[1].diffuse && v[1].diffuse == v[2].diffuse;
        bool same = !plane && v[0].secondary == v[1].secondary && v[1].secondary == v[2].secondary;
        float4 src = single ? d0 : w.x*d0 + w.y*d1 + w.z*d2;
        float4 second = same ? s0 : w.x*s0 + w.y*s1 + w.z*s2;
        bool affine = v[0].rw == v[1].rw && v[1].rw == v[2].rw;
        bool perspectiveColor = !affine && s.shade == RS8_SHADE_PERSPECTIVE;
        if (perspectiveColor) {
            float2 t = rs8_color_weights(float4(w,0.f), float4(v[0].rw,v[1].rw,v[2].rw,0.f));
            src = rs8_color_at(t, d0, d1, d2);
            float ramp = second.w;
            second = rs8_color_at(t, s0, s1, s2);
            if (s.fog == 1) second.w = ramp;
        }
        if (fixedCenter) {
            src = saturate(src);
            second = saturate(second);
        }
        if (ps) {
            bool wide = hasPS20 && ps->model20 && ps->model20 != RS8_FIXED_WIDE;
            float4 weights = float4(pixel, 0.f);
            float4 step = float4(0.f);
            uint extent = rs8_mip_extent(ps->map[0].sampling);
            float4 helper = weights;
            if (extent && (!affine || ps->projection)) {
                RS8Footprint group = coarseGroup(f, xy, basis, extent, affine, pass);
                step = group.step;
                helper = group.weights;
            } else if (!affine || ps->program.phase14 || wide) step = projectedSteps(f, pixel, xy, basis);
            else step = rs8_affine_step(basis);
            if (!affine) weights *= float4(v[0].rw, v[1].rw, v[2].rw, 0.f);
            if (!extent && (ps->program.phase14 || wide || ps->projection || ps->legacy_steps)) {
                if (xy.x & 1) step.xy = -step.xy;
                if (xy.y & 1) step.zw = -step.zw;
            }
            float shaderDepth = 0.f;
            if (wide) {
                auto state = reinterpret_cast<device const RS8PS20State *>(ps);
                uint slots = (ps->program.count + 3u) & ~3u;
                auto uv = ps->model20 == 2 ? reinterpret_cast<device const RS8PSFace *>(state + 1) :
                                             reinterpret_cast<device const RS8PSFace *>(state->inst + slots);
                RS8PS20Steps colors = {};
                if (state->helpers) {
                    colors = rs8_ps20_colors(d1-d0, d2-d0, s1-s0, s2-s0,
                        basis.x1, basis.y1, basis.x2, basis.y2, basis.inverse, xy.x, xy.y);
                }
                if (state->helpers & RS8_PS2A_QUAD)
                    colors.corner = affine ? step.xy + step.zw :
                        rs8_quad_corner(xy.x, xy.y, weights, float4(v[0].rw, v[1].rw, v[2].rw, 0.f),
                                        basis.x1, basis.y1, basis.x2, basis.y2, basis.inverse);
                if (perspectiveColor && state->helpers && ps->model20 != 2)
                    rs8_ps20_perspective(&colors, step, s.fog == 1, d1-d0, d2-d0, s1-s0, s2-s0);
                if (ps->model20 == 2) {
                    colors.origin = float4(float2(xy), uv[index - m.first].lod.w, 0.f);
                    colors.phase = (xy.x & 1) | ((xy.y & 1) << 1);
                }
                colors.interior = interior;
                if (!rs8_ps20_shade(ram, state, uv + (index - m.first), weights, &src, second,
                                        !affine, step, &shaderDepth, colors, extra, &written, fp)) return 4;
            } else {
                auto uv = ps->model20 == RS8_FIXED_WIDE ?
                    reinterpret_cast<device const RS8PSFace *>(reinterpret_cast<device const RS8PS20State *>(ps)->inst) :
                    reinterpret_cast<device const RS8PSFace *>(ps + 1);
                if (!rs8_ps_fragment_group(ram, ps, uv + (index - m.first), weights, helper, &src,
                                           second, !affine, step, &shaderDepth, rs8_phase(xy.x, xy.y))) return 4;
            }

            if (s.z && ps->program.writes_depth) {
                z = encodeDepth(m, shaderDepth);
                if (!m.depth.d24s8 && !compare(s.compareZ, z, depth)) return 2;
            }
        } else if (activeStage(m.image) && s.t.color != 1) {
            w = pixel;
            float4 u0 = float4(v[0].u, v[0].v, v[0].u1, v[0].v1);
            float4 u1 = float4(v[1].u, v[1].v, v[1].u1, v[1].v1);
            float4 u2 = float4(v[2].u, v[2].v, v[2].u1, v[2].v1);
            float lod = f.lod, lod1 = f.lod1, lod2 = as_type<float>(f.lod2OrColors);
            float4 step = rs8_affine_step(basis);
            if (!affine) {
                bool vary0 = varyingLod(m.image, s.t);
                bool vary1 = !baseOnly && !tintARGB && varyingLod(m.second, m.t1);
                bool vary2 = !baseOnly && !tintARGB && varyingLod(m.third, m.t2);
                if (vary0 || vary1 || vary2) {
                    bool legacy = !m.program && rs8_mip_extent(m.direct);
                    step = legacy ? coarseGroup(f, xy, basis, rs8_mip_extent(m.direct), false, pass).step
                                  : projectedSteps(f, w, xy, basis);
                    if (vary0) lod = rs8_quad_lod(step, u0.xy, u1.xy, u2.xy, m.image.width, m.image.height, legacy);
                    if (vary1) lod1 = rs8_quad_lod(step, u0.zw, u1.zw, u2.zw, m.second.width, m.second.height, legacy);
                    if (vary2) lod2 = rs8_quad_lod(step, float2(v[0].u2, v[0].v2), float2(v[1].u2, v[1].v2),
                                                  float2(v[2].u2, v[2].v2), m.third.width, m.third.height, legacy);
                }
            }
            bool bump1 = !baseOnly && !tintARGB && (s.t.color == 22 || s.t.color == 23) &&
                         varyingLod(m.second, m.t1);
            bool bump2 = !baseOnly && !tintARGB && (m.t1.color == 22 || m.t1.color == 23) &&
                         varyingLod(m.third, m.t2);
            float4 g0 = 0.f, g1 = 0.f, g2 = 0.f;
            if (!tintARGB && (s.t.minFilter > 3 || bump1)) g0 = rs8_quad_gradient(step, u0.xy, u1.xy, u2.xy);
            if (!baseOnly && !tintARGB && (m.t1.minFilter > 3 || bump1 || bump2)) g1 = rs8_quad_gradient(step, u0.zw, u1.zw, u2.zw);
            if (!baseOnly && !tintARGB && (m.t2.minFilter > 3 || bump2))
                g2 = rs8_quad_gradient(step, float2(v[0].u2, v[0].v2), float2(v[1].u2, v[1].v2),
                                       float2(v[2].u2, v[2].v2));
            if (!affine) {
                u0 *= v[0].rw;
                u1 *= v[1].rw;
                u2 *= v[2].rw;
            }
            float4 uv = w.x * u0 + w.y * u1 + w.z * u2;
            if (affine && s.test && !smooth) {
                if (!pass) {
                    // Top-left exclusion encodes a zero remainder as 256.
                    // Carry a full tail so the split matches the CPU.
                    hi = float4(float3((uint3(e) >> 8) + (tail >> 16)) * 65536.f, 0.f);
                    lo = float4(float3(tail & 65535u), 0.f);
                }
                uv.xy = rs8_affine_uv(uv.xy, u0.xy, u1.xy, u2.xy, hi, lo, f.inverse);
                if (!baseOnly && !tintARGB && activeStage(m.second))
                    uv.zw = rs8_affine_uv(uv.zw, u0.zw, u1.zw, u2.zw, hi, lo, f.inverse);
            }
            if (!affine) {
                float d = w.x * v[0].rw + w.y * v[1].rw + w.z * v[2].rw;
                uv = projectedDivide(uv, d);
            }
            if (!m.program && m.direct == 1) {
                uv.xy = rs8_sprite_uv(float2(xy), u0.zw, v[0].u2);
                g0 = rs8_sprite_gradient(v[0].u2);
            } else uv.xy = rs8_constant_uv(uv.xy, float2(v[0].u, v[0].v), float2(v[1].u, v[1].v), float2(v[2].u, v[2].v));
            if (!baseOnly && !tintARGB && activeStage(m.second))
                uv.zw = rs8_constant_uv(uv.zw, float2(v[0].u1, v[0].v1), float2(v[1].u1, v[1].v1),
                                        float2(v[2].u1, v[2].v1));
            float4 diffuse = src, factor = rgba(s.factor), temp = 0.f;
            bool fiveBits = !m.program && (m.direct & RS8_FILTER_5);
            float4 t = filteredGrad(ram, m.image, s.t, uv.xy,
                                    rs8_mip_lod(s.t.v, lod, rs8_phase(xy.x, xy.y)), g0, 0.f, fiveBits);
            float light = 1.0f;
            if (tintARGB) {
                src = t * diffuse;
                if (s.t.alpha == 2) src.w = t.w;
                src = saturate(src);
            } else if (s.t.color == 22 || s.t.color == 23) {
                if (bump1) {
                    g1 = bumpGradient(ram, m.image, s.t, m, xy, uv.xy, t, lod, g0, g1);
                    lod1 = rs8_gradient_lod(g1, m.second.width, m.second.height);
                }
                uv.z += t.x * m.bump[0] + t.y * m.bump[2];
                uv.w += t.x * m.bump[1] + t.y * m.bump[3];
                if (s.t.color == 23) light = saturate(t.z * m.bump[4] + m.bump[5]);
            } else src = rs8_cascade(s.t, factor, diffuse, src, t, second, &temp, 0);
            if (!baseOnly && !tintARGB && activeStage(m.second)) {
                float4 other = filteredGrad(ram, m.second, m.t1, uv.zw,
                                            rs8_mip_lod(m.t1.v, lod1, rs8_phase(xy.x, xy.y)), g1, 0.f, fiveBits);
                other.rgb *= light;
                bool bump = m.t1.color == 22 || m.t1.color == 23;
                if (!bump) src = rs8_cascade(m.t1, factor, diffuse, src, other, second, &temp,
                                        m.second.levels ? rs8_premod(s.t) : 0u);
                if (activeStage(m.third)) {
                    float2 a2 = float2(v[0].u2, v[0].v2);
                    float2 b2 = float2(v[1].u2, v[1].v2);
                    float2 c2 = float2(v[2].u2, v[2].v2);
                    if (!affine) {
                        a2 *= v[0].rw;
                        b2 *= v[1].rw;
                        c2 *= v[2].rw;
                    }
                    float2 tc = w.x * a2 + w.y * b2 + w.z * c2;
                    if (affine && s.test && !smooth) tc = rs8_affine_uv(tc, a2, b2, c2, hi, lo, f.inverse);
                    if (!affine) {
                        float d = w.x * v[0].rw + w.y * v[1].rw + w.z * v[2].rw;
                        tc = projectedDivide(tc, d);
                    }
                    tc = rs8_constant_uv(tc, float2(v[0].u2, v[0].v2), float2(v[1].u2, v[1].v2),
                                        float2(v[2].u2, v[2].v2));
                    light = 1.0f;
                    if (bump) {
                        if (bump2) {
                            g2 = bumpGradient(ram, m.second, m.t1, m, xy, uv.zw, other, lod1, g1, g2);
                            lod2 = rs8_gradient_lod(g2, m.third.width, m.third.height);
                        }
                        tc.x += other.x * m.bump[0] + other.y * m.bump[2];
                        tc.y += other.x * m.bump[1] + other.y * m.bump[3];
                        if (m.t1.color == 23) light = saturate(other.z * m.bump[4] + m.bump[5]);
                    }
                    float4 tex = filteredGrad(ram, m.third, m.t2, tc, lod2, g2, 0.f, fiveBits);
                    tex.rgb *= light;
                    src = rs8_cascade(m.t2, factor, diffuse, src, tex, second, &temp,
                                      m.third.levels ? rs8_premod(m.t1) : 0u);
                }
            }
        }
        w = sampleWeights;
        if (coverage < 1.f) {
            src.w *= coverage;
            if (extra) for (uint k = 0; k < 3; ++k)
                if (written & (2u << k)) extra[k].w *= coverage;
        }
        if (s.test && !rs8_alpha_test(s.cmp, saturate(src.w), s.reference,
                                      !m.program && (m.direct & RS8_FILTER_5))) {
            return 3;
        }
        uint oldAlpha = 0u, prefog = 0u;
        bool five = !wide && rs8_is_1555(s.dither);
        bool eq = !wide && rs8_is_eq565(s.dither);
        if ((five || eq) && ((s.dither >> 6) & 15) == 15) prefog = glidePack(src);
        if (auxAlpha) {
            oldAlpha = depth;
            if ((s.bias >> 6) == 15) prefog = glidePack(src);
            if (s.writeZ) {
                uint a = uint(saturate(src.w) * 255.f + .5f);
                depth = eq ? v2_h5_alpha(s.dither, a, oldAlpha, (s.dither >> 14) & 3) :
                             v2_aux_alpha(s.bias, a, oldAlpha);
            }
        } else {
            uint reject = depthRejection(m, z, depth, (f.remainder & (1u << 27)) != 0, features);
            if (reject) return reject;
        }
        if (s.specular || s.fog) {
            if (s.specular) src.rgb = saturate(src.rgb + second.rgb);
            if (s.fog & 0x400u) {
                if (s.fog & 0x800u) prefog = glidePack(src);
                float plane = rs8_depth_plane(v[0].fogOrFar, v[1].fogOrFar, v[2].fogOrFar, w.x, w.y, w.z);
                uint amount = rs8_glide_density(s.fog, plane, m.fogTable);
                src.r = rs8_glide_fog_channel(s.fog, amount, src.r, s.fogColor >> 16);
                src.g = rs8_glide_fog_channel(s.fog, amount, src.g, s.fogColor >> 8);
                src.b = rs8_glide_fog_channel(s.fog, amount, src.b, s.fogColor);
            } else if (s.fog) {
                float3 fog = rgba(s.fogColor).rgb;
                float factor = s.fog == 2 ? saturate(w.x * v[0].fogOrFar + w.y * v[1].fogOrFar + w.z * v[2].fogOrFar) : second.w;
                if (s.fog & 8u) {
                    float zf = (f.remainder & (1u << 28))
                        ? 1.f - rs8_depth_plane(v[0].fogOrFar, v[1].fogOrFar, v[2].fogOrFar, w.x, w.y, w.z)
                        : rs8_depth_plane(v[0].z, v[1].z, v[2].z, w.x, w.y, w.z);
                    float rw = rs8_depth_plane(v[0].rw, v[1].rw, v[2].rw, w.x, w.y, w.z);
                    factor = rs8_pixel_fog(s.fog, m.fogTable[1], m.fogTable[2], m.fogTable[3], zf, rw);
                }
                src.rgb = fog + (src.rgb - fog) * factor;
            }
        }
        if (written & 1u) {
            if (five || eq) {
                uint c = rs8_glide_h5_color(glidePack(src), rgb, prefog, s.dither,
                                            auxAlpha ? oldAlpha & 255u : 255u, xy.x, xy.y);
                if (!five || !(s.blend & 0x38)) rgb = rs8_color_write(s.blend, rgb, c, false);
            } else if (auxAlpha) {
                uint pattern = s.dither == RS8_GLIDE_2X2 ? 1u : s.dither ? 2u : 0u;
                uint c = rs8_glide_aux_color(glidePack(src), rgb, oldAlpha, prefog, s.bias, pattern, xy.x, xy.y);
                rgb = rs8_color_write(s.blend, rgb, c, false);
            } else if (extra && region.formats.x) extra[3] = src;
            else rgb = finishOutput(m, src, rgb, wide, xy, s.blend, s.fog & 0x800u ? prefog : m.output.factor);
        }
        return 1;
    }

    // All vertices are snapped to the 1/256 grid before setup.
    // Within a 4096-square viewport the full guard band fits, including
    // negative coordinates. Shift integer sample centres to half integers.
    struct RasterVertex { float4 position [[position]]; uint face [[flat]]; };
    vertex RasterVertex rs8Vertex(uint n [[vertex_id]], device const Face *faces [[buffer(0)]]) {
        uint face = n / 3;
        auto &v = faces[face].v[n - face * 3];
        float2 p = float2(v.x, v.y);
        // Hardware top-left ownership can exclude a diamond tangent
        // before shadeFragment sees it. Expand only the candidate area
        // for aliased lines. Move each edge by at least 1/64 pixel
        // using the reciprocal area in 1/256-pixel grid units. All
        // actual edge tests and interpolants use the original vertices.
        if (faces[face].remainder >> 30) {
            auto &tri = faces[face].v;
            float2 a = float2(tri[0].x, tri[0].y);
            float2 b = float2(tri[1].x, tri[1].y);
            float2 c = float2(tri[2].x, tri[2].y);
            float2 d = max(max(abs(a-b), abs(b-c)), abs(c-a));
            p += (3.0f*p - (a+b+c)) * ((d.x+d.y) * 1024.0f * faces[face].inverse);
        }
        float2 pos = (p - 511.5f) * float2(1.0f / 2048, -1.0f / 2048);
        return {float4(pos, 0.f, 1.f), face};
    }
    struct RasterColor { uint2 value [[color(0), raster_order_group(0)]]; };
    // One event per covered fragment after the software edge test.
    // Stripe the counters to avoid a single contended address for a
    // screen-sized primitive. Helper invocations have no side effects.
    inline void countFragment(device atomic_uint *stats, uint features, uint2 xy, uint event) {
        if ((features & 4194304u) && event) {
            uint bin = (xy.x + 17u * xy.y) & 255u;
            atomic_fetch_add_explicit(stats + 5u * bin + event - 1u, 1u, memory_order_relaxed);
        }
    }
    fragment RasterColor rs8Fragment(RasterVertex v [[stage_in]], RasterColor pixel,
                                     device const Face *faces [[buffer(0)]],
                                     device const Material *materials [[buffer(1)]],
                                     device const uchar *ram [[buffer(2)]],
                                     device atomic_uint *stats [[buffer(10)]],
                                     constant Region &r [[buffer(6)]]) {
        uint2 xy = uint2(v.position.xy) + uint2(r.left, r.top);
        uint rgb = pixel.value.x, z = pixel.value.y, written = 15;
        uint event = shadeFragment(faces[v.face], materials[faces[v.face].material], ram, v.face, xy,
                                   r, rgb, z, nullptr, written, 0);
        countFragment(stats, r.features, xy, event);
        return {uint2(rgb, z)};
    }
    // Large projected faces amortize one draw per triangle. Keep
    // position rounding, coverage, depth and sampling identical.
    fragment RasterColor rs8UniformFace(RasterVertex v [[stage_in]], RasterColor pixel,
                                        constant Face &f [[buffer(0)]],
                                        constant Material &m [[buffer(1)]],
                                        device const uchar *ram [[buffer(2)]],
                                        device atomic_uint *stats [[buffer(10)]],
                                        constant Region &r [[buffer(6)]]) {
        uint2 xy = uint2(v.position.xy) + uint2(r.left, r.top);
        uint rgb = pixel.value.x, z = pixel.value.y, written = 15;
        uint event = shadeFragment(f, m, ram, v.face, xy, r, rgb, z, nullptr, written, 0);
        countFragment(stats, r.features, xy, event);
        return {uint2(rgb, z)};
    }
    inline void count(device atomic_uint *dst, uint n) {
        uint group = simd_sum(n);
        if (simd_is_first() && group) atomic_fetch_add_explicit(dst, group, memory_order_relaxed);
    }
    kernel void rs8Raster(device const Face *faces [[buffer(0)]],
                          device const Material *materials [[buffer(1)]],
                          device const uchar *ram [[buffer(2)]],
                          device uint *plane [[buffer(3)]],
                          device atomic_uint *stats [[buffer(4)]],
                          device const uint *bins [[buffer(5)]],
                          constant Region &r [[buffer(6)]],
                          device uint *outputs [[buffer(7)]],
                          uint2 id [[thread_position_in_grid]]) {
        uint2 xy = id + uint2(r.left, r.top);
        uint offset = id.y * r.width + id.x;
        bool wide = (r.features & 32u) != 0;
        uint value = plane[offset], rgb = wide ? value : value & 65535;
        bool separateDepth = wide || (r.features & 256u);
        uint depthIndex = offset + (r.width * r.height > 1048576u ? 4194304u : 1048576u);
        uint depth = separateDepth ? plane[depthIndex] : value >> 16;
        uint pixels = 0, rejected = 0, alpha = 0, killed = 0, masked = 0;
        // The list for an 8x8 or 16x16 tile preserves draw order. The flat
        // path avoids a second indirection on full-screen layers.
        uint first = 0, end = r.faces;
        if (r.tiled) {
            uint edge = r.left + r.width > 1024 || r.top + r.height > 1024 ? 2048u : 1024u;
            uint tile = (xy.y >> r.tiled) * (edge >> r.tiled) + (xy.x >> r.tiled);
            first = bins[tile];
            end = bins[tile + 1];
        }
        if (r.scissor.z && (any(xy < r.scissor.xy) || any(xy >= r.scissor.zw))) end = first;
        uint fp = hasPS20 ? uint(rs8_float_bytes(r.formats.x) != 0) |
                            (uint(rs8_float_bytes(r.formats.y) != 0) << 1) |
                            (uint(rs8_float_bytes(r.formats.z) != 0) << 2) |
                            (uint(rs8_float_bytes(r.formats.w) != 0) << 3) : 0u;
        for (uint i = first; i < end; ++i) {
            uint index = r.tiled ? bins[i] : i;
            auto &m = materials[faces[index].material];
            float4 extra[4];
            uint written = 1;
            uint event = shadeFragment(faces[index], m, ram, index, xy, r, rgb, depth,
                                       hasPS20 && r.targets.w ? extra : nullptr, written, fp);
            if (hasPS20 && event == 1 && r.targets.w) {
                uint base = 0;
                for (uint k = 0; k < 4; ++k) if (r.targets.w & (1u << k)) {
                    uint f = r.formats[k];
                    uint words = max(1u, rs8_target_bytes(f) / 4u);
                    if (written & (1u << k)) {
                        uint at = base + offset * words;
                        float4 value = extra[(k + 3) & 3];
                        uint blend = k ? r.targets[k - 1] : m.s.blend;
                        if (f && !rs8_target_565(f)) finishExtended(m, value, outputs + at, f, blend);
                        else outputs[at] = finishOutput(m, value, outputs[at], !f && wide, xy, blend, m.output.factor);
                    }
                    base += words * r.width * r.height;
                }
            }
            pixels += event == 1;
            rejected += event == 2;
            alpha += event == 3;
            killed += event == 4;
            masked += event == 5;
        }
        if (r.features & 4194304u) {
            count(stats + 1, killed);
            count(stats + 3, masked);
        } else alpha += killed;
        if (separateDepth) {
            plane[offset] = rgb;
            plane[depthIndex] = depth;
        } else plane[offset] = (depth << 16) | rgb;
        uint board = xy.y & (r.cards - 1);
        for (uint i = 0; i < r.cards; ++i) {
            count(stats + i, board == i ? pixels : 0);
            count(stats + i + 2, board == i ? rejected : 0);
            count(stats + i + 4, board == i ? alpha : 0);
        }
    }
)
#include "mesh_shader8.h"
;
#undef MSL8
