/* DirectX 7 DP2 commands to a bounded RS3D frame. Command values follow
 * the public D3DNTHAL_DP2OPERATION definitions. No DDK or COM dependency
 * in this parser, so it can also be exercised under host sanitizers.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifdef RS_XPDM_TL
#include "transform8.h"
enum { DP2_COMMAND_BYTES = RS8_MAX_COMMAND, DP2_VERTICES = RS8_MAX_VERTICES, DP2_STRIDE = RS8_MAX_STRIDE };
#else
enum { DP2_COMMAND_BYTES = 65536, DP2_VERTICES = 32768, DP2_STRIDE = 128 };
#endif
#ifdef RS_XPDM_DDI8
typedef struct { DWORD base, size; } Buffer8;
#ifdef RS_XPDM_VS
#include "program8.h"
enum { VS_HANDLES = 128 };
typedef struct {
    DWORD handle, fvf;
#ifdef RS_XPDM_GPU
    DWORD normal2; // D3DVSDE_NORMAL2 is outside the 16 shader input registers.
#endif
    RS8VSCode code;
    RS8VSConstants initial;
    DWORD defined[(RS8_VS_CONSTANTS + 31) / 32];
} VertexFunction8;
#ifdef RS_XPDM_GPU
#if !defined(RS_XPDM_GUEST) || defined(RS_XPDM_DDI9)
#define RS_XPDM_CONTEXT9 1
#define RS_XPDM_MANAGED_BUFFERS9 1
#define RS_XPDM_PALETTE9 1
#define RS_XPDM_VOLUME_ANISO9 1
#define RS_XPDM_WRAP_SM3 1
#define RS_XPDM_FIXED8 1
#define RS_XPDM_PACKED_RGB 1
#define RS_XPDM_GLIDE_8888 1
#define RS_XPDM_SRGB_CHANNELS 1
#define RS_XPDM_MRT_SRGB 1
#define RS_XPDM_STENCIL4 1
#define RS_XPDM_AUTOGEN16 1
#define RS_XPDM_DEPTH_COPY 1
#define RS_XPDM_DEPTH_TEXTURES 1
#define RS_XPDM_TEXTURE_BLIT 1
#define RS_XPDM_RT_LEVELS 1
#define RS_XPDM_TALL_TARGETS 1
#define RS_XPDM_TIME9 1
#define RS_XPDM_INDEX32 1
#define RS_XPDM_OPAQUE_BLIT 1
#define RS_XPDM_UNORM_TARGETS 1
#define RS_XPDM_FIXED_COUNT RS8_PS20_COORDS
#else
#define RS_XPDM_FIXED_COUNT RS8_PS14_SAMPLERS
#endif
#include "program20.h"
// D3D9 stream layouts live independently of the shader they feed.
// Bound their pointer table separately. Allocate the elements only on CREATE.
#ifdef RS_XPDM_CONTEXT9
enum { DECL_HANDLES9 = 2048 };
#else
enum { DECL_HANDLES9 = VS_HANDLES };
#endif
enum { ELEMENTS9 = 64 };
enum { QUERY_EVENT9 = 8, QUERY_OCCLUSION9 = 9, QUERY_TIMESTAMP9 = 10,
       QUERY_DISJOINT9 = 11, QUERY_FREQUENCY9 = 12, QUERY_LIMIT9 = 256 };
typedef struct {
    DWORD id, type, value;
    BOOL active, issued;
#ifdef RS_XPDM_TIME9
    DWORD high;
#endif
    unsigned long long start;
} Query9;
typedef struct { DWORD vb, offset, stride; } Stream9;
typedef struct { DWORD semantic, field, stream; } Element9;
typedef struct {
    DWORD handle, count, fvf;
    BOOL multiple, packed;
    unsigned tween_layout;
    RS8Field fixed[RS8_FIELDS];
    Element9 element[ELEMENTS9];
} VertexDecl9;
typedef struct {
    VertexFunction8 shader;
    DWORD semantic[RS8_VS_INPUTS]; // one plus usage | (usage index << 16)
    BOOL local_constants;
} VertexFunction9;
// Allocate this tail only for a vs_2_0 or later object. A shader may outlive
// both the command buffer and several declarations.
typedef struct {
    VertexFunction9 base;
    RS8VS20Constants initial;
    unsigned defined[RS8_VS20_CONSTANTS / 32];
    unsigned integers[16][4], defined_i, booleans, defined_b;
    unsigned sampled, count, words[];
} VertexFunction20;
#endif
#ifdef RS_XPDM_PS
#include "pixel_program8.h"
enum { PS_HANDLES = 128 };
// Only the six image descriptions cross the FIFO. DirectDraw may name
// each face separately when uploading or rendering into a cube.
typedef struct {
    RS8Cube map;
#ifdef RS_XPDM_GPU
    DWORD handle[6], uploaded;
#endif
} Cube8;
typedef struct {
    DWORD handle, defined, samples;
    BOOL ps14, ps20;
    union { RS8PSCode code; RS8PS14Code full; };
    unsigned initial[RS8_PS_CONSTANTS][4];
} PixelFunction8;
#ifdef RS_XPDM_GPU
#include "pixel_program20.h"
enum { SAMPLERS9 = RS8_PS20_SAMPLERS + RS8_VS30_SAMPLERS };
typedef struct {
    PixelFunction8 shader;
    RS8PS20Code page;
    unsigned initial[RS8_PS20_CONSTANTS][4];
} PixelFunction20;
typedef struct {
    PixelFunction20 fn;
    RS8PS2Controls local;
    unsigned defined_i, defined_b;
    unsigned *words; // tail of this allocation, sized for the negotiated version
} PixelFunction2X;
typedef struct {
    PixelFunction2X base;
    RS8PS30Loop loop;
    RS8PS30Signature input;
    unsigned initial[RS8_PS30_EXTRA][4], defined[RS8_PS30_EXTRA / 32];
} PixelFunction30;
#endif
#endif
#endif
#endif
#ifdef RS_XPDM_GPU
#include "nd2_rect.h"
enum { RS8_TARGETS = 256, BLOCK_HANDLES = 128 };
enum { SURFACE_D16 = 1, SURFACE_D24S8 = 2, SURFACE_D24X8 = 3, SURFACE_D24X4S4 = 4,
       SURFACE_D15S1 = 5, SURFACE_D32F = 6, SURFACE_D24FS8 = 7, SURFACE_D32 = 8 };
#ifdef RS_XPDM_DEPTH_TEXTURES
static inline unsigned depth_sampler9(DWORD depth, DWORD formats)
{
    if (depth > SURFACE_D32 || !(formats & (1u << depth))) return 0;
    switch (depth) {
    case SURFACE_D16: return RS8_SHADOW16;
    case SURFACE_D32F: return RS8_SHADOW32F;
    case SURFACE_D32: return RS8_SHADOW32;
    case SURFACE_D24FS8: return RS8_SHADOW24F;
    case SURFACE_D24S8: case SURFACE_D24X8: case SURFACE_D24X4S4: return RS8_SHADOW24;
    case SURFACE_D15S1: return RS8_SHADOW15;
    default: return 0;
    }
}
#endif
// The stencil format determines draw semantics. The transfer width
// selects the existing 16- or 32-bit backing store independently.
static inline unsigned depth_bytes8(DWORD depth)
{
#ifdef RS_XPDM_STENCIL4
    if (depth == SURFACE_D15S1) return 2;
#endif
    return depth == SURFACE_D16 ? 2 : 4;
}
static inline DWORD depth_op8(DWORD depth)
{
#ifdef RS_XPDM_STENCIL4
    if (depth == SURFACE_D15S1) return RS8_D15S1;
#endif
    return depth ? RS8_D24S8 : 0;
}
static inline DWORD stencil_bits8(DWORD depth)
{
#ifdef RS_XPDM_STENCIL4
    if (depth == SURFACE_D24X4S4) return 15;
    if (depth == SURFACE_D15S1) return 1;
#endif
    return depth == SURFACE_D24S8 || depth == SURFACE_D24FS8 ? 255 : 0;
}
typedef struct {
    DWORD key, base, pitch, width, height, depth;
    BOOL plain, alpha;
    DWORD sample_type, sample_base, fp;
    DWORD yuv; // source FOURCC for a plain packed 4:2:2 surface
#ifdef RS_XPDM_GLIDE_8888
    BOOL offscreen;
#endif
#ifdef RS_XPDM_RT_LEVELS
    DWORD mip_root, mip_base, mip_level;
#endif
} Surface8;
typedef struct { DWORD type, color, z_rows; } Samples8;
#endif
typedef struct {
    Render target;
    DWORD id, handle, zHandle, indexed;
    DWORD cull, fill, shade, z, zWrite, zFunc, zBias, alpha, alphaTest, tex, fog, stencil;
    DWORD imageHandle, imageBase, selected, colorOp, arg1, arg2;
    DWORD addressU, addressV, minFilter, magFilter, mip, coord, transform, perspective;
    BOOL cleared, dirty, inside, failed;
#ifdef RS_XPDM_DX8
    RS8Packet packet;
#ifdef RS_XPDM_TL
    RS8Transform tl;
    RS8Second second;
    unsigned bump[6];
    RS8Second third;
    unsigned middle_bump[6];
#ifdef RS_XPDM_VS
    RS8VSBinding binding;
#endif
#ifdef RS_XPDM_PS
    RS8PSBinding pixel;
#ifdef RS_XPDM_GPU
    RS8PointState point;
#endif
#endif
    unsigned tex1, tex2, layers;
    // Image handles and cached binding identities are guest-local.
    // Keep them after the last byte of the shared draw packet.
    DWORD copied[3], keys[RS8_HANDLES];
    BYTE checked[RS8_HANDLES];
    unsigned short heads[RS8_HANDLES], next[RS8_HANDLES], used, spare;
    unsigned defined_lights, light_keys[RS8_LIGHT_HANDLES];
    RS8Light sources[RS8_LIGHT_HANDLES];
    unsigned enabled[RS8_LIGHTS], vertex_blend, clip_mask;
#ifdef RS_XPDM_GPU
    unsigned extra_world[RS8_WORLD_COUNT - 1][16], indexed_blend;
    BOOL matrix_palette, vertex_tween;
    unsigned tween_layout, tween_factor;
#endif
#endif
#ifdef RS_XPDM_DDI8
#ifdef RS_XPDM_VS
    // Only slots below the count are live. Moving a slot never moves
    // the separately allocated shader referenced by an active binding.
    unsigned vs_count;
    VertexFunction8 *vs[VS_HANDLES], *active_vs;
#ifdef RS_XPDM_GPU
    union { RS8VSConstants constants; RS8VS20Constants constants20; };
#else
    RS8VSConstants constants;
#endif
#ifdef RS_XPDM_PS
    DWORD tex3, cubes, extended;
    DWORD tex_upper[2];
    RS8PSUpper high;
    unsigned ps_count;
    PixelFunction8 *ps[PS_HANDLES], *active_ps;
    Cube8 *cube[RS8_HANDLES];
#endif
#endif
    Buffer8 buffers[RS8_HANDLES];
    struct { DWORD fvf, vb, offset, stride, ib, index_size; BOOL user; } stream;
#endif
#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_CONTEXT9
    BOOL legacy_dp2, display7;
    DWORD front_key7, front_base7;
#endif
    BOOL reload_target, pending_target;
    Samples8 sampling;
    DWORD antialias, sample_mask;
    DWORD pending_color, pending_depth;
    const void *dd_local; // identity only, valid until DestroyDDLocal
    DWORD decl_count, declaration;
    VertexDecl9 *decl[DECL_HANDLES9];
    Stream9 additional[RS8_STREAMS - 1];
    DWORD frequency[RS8_STREAMS]; // instance count on stream 0, divisors elsewhere, 0 for per vertex
    RS8Gather gather;
    DWORD function_count;
    VertexFunction9 *functions[VS_HANDLES], *function;
    union { RS8VSConstants local_vs; RS8VS20Constants local_vs20; };
    unsigned vs_int[16][4], vs_bool[16];
    BOOL split_constants, ps13, ps14, vs20, vs2x, ps20, ps2b, ps2a, ps_static, ps_dynamic, output_ops, output9;
    BOOL sm3, lines, polygon_fill, smooth_lines;
    DWORD last_pixel, line_aa;
    DWORD color_write, blend_op;
    BOOL alpha_blend, separate_alpha;
    DWORD alpha_op, alpha_source, alpha_dest;
    RS8Output9 output_state;
    BOOL d24s8;
#ifdef RS_XPDM_STENCIL4
    BOOL d24x4s4, d15s1, d32f, d32, d24fs8, d24fs8_ms;
#endif
    DWORD packed_depth; // 0 for no Z or D16, otherwise the Z/S surface format.
    BOOL two_sided, two_sided_enabled;
    BOOL address_modes, has_border, glide_depth, glide_mips, glide_tmu, glide_combine, glide_fog, glide_dither, glide_alpha, table_fog;
    unsigned fog_mode, w_fog;
    DWORD border[SAMPLERS9];
    BOOL texture_inputs, has_operands;
    struct { DWORD color0, alpha0, result, argb; } operand[RS_XPDM_FIXED_COUNT];
    BOOL volume;
    DWORD volume_formats;
#ifdef RS_XPDM_VOLUME_ANISO9
    BOOL volume_anisotropy;
#endif
    DWORD address_w[SAMPLERS9], volume_count;
#ifdef RS_XPDM_DEPTH_TEXTURES
    DWORD shadow_count;
#endif
    BYTE volume_depth[RS8_HANDLES];
    RS8Volume volume_map[SAMPLERS9];
    BOOL srgb, has_srgb;
    DWORD linearize[SAMPLERS9], srgb_write;
    BOOL sampler_lod, has_lod, texture4k, projected;
    DWORD anisotropy; // negotiated limit for every sampler
    BOOL cube_anisotropy;
    BOOL coordinate_wrap, has_wrap;
    DWORD wrap[RS8_PS20_COORDS];
#ifdef RS_XPDM_WRAP_SM3
    BOOL wrap_sm3;
    DWORD upper_wrap[RS8_PS20_SAMPLERS - RS8_PS20_COORDS];
#endif
    DWORD max_aniso[SAMPLERS9];
    DWORD lod_bias[SAMPLERS9], max_level[SAMPLERS9];
    DWORD ccw_fail, ccw_zfail, ccw_pass, ccw_func;
    BOOL argb, alpha_target;
    RS8Depth9 stencil_state;
    RS8OutputDS9 packed_output;
    RS8Planes9 planes;
    RS8Targets9 targets;
    unsigned formats[RS8_TARGET_COUNT];
    DWORD fp_target;
    BOOL fp_targets, independent_bits, fp_bound;
#ifdef RS_XPDM_UNORM_TARGETS
    BOOL unorm_targets, offscreen565, samples565;
#endif
#ifdef RS_XPDM_TALL_TARGETS
    BOOL tall_targets, large_targets;
#endif
    BOOL mrt, extra_bound;
#ifdef RS_XPDM_MRT_SRGB
    BOOL mrt_srgb;
#endif
    DWORD extra_handle[RS8_TARGET_COUNT - 1], extra_write[RS8_TARGET_COUNT - 1];
    BOOL user_clip, vertex_formats;
    BOOL event_query, occlusion_query;
#ifdef RS_XPDM_TIME9
    BOOL time_query;
#endif
#ifdef RS_XPDM_INDEX32
    BOOL index32;
#endif
    DWORD queries, issued, counting;
    unsigned long long samples;
    Query9 query[QUERY_LIMIT9];
    unsigned clipping;
    unsigned global_ps[RS8_PS30_CONSTANTS][4], local_ps30[RS8_PS30_EXTRA][4];
    unsigned ps_int[16][4], ps_bool[16];
    DWORD tex20[SAMPLERS9 - RS8_PS14_SAMPLERS];
    RS8Stage sampler20[SAMPLERS9 - RS8_PS14_SAMPLERS];
    unsigned transform20[2], texture20[2][16];
#ifdef RS_XPDM_FIXED8
    BOOL fixed8, packed_rgb, srgb_channels;
    RS8Cascade8 fixed;
#endif
    BOOL scissor;
    RS8Rect rect;
    BOOL yuv_blit;
#ifdef RS_XPDM_OPAQUE_BLIT
    BOOL opaque_blit;
#endif
    DWORD surfaces;
    Surface8 surface[RS8_TARGETS];
#ifdef RS_XPDM_PALETTE9
    BOOL indexed_textures;
    struct PaletteStore9 *palettes;
#endif
    DWORD mip_bytes[RS8_HANDLES];
#ifdef RS_XPDM_AUTOGEN16
    DWORD autogen;
#else
    BOOL autogen;
#endif
    unsigned automatic;
    BYTE mip_filter[RS8_HANDLES];
    unsigned block_count;
    struct StateBlock8 *blocks[BLOCK_HANDLES], *recording;
    // One-shot presentation request. Never captured as render state.
    BOOL glide_timing, glide_pages, glide_front, glide_filter, glide_stats;
    DWORD glide_swap;
#ifdef RS_XPDM_GLIDE_8888
    BOOL glide_chain2, glide_chain2a1, glide_chain2a8, glide_chain4, glide_chain8, glide_eq;
    DWORD glide_samples, glide_color_pages[3], glide_depth_page;
    BOOL glide_chain15, glide_1555, glide_chain32, glide_rgba, glide_z24, glide_prefog;
    DWORD glide_window_base, glide_window_depth;
    DWORD glide_window565, glide_window_z16;
    DWORD glide_control, glide_front_base, glide_aux, glide_aux_count;
#endif
#endif
    RS8Image images[RS8_HANDLES];
#endif
} Frame;
#ifdef RS_XPDM_CONTEXT9
// D3DHAL_CONTEXTCREATEDATA.dwhContext on entry identifies the
// user-mode runtime. GetDriverInfo2 can report DX9 even for D3D6.
static inline BOOL legacy_runtime7(DWORD version)
{
    return version == 2 || version == 3;
}
#endif
#ifdef RS_XPDM_GPU
_Static_assert(__builtin_offsetof(Frame, planes) == __builtin_offsetof(Frame, packed_output) +
               __builtin_offsetof(RS8OutputClip9, planes), "contiguous user clip planes");
_Static_assert(__builtin_offsetof(Frame, targets) == __builtin_offsetof(Frame, packed_output) +
               __builtin_offsetof(RS8OutputMRT9, targets), "contiguous multiple targets");
_Static_assert(__builtin_offsetof(Frame, formats) == __builtin_offsetof(Frame, packed_output) +
               __builtin_offsetof(RS8OutputFP9, formats), "contiguous floating targets");
#endif
#ifdef RS_XPDM_TL
_Static_assert(__builtin_offsetof(Frame, tl) == __builtin_offsetof(Frame, packet) + sizeof(RS8Packet),
               "contiguous vertex state");
_Static_assert(__builtin_offsetof(Frame, second) == __builtin_offsetof(Frame, packet) + sizeof(RS8Model),
               "contiguous second sampler");
_Static_assert(__builtin_offsetof(Frame, bump) == __builtin_offsetof(Frame, packet) + sizeof(RS8Dual),
               "contiguous environment state");
_Static_assert(__builtin_offsetof(Frame, third) == __builtin_offsetof(Frame, packet) + sizeof(RS8Environment) &&
               __builtin_offsetof(Frame, middle_bump) + 24 == __builtin_offsetof(Frame, packet) + sizeof(RS8Triple),
               "contiguous three-stage state");
#ifdef RS_XPDM_VS
_Static_assert(__builtin_offsetof(Frame, binding) == __builtin_offsetof(Frame, packet) + sizeof(RS8Triple),
               "contiguous vertex program binding");
#ifdef RS_XPDM_PS
_Static_assert(__builtin_offsetof(Frame, pixel) == __builtin_offsetof(Frame, packet) + sizeof(RS8VSDraw) &&
#ifdef RS_XPDM_GPU
               __builtin_offsetof(Frame, point) == __builtin_offsetof(Frame, packet) + sizeof(RS8PSDraw) &&
               __builtin_offsetof(Frame, tex1) == __builtin_offsetof(Frame, packet) + sizeof(RS8PointDraw),
#else
               __builtin_offsetof(Frame, tex1) == __builtin_offsetof(Frame, packet) + sizeof(RS8PSDraw),
#endif
               "contiguous pixel program binding");
#endif
#endif
#endif
typedef struct {
    const BYTE *v;
    DWORD bytes, stride, type;
#ifdef RS_XPDM_TL
    DWORD extent;
#endif
} Vertices;
#ifdef RS_XPDM_TL
// NT's DX8 runtime can report the number of usable vertices relative
// to wVStart. Only a system-memory execute surface gives us an independent
// allocation size. Round the remainder down to whole vertices.
static DWORD vertex_extent8(DWORD total, DWORD offset, DWORD stride)
{
    if (!stride || stride > DP2_STRIDE || offset >= total) return 0;
    DWORD n = (total - offset) / stride;
    return (n > DP2_VERTICES ? DP2_VERTICES : n) * stride;
}

static DWORD draw_bytes8(const Vertices *v, DWORD start)
{
    // The host checks every referenced index against this prefix.
    // A user pointer or inline vertices have no independent extent.
    if (!v->extent || !start) return v->bytes;
    if (!v->stride || start >= v->extent / v->stride) return 0;
    DWORD first = start * v->stride;
    return v->bytes < v->extent - first ? first + v->bytes : v->extent;
}
#endif
static int allow(DWORD position, DWORD n, DWORD limit)
{
    return n <= limit && position <= limit - n;
}
// The test machine uses a 2 GiB address space per process.
static BOOL process_range(DWORD base, DWORD offset, DWORD length)
{
    return base >= 0x10000 && length && allow(base, offset, 0x7fff0000u) &&
           allow(base + offset, length, 0x7fff0000u);
}
static DWORD word(const BYTE *p)
{
    return (DWORD)p[0] | ((DWORD)p[1] << 8);
}
static DWORD wide(const BYTE *p)
{
    return word(p) | (word(p + 2) << 16);
}
#ifndef RS_XPDM_DX8
// Input is IEEE binary32, screen space. Use the same 12.4 truncation
// as the Voodoo2 setup engine. Never borrow an application's x87 state.
static int grid(DWORD bits, unsigned limit)
{
    if (bits > 0x44800000u) return -1; // also rejects negatives, NaNs and infinity
    unsigned e = bits >> 23;
    if (e < 115) return 0;
    unsigned m = 0x800000u | (bits & 0x7fffffu), shift = 146 - e;
    unsigned p = m >> shift;
    if (p > 16 * limit || (p == 16 * limit && (m & ((1u << shift) - 1)))) return -1;
    return (int)p;
}
// Screen space Z in [0, 1] maps to [0, 65535]. Form the binary32
// product in integer registers, including ties-to-even rounding, without
// touching the process FPU. Tiny values vanish even at 20.12 precision.
static BOOL scale_z(DWORD bits, DWORD *result)
{
    if (bits == 0x80000000u) bits = 0;
    if (bits > 0x3f800000u) return FALSE;
    DWORD e = bits >> 23;
    if (e < 96) {
        *result = 0;
        return TRUE;
    }
    unsigned long long p = ((bits & 0x7fffffu) | 0x800000u) * 65535ull;
    DWORD shift = p >= (1ull << 39) ? 16 : 15;
    DWORD m = (DWORD)(p >> shift);
    DWORD tail = (DWORD)p & ((1u << shift) - 1), half = 1u << (shift - 1);
    if (tail > half || (tail == half && (m & 1))) ++m;
    *result = ((e + shift - 1) << 23) + m;
    return TRUE;
}
// Clear uses the same scale and truncation to Z16 as a constant plane.
static BOOL clear_depth(DWORD bits, ULONG *value)
{
    DWORD scaled;
    if (!scale_z(bits, &scaled)) return FALSE;
    unsigned e = scaled >> 23;
    *value = e < 127 ? 0 : ((scaled & 0x7fffffu) | 0x800000u) >> (150 - e);
    return TRUE;
}
// Map normalized texture coordinates to 14.18 setup inputs without
// borrowing the process FPU. The two binary32 significands have 48
// product bits at most. Round once, to nearest with ties to even.
static BOOL texture_axis(DWORD uv, DWORD rw, DWORD *result)
{
    DWORD v = uv & 0x7fffffffu;
    if (v > 0x40000000u || rw < 0x3b800000u || rw > 0x3fc00000u) return FALSE;
    if ((v >> 23) < 96) {
        *result = 0; // below one setup LSB even at the maximum reciprocal W
        return TRUE;
    }
    unsigned long long product = ((v & 0x7fffffu) | 0x800000ull) * ((rw & 0x7fffffu) | 0x800000u);
    DWORD shift = product >= (1ull << 47) ? 24 : 23;
    DWORD m = (DWORD)(product >> shift), tail = (DWORD)product & ((1u << shift) - 1);
    DWORD half = 1u << (shift - 1);
    if (tail > half || (tail == half && (m & 1))) ++m;
    DWORD e = (v >> 23) + (rw >> 23) - 127 + 8 + (shift - 23);
    *result = (uv & 0x80000000u) | (((e - 1) << 23) + m);
    return TRUE;
}

static BOOL texture_ok(const Frame *f)
{
    // At stage zero, D3DTA_CURRENT uses the same input as D3DTA_DIFFUSE.
    // No argument modifiers or additional texture stages are supported.
    BOOL select = (f->colorOp == 2 && f->arg1 == 2) || (f->colorOp == 3 && f->arg2 == 2);
    BOOL modulate = f->colorOp == 4 && ((f->arg1 == 2 && f->arg2 <= 1) || (f->arg2 == 2 && f->arg1 <= 1));
    return f->tex && f->tex == f->imageHandle && image_valid(&f->target, f->imageBase) &&
           (select || modulate) && f->addressU == 1 && f->addressV == 1 && f->minFilter == 2 &&
           f->magFilter == 2 && f->mip == 1 && !f->coord && !f->transform && f->perspective;
}

static BOOL primitive(Frame *f, const Vertices *vp, ULONG a, ULONG b, ULONG c)
{
    RS3DScene *scene = &f->target.draw.scene;
    if (f->target.depth ? (f->z != 1 || !f->zWrite || f->zFunc < 1 || f->zFunc > 8 || f->zBias) : f->z != 0)
        return FALSE;
    // One immutable depth mode per submitted batch. Do not reinterpret
    // earlier triangles after a change to D3DRENDERSTATE_ZFUNC.
    DWORD test = f->target.depth ? f->zFunc : 2;
    if (scene->triangles && f->target.draw.zFunc != test) return FALSE;
    if (!vp || !f->cleared || f->alpha || f->alphaTest || f->fog || f->stencil || f->fill != 3 ||
        (f->shade != 1 && f->shade != 2) || !f->cull || f->cull > 3 || !vp->v ||
        scene->triangles >= RS3D_MAX_TRIANGLES)
        return FALSE;
    BOOL uv = (vp->type == 0x1c4 && vp->stride == 32) || (vp->type == 0x144 && vp->stride == 28);
    if (!(uv || (vp->type == 0x44 && vp->stride == 20) || (vp->type == 0xc4 && vp->stride == 24)))
        return FALSE;
    if (f->tex && (!uv || !texture_ok(f))) return FALSE;
    // One texture binding per clear. Do not reinterpret vertices that
    // have already been queued when an application changes stages.
    ULONG modulate = f->tex && f->colorOp == 4;
    if (scene->triangles && (f->tex != f->selected || (f->tex && f->target.image != f->imageBase) ||
                             modulate != f->target.draw.modulate))
        return FALSE;
    // Opaque painter order for a surface without an attached Z buffer.
    int x[3], y[3];
    RS3DVertex triangle[3];
    ULONG layer = 0x477ffe00u - scene->triangles * 256u;
    for (ULONG i = 0; i < 3; i++) {
        ULONG index = i == 0 ? a : i == 1 ? b : c;
        if (index >= vp->bytes / vp->stride) return FALSE;
        const BYTE *src = vp->v + index * vp->stride;
        RS3DVertex *dest = triangle + i;
        dest->x = wide(src);
        dest->y = wide(src + 4);
        if (dest->x == 0x80000000u) dest->x = 0;
        if (dest->y == 0x80000000u) dest->y = 0;
        x[i] = grid(dest->x, f->target.draw.width);
        y[i] = grid(dest->y, f->target.draw.height);
        if (x[i] < 0 || y[i] < 0) return FALSE;
        dest->color = (f->shade == 1 && i) ? triangle[0].color : wide(src + 16);
        dest->z = layer;
        if (f->target.depth && !scale_z(wide(src + 8), &dest->z)) return FALSE;
        if (f->tex) {
            DWORD rw = wide(src + 12);
            const BYTE *coords = src + vp->stride - 8;
            DWORD s, t;
            if (!texture_axis(wide(coords), rw, &s) || !texture_axis(wide(coords + 4), rw, &t)) return FALSE;
            ULONG slot = 3 * scene->triangles + i;
            if (modulate)
                f->target.draw.lit.v[slot] = (LitVertex){dest->x, dest->y, dest->color, dest->z, rw, s, t};
            else
                f->target.draw.mapped.v[slot] = (RS3DTexVertex){dest->x, dest->y, dest->z, rw, s, t};
        }
    }
    int area = (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]);
    if (!area || (f->cull == 2 && area > 0) || (f->cull == 3 && area < 0)) return TRUE;
    if (!f->tex)
        for (unsigned i = 0; i < 3; ++i) scene->v[3 * scene->triangles + i] = triangle[i];
    f->target.draw.zFunc = test;
    f->target.draw.modulate = modulate;
    f->selected = f->tex;
    f->target.image = f->tex ? f->imageBase : 0;
    scene->triangles++;
    f->dirty = TRUE;
    return TRUE;
}
// Only byte loads. Commands following a start vertex can be 2-byte
// aligned. Counts and lengths are validated before touching an operand.
// This accepts no shaders, arbitrary packets or unclipped geometry.
static BOOL commands(Frame *f, const BYTE *data, DWORD length, const Vertices *vp, DWORD *error)
{
    DWORD off = 0;
    if (!data || !length || length > 65536 || f->failed) return FALSE;
    while (off < length) {
        *error = off;
        if (!allow(off, 4, length)) return FALSE;
        DWORD code = data[off], n = word(data + off + 2);

        off += 4;
        const BYTE *p = data + off;
        switch (code) {
        case 8: // RenderState
            if (!allow(off, 8 * n, length)) return FALSE;
            for (ULONG i = 0; i < n; i++, p += 8) {
                DWORD id = wide(p), v = wide(p + 4);
                switch (id) {
                case 4:
                    f->perspective = v;
                    break;
                case 7:
                    f->z = v;
                    break;
                case 8:
                    f->fill = v;
                    break;
                case 9:
                    f->shade = v;
                    break;
                case 14:
                    f->zWrite = v;
                    break;
                case 23:
                    f->zFunc = v;
                    break;
                case 47:
                    f->zBias = v;
                    break;
                case 15:
                    f->alphaTest = v;
                    break;
                case 22:
                    f->cull = v;
                    break;
                case 27:
                    f->alpha = v;
                    break;
                case 28:
                    f->fog = v;
                    break;
                case 52:
                    f->stencil = v;
                    break;
                case 62:
                    f->inside = !!v;
                    break;
                }
            }
            off += 8 * n;
            break;
        case 25: // TextureStageState
            if (!allow(off, 8 * n, length)) return FALSE;
            for (ULONG i = 0; i < n; i++, p += 8) {
                DWORD stage = word(p), state = word(p + 2), v = wide(p + 4);
                if (stage) {
                    if (state == 0 && v) return FALSE;
                    continue;
                }
                switch (state) {
                case 0:
                    f->tex = v;
                    break;
                case 1:
                    f->colorOp = v;
                    break;
                case 2:
                    f->arg1 = v;
                    break;
                case 3:
                    f->arg2 = v;
                    break;
                case 11:
                    f->coord = v;
                    break;
                case 12:
                    f->addressU = f->addressV = v;
                    break;
                case 13:
                    f->addressU = v;
                    break;
                case 14:
                    f->addressV = v;
                    break;
                case 16:
                    f->magFilter = v;
                    break;
                case 17:
                    f->minFilter = v;
                    break;
                case 18:
                    f->mip = v;
                    break;
                case 24:
                    f->transform = v;
                    break;
                }
            }
            off += 8 * n;
            break;
        case 28: // ViewportInfo
            if (n != 1 || !allow(off, 16, length) || wide(p) || wide(p + 4) ||
                wide(p + 8) != f->target.draw.width || wide(p + 12) != f->target.draw.height)
                return FALSE;
            off += 16;
            break;
        case 29:
        case 32:
            if (!allow(off, 8 * n, length)) return FALSE;
            off += 8 * n;
            break;
        case 41: // SetRenderTarget. DdFlip has already selected the next back buffer.
            if (n != 1 || !allow(off, 8, length) || !f->handle || wide(p) != f->handle ||
                wide(p + 4) != f->zHandle || !!f->target.depth != !!f->zHandle)
                return FALSE;
            off += 8;
            break;
        case 42: // Clear
            if (n != 1 || !allow(off, 32, length) || wide(p) != (f->target.depth ? 3u : 1u) || wide(p + 16) ||
                wide(p + 20) || wide(p + 24) != f->target.draw.width || wide(p + 28) != f->target.draw.height)
                return FALSE;
            f->target.draw.clearZ = 65535;
            if (f->target.depth && !clear_depth(wide(p + 8), &f->target.draw.clearZ)) return FALSE;
            f->target.draw.zFunc = 2;
            f->target.draw.scene.background = wide(p + 4);
            f->target.draw.modulate = 0;
            f->target.draw.scene.triangles = f->indexed = f->selected = f->target.image = 0;
            f->dirty = f->cleared = TRUE;
            off += 32;
            break;
        case 18: { // TriangleList
            if (!allow(off, 2, length) || n > RS3D_MAX_TRIANGLES) return FALSE;
            ULONG s = word(p);
            for (ULONG i = 0; i < n; i++, s += 3)
                if (!primitive(f, vp, s, s + 1, s + 2)) return FALSE;
            off += 2;
            break;
        }
        case 19:
        case 21: { // TriangleStrip or TriangleFan
            if (!allow(off, 2, length) || n > RS3D_MAX_TRIANGLES) return FALSE;
            ULONG s = word(p);
            for (ULONG i = 0; i < n; i++) {
                // The first vertex also supplies the flat colour.
                ULONG a = s + i;
                if (code == 21) {
                    if (!primitive(f, vp, a + 1, a + 2, s)) return FALSE;
                } else if (!primitive(f, vp, a, a + 1 + (i & 1), a + 2 - (i & 1))) return FALSE;
            }
            off += 2;
            break;
        }
        case 26: { // IndexedTriangleList2
            if (!allow(off, 2 + 6 * n, length) || n > RS3D_MAX_TRIANGLES) return FALSE;
            DWORD s = word(p);
            p += 2;
            for (ULONG i = 0; i < n; i++, p += 6)
                if (!primitive(f, vp, s + word(p), s + word(p + 2), s + word(p + 4))) return FALSE;
            f->indexed += n;
            off += 2 + 6 * n;
            break;
        }
        default:
            return FALSE;
        }
    }
    *error = 0;
    return TRUE;
}
#else
#include "commands8.inc"
#endif
