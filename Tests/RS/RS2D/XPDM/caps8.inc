/* DirectX 8 fixed-function capabilities on NT5. Keep the existing
 * NT5 7.x headers for the older callbacks. The caps query uses a
 * DWORD for the device type and overwrites its own input header.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define D3DDEVTYPE DWORD
#include <d3d8caps.h>
#undef D3DDEVTYPE
_Static_assert(sizeof(D3DCAPS8) == 212 && sizeof(DDPIXELFORMAT) == 32, "NT5 DX8 wire sizes");

static const D3DNTHALDEVICEDESC_V1 *legacy8;

#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_DDI9
// R5G6B5 can flip in a native 16-bit mode. On the 32-bit desktop
// both the blt mask and the quality query require separate planes.
static BOOL sample_blt9(DWORD format)
{
    return format != 23 || primary->bpp != 32 || samples565_9();
}
#endif

static BOOL sample_format8(DWORD format)
{
    if (!primary || !primary->multisample) return FALSE;
#ifdef RS_XPDM_DDI9
    if (format == 21) return primary->ddi9 && primary->argb;
    if (format == 79) return primary->d24x4s4;
    if (format == 73) return primary->d15s1;
    if (format == D24FS8_9) return primary->d24fs8_ms;
    if (format == D32_9) return primary->d32;
#endif
    return format == 22 || format == 23 || format == 70 ||
           ((format == 75 || format == 77) && primary->d24s8);
}
#endif

#ifdef RS_XPDM_DDI9
// The NT5 runtime derives D16 from the D16_LOCKABLE entry.
static DWORD shadow_surface9(DWORD format)
{
    switch (format) {
    case 70: return SURFACE_D16;
    case 73: return SURFACE_D15S1;
    case 75: return SURFACE_D24S8;
    case 77: return SURFACE_D24X8;
    case 79: return SURFACE_D24X4S4;
    case D32_9: return SURFACE_D32;
    case D32F_LOCKABLE9: return SURFACE_D32F;
    case D24FS8_9: return SURFACE_D24FS8;
    default: return 0;
    }
}

// The two SDK headers define incompatible versions of the same types.
// D3DCAPS9 retains the 212-byte prefix through PixelShader1xMaxValue.
// All additional fields (including floats) occupy one DWORD each.
typedef struct {
    D3DCAPS8 common;
    DWORD devCaps2, maxNpatch, reserved, master, ordinal, adapters;
    DWORD declTypes, targets, stretchFilter, vs20[4], ps20[5];
    DWORD vertexFilter, maxVS, maxPS, vs30, ps30;
} Caps9;
_Static_assert(sizeof(Caps9) == 304, "NT5 DX9 wire size");
enum { GET_CAPS9 = 0x10, MODE_COUNT9 = 0x11, QUERY_COUNT9 = 0x21, GET_QUERY9 = 0x22, DDI_VERSION9 = 0x23 };
#endif

static BOOL query_caps8(PDD_GETDRIVERINFODATA d, const D3DNTHAL_D3DEXTENDEDCAPS *x)
{
    DWORD *args = d->lpvData;
    // DDNT_GETDRIVERINFO2DATA, followed by a type-specific payload.
    // The outer DD_GETDRIVERINFODATA.dwExpectedSize is undefined here.
#ifdef RS_XPDM_GPU
    enum { SIGNED_TEXTURES = 2 };
#else
    enum { SIGNED_TEXTURES = 0 };
#endif
    enum { GET_CAPS = 1, FORMAT_COUNT, GET_FORMAT, DX_VERSION, FORMATS = RS8_FORMATS + SIGNED_TEXTURES + 1 };
    unsigned formats_offered = FORMATS;
#ifdef RS_XPDM_DDI9
    if (primary && primary->d24s8) ++formats_offered;
    unsigned traditional = formats_offered;
    if (primary && primary->channel_textures) formats_offered += CHANNELS8;
    unsigned packed = formats_offered;
    if (primary && primary->float_textures) formats_offered += FLOATS9;
    // Keep the format indices of all older texture and depth entries.
    unsigned d24x8 = primary && primary->d24s8 ? ++formats_offered : 0;
    unsigned previous = formats_offered;
    BOOL enumerate = args[2] == FORMAT_COUNT || args[2] == GET_FORMAT;
    if (enumerate && wide_unorm9()) formats_offered += WIDE_UNORM9;
    unsigned normalized = formats_offered;
    if (enumerate && wide_snorm9()) formats_offered += SIGNED9;
    unsigned wide = formats_offered;
    if (enumerate && cxv8u8_9()) ++formats_offered;
    unsigned normals = formats_offered;
    if (enumerate && indexed_textures9()) formats_offered += 2;
    unsigned indexed = formats_offered;
    BOOL yuv = enumerate && yuv_available9();
    if (yuv) formats_offered += 2;
    unsigned video = formats_offered;
    if (enumerate && packed_rgb9()) formats_offered += 2;
    unsigned d24x4s4 = primary && primary->d24x4s4 ? ++formats_offered : 0;
    unsigned d15s1 = primary && primary->d15s1 ? ++formats_offered : 0;
    unsigned d32f = primary && primary->d32f ? ++formats_offered : 0;
    unsigned d24fs8 = primary && primary->d24fs8 ? ++formats_offered : 0;
    unsigned d32 = primary && primary->d32 ? ++formats_offered : 0;
#endif
    DWORD type = args[2], expected = args[3];
    if (expected < 4 * sizeof(DWORD)) return FALSE;
    switch (type) {
#ifdef RS_XPDM_GPU
    case 0x16: { // DD_MULTISAMPLEQUALITYLEVELSDATA
        if (expected < 28 || !sample_format8(args[4])) return FALSE;
#ifdef RS_XPDM_DDI9
        // DDNT_MULTISAMPLEQUALITYLEVELSDATA stores bFlip in bit 0.
        if (!(args[5] & 1) && !sample_blt9(args[4])) return FALSE;
#endif
        unsigned kind = args[5] >> 1;
        // Supported flip and blit modes use the same resolve. Two
        // NONMASKABLE qualities select the same patterns as 2x and 4x.
        args[6] = kind == 1 ? 2 : kind == 2 || kind == 4;
#ifdef RS_XPDM_DDI9
        if (kind == 9 && primary->samples9) args[6] = 1;
#endif
        d->dwActualSize = 28;
        break;
    }
#endif
#ifdef RS_XPDM_DDI9
    case DDI_VERSION9:
        if (!primary || !primary->ddi9 || expected < 24 || args[4] < 9) return FALSE;
        args[5] = 4; // DX9_DDI_VERSION
        d->dwActualSize = 24;
        break;
    case MODE_COUNT9: // no extended display formats
        if (!primary || !primary->ddi9 || expected < 24) return FALSE;
        args[4] = args[5] = 0;
        d->dwActualSize = 24;
        break;
    case QUERY_COUNT9:
    case GET_QUERY9: {
        if (!primary || !primary->ddi9 || expected < 20) return FALSE;
        DWORD count = !primary->event_query ? 0 : primary->time_query ? 5 : primary->occlusion_query ? 2 : 1;
        if (type == QUERY_COUNT9) args[4] = count;
        else {
            if (args[4] >= count) return FALSE;
            args[4] += QUERY_EVENT9; // consecutive types 8 to 12
        }
        d->dwActualSize = 20;
        break;
    }
    case GET_CAPS9:
        if (!primary || !primary->ddi9) return FALSE;
        // fall through
#endif
    case GET_CAPS: {
        const D3DNTHALDEVICEDESC_V1 *h = legacy8;
        if (!h) return FALSE;
        const D3DPRIMCAPS *t = &h->dpcTriCaps;
        D3DCAPS8 c;
        zero_bytes(&c, sizeof c);
        c.DeviceType = 1; // HAL
        c.Caps2 = D3DCAPS2_CANRENDERWINDOWED;
#ifdef RS_XPDM_GPU
        // Local dynamic textures use the same lock and heap as DDI 9.
        c.Caps2 |= 0x20000000u; // D3DCAPS2_DYNAMICTEXTURES
        if (primary && primary->display_ramp) c.Caps2 |= DDCAPS2_PRIMARYGAMMA;
#endif
        c.PresentationIntervals = D3DPRESENT_INTERVAL_IMMEDIATE;
        c.DevCaps = h->dwDevCaps;
        c.PrimitiveMiscCaps = t->dwMiscCaps;
        c.RasterCaps = t->dwRasterCaps;
#ifdef RS_XPDM_GPU
        if (primary && primary->raster && can_flip(primary)) {
            c.Caps |= D3DCAPS_READ_SCANLINE;
            // NT5 derives the public PresentationIntervals from these
            // DirectDraw flags in both DDI caps, including DDI 9 below.
            c.Caps2 |= DDCAPS2_FLIPNOVSYNC | DDCAPS2_FLIPINTERVAL;
            c.PresentationIntervals |= D3DPRESENT_INTERVAL_ONE | D3DPRESENT_INTERVAL_TWO |
                                       D3DPRESENT_INTERVAL_THREE | D3DPRESENT_INTERVAL_FOUR;
        }
        if (primary && primary->sampler_lod) c.RasterCaps |= D3DPRASTERCAPS_MIPMAPLODBIAS;
        if (primary && primary->table_fog)
            c.RasterCaps |= D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_ZFOG | D3DPRASTERCAPS_WFOG;
#endif
        c.ZCmpCaps = t->dwZCmpCaps;
        c.SrcBlendCaps = t->dwSrcBlendCaps;
        c.DestBlendCaps = t->dwDestBlendCaps;
        c.AlphaCmpCaps = t->dwAlphaCmpCaps;
        c.ShadeCaps = t->dwShadeCaps;
        // Filter support alone does not enable multi-level textures.
        c.TextureCaps = t->dwTextureCaps | D3DPTEXTURECAPS_MIPMAP;
        c.TextureFilterCaps = t->dwTextureFilterCaps;
        c.TextureAddressCaps = t->dwTextureAddressCaps;
#ifdef RS_XPDM_GPU
        if (primary && primary->address_modes)
            c.TextureAddressCaps |= D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_BORDER |
                                    D3DPTADDRESSCAPS_MIRRORONCE;
#endif
        c.MaxTextureWidth = x->dwMaxTextureWidth;
        c.MaxTextureHeight = x->dwMaxTextureHeight;
        c.MaxTextureRepeat = x->dwMaxTextureRepeat;
        c.MaxTextureAspectRatio = x->dwMaxTextureAspectRatio;
        c.MaxAnisotropy = x->dwMaxAnisotropy;
        vertex_copy8(&c.MaxVertexW, &x->dvMaxVertexW, sizeof c.MaxVertexW);
#ifdef RS_XPDM_GPU
        // NT5 software vertex processing otherwise clips at x/y = 0,
        // removing samples on the near side of the first pixel. The
        // host accepts XYZRHW out to +/-8192, then clips pixel writes.
        if (primary && primary->multisample) {
            c.GuardBandLeft = c.GuardBandTop = -2048.f;
            c.GuardBandRight = c.GuardBandBottom = 2048.f;
        }
#endif
        c.FVFCaps = x->dwFVFCaps;
        c.TextureOpCaps = x->dwTextureOpCaps;
        c.MaxTextureBlendStages = x->wMaxTextureBlendStages;
        c.MaxSimultaneousTextures = x->wMaxSimultaneousTextures;
        c.VertexProcessingCaps = x->dwVertexProcessingCaps;
        c.MaxActiveLights = x->dwMaxActiveLights;
        c.MaxPointSize = 1;
        c.MaxPrimitiveCount = RS8_MAX_PRIMITIVES;
        c.MaxVertexIndex = RS8_MAX_VERTICES - 1;
        c.MaxStreams = 1;
        c.MaxStreamStride = RS8_MAX_STRIDE;
#ifdef RS_XPDM_VS
        c.VertexShaderVersion = 0xfffe0101;
        c.MaxVertexShaderConst = RS8_VS_CONSTANTS;
#ifdef RS_XPDM_PS
        c.PixelShaderVersion = 0xffff0101u;
        c.MaxPixelShaderValue = 8;
        c.MaxSimultaneousTextures = c.MaxTextureBlendStages = c.FVFCaps = 4;
#ifdef RS_XPDM_GPU
        // Texture, Z test, blending, alpha comparison and fog.
        if (primary && primary->lines) c.LineCaps = 0x1f;
#ifdef RS_XPDM_DDI9
        if (primary && primary->smooth_lines) c.LineCaps |= 0x20;
#endif
        // NT5 stops sending texture bindings at the fixed-function
        // limit even for ps_1_4. Offer six stages on both paths.
        if (primary && primary->ps13) c.PixelShaderVersion = RS8_PS13;
#ifdef RS_XPDM_DDI9
        if (primary && primary->user_clip) c.MaxUserClipPlanes = RS8_USER_PLANES;
        if (primary && primary->d24s8)
            c.StencilCaps = D3DSTENCILCAPS_KEEP | D3DSTENCILCAPS_ZERO | D3DSTENCILCAPS_REPLACE |
                            D3DSTENCILCAPS_INCRSAT | D3DSTENCILCAPS_DECRSAT | D3DSTENCILCAPS_INVERT |
                            D3DSTENCILCAPS_INCR | D3DSTENCILCAPS_DECR;
        if (primary && primary->output_ops) {
            c.PrimitiveMiscCaps |= D3DPMISCCAPS_COLORWRITEENABLE | D3DPMISCCAPS_BLENDOP;
            c.SrcBlendCaps |= D3DPBLENDCAPS_DESTALPHA | D3DPBLENDCAPS_INVDESTALPHA | D3DPBLENDCAPS_SRCALPHASAT;
            c.DestBlendCaps |= D3DPBLENDCAPS_DESTALPHA | D3DPBLENDCAPS_INVDESTALPHA;
        }
#endif
        if (primary && primary->ps14) {
            c.PixelShaderVersion = RS8_PS14;
            c.MaxSimultaneousTextures = c.MaxTextureBlendStages = c.FVFCaps = RS8_PS14_SAMPLERS;
        }
#endif
        c.TextureCaps |= D3DPTEXTURECAPS_CUBEMAP | D3DPTEXTURECAPS_CUBEMAP_POW2 | D3DPTEXTURECAPS_MIPCUBEMAP;
        c.CubeTextureFilterCaps = c.TextureFilterCaps;
#ifdef RS_XPDM_GPU
        if (primary && primary->projected) c.TextureCaps |= D3DPTEXTURECAPS_PROJECTED;
        if (primary && primary->texture4k) {
            c.MaxTextureWidth = c.MaxTextureHeight = c.MaxTextureAspectRatio = RS8_TEXTURE_MAX;
            c.MaxTextureRepeat = 8192;
            c.TextureCaps |= D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE;
        }
        if (primary && primary->anisotropy) {
            c.TextureFilterCaps |= D3DPTFILTERCAPS_MINFANISOTROPIC;
            if (primary->cube_anisotropy) c.CubeTextureFilterCaps |= D3DPTFILTERCAPS_MINFANISOTROPIC;
            c.RasterCaps |= D3DPRASTERCAPS_ANISOTROPY;
            c.MaxAnisotropy = primary->anisotropy;
        }
        if (primary && primary->vertex_tween) c.VertexProcessingCaps |= 0x40; // D3DVTXPCAPS_TWEENING
        if (primary && primary->texture_inputs) {
            c.TextureOpCaps |= D3DTEXOPCAPS_MULTIPLYADD | D3DTEXOPCAPS_LERP;
            c.PrimitiveMiscCaps |= D3DPMISCCAPS_TSSARGTEMP;
        }
        if (primary && primary->premodulate) c.TextureOpCaps |= D3DTEXOPCAPS_PREMODULATE;
        if (primary && primary->texture_blend)
            c.TextureOpCaps |= D3DTEXOPCAPS_BLENDDIFFUSEALPHA | D3DTEXOPCAPS_BLENDTEXTUREALPHA |
                               D3DTEXOPCAPS_BLENDFACTORALPHA | D3DTEXOPCAPS_BLENDTEXTUREALPHAPM |
                               D3DTEXOPCAPS_BLENDCURRENTALPHA | D3DTEXOPCAPS_MODULATEALPHA_ADDCOLOR |
                               D3DTEXOPCAPS_MODULATECOLOR_ADDALPHA | D3DTEXOPCAPS_MODULATEINVALPHA_ADDCOLOR |
                               D3DTEXOPCAPS_MODULATEINVCOLOR_ADDALPHA;
        c.MaxVertexBlendMatrices = 4;
        c.MaxVertexBlendMatrixIndex = primary && primary->matrix_palette ? RS8_WORLD_COUNT - 1 : 0;
        c.MaxPointSize = RS8_MAX_POINT_SIZE;
        c.FVFCaps |= D3DFVFCAPS_PSIZE;
#endif
#endif
#endif
#ifdef RS_XPDM_DDI9
        if (type == GET_CAPS9) {
            Caps9 out;
            zero_bytes(&out, sizeof out);
            if (primary->fixed8)
                c.MaxSimultaneousTextures = c.MaxTextureBlendStages = RS8_PS20_COORDS;
            c.Caps2 = 0x20000000u; // D3DCAPS2_DYNAMICTEXTURES
            if (primary->autogen) c.Caps2 |= 0x40000000u; // D3DCAPS2_CANAUTOGENMIPMAP
            if (primary && primary->raster && can_flip(primary))
                c.Caps2 |= DDCAPS2_FLIPNOVSYNC | DDCAPS2_FLIPINTERVAL;
            if (primary && primary->display_ramp) c.Caps2 |= DDCAPS2_PRIMARYGAMMA;
            c.RasterCaps |= 0x01000000u; // D3DPRASTERCAPS_SCISSORTEST
            if (primary->multisample) c.RasterCaps |= 0x08000000u; // MULTISAMPLE_TOGGLE
            vertex_copy8(&out.common, &c, sizeof c);
            if (primary->index32) out.common.MaxVertexIndex = RS8_INDEX32_VERTICES - 1;
            if (packed_rgb9()) out.common.MaxPixelShaderValue = 255;
            out.devCaps2 = 1; // D3DDEVCAPS2_STREAMOFFSET
            if (primary && primary->vertex_formats)
                out.devCaps2 |= 0x40; // D3DDEVCAPS2_VERTEXELEMENTSCANSHARESTREAMOFFSET
            out.stretchFilter = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MAGFPOINT |
                                D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MAGFLINEAR;
            // D3DDTCAPS_UBYTE4 through FLOAT16_4, or the original UBYTE4.
            out.declTypes = primary && primary->vertex_formats ? 0x3ff : 1;
            out.adapters = out.targets = 1;
            if (primary && primary->mrt) {
                out.targets = RS8_TARGET_COUNT;
                // INDEPENDENTWRITEMASKS and MRTPOSTPIXELSHADERBLENDING.
                out.common.PrimitiveMiscCaps |= 0x4000u | 0x80000u;
                if (primary->independent_bits)
                    out.common.PrimitiveMiscCaps |= 0x40000u; // MRTINDEPENDENTBITDEPTHS
            }
            if (primary && primary->texture_inputs)
                out.common.PrimitiveMiscCaps |= 0x8000; // D3DPMISCCAPS_PERSTAGECONSTANT
            if (indexed_textures9()) out.common.TextureCaps |= D3DPTEXTURECAPS_ALPHAPALETTE;
            // The three size restrictions are independent. Cube faces
            // must stay square even when their edges may be odd.
            if (primary && primary->npot) out.common.TextureCaps &= ~D3DPTEXTURECAPS_POW2;
            if (primary && primary->cube_npot) out.common.TextureCaps &= ~D3DPTEXTURECAPS_CUBEMAP_POW2;
            if (primary && primary->volume) {
                out.common.TextureCaps |= D3DPTEXTURECAPS_VOLUMEMAP | D3DPTEXTURECAPS_MIPVOLUMEMAP;
                if (primary->volume_npot) out.common.TextureCaps &= ~D3DPTEXTURECAPS_VOLUMEMAP_POW2;
                else out.common.TextureCaps |= D3DPTEXTURECAPS_VOLUMEMAP_POW2;
                out.common.MaxVolumeExtent = RS8_VOLUME_MAX;
                out.common.VolumeTextureAddressCaps = c.TextureAddressCaps;
                out.common.VolumeTextureFilterCaps = c.CubeTextureFilterCaps & ~D3DPTFILTERCAPS_MINFANISOTROPIC;
                if (primary->volume_anisotropy)
                    out.common.VolumeTextureFilterCaps |= D3DPTFILTERCAPS_MINFANISOTROPIC;
            }
            if (primary && primary->output9) {
                // DDI 8 retains integer ZBIAS. Only DDI 9 accepts the
                // two floating depth states and constant blend factor.
                out.common.RasterCaps |= 0x02000000u | 0x04000000u;
                out.common.SrcBlendCaps |= 0x2000u;
                out.common.DestBlendCaps |= 0x2000u;
            }
            // D3DPMISCCAPS_SEPARATEALPHABLEND is a DDI 9 capability.
            if (primary && primary->alpha_blend) out.common.PrimitiveMiscCaps |= 0x20000u;
            if (primary && primary->two_sided) out.common.StencilCaps |= 0x100u; // TWOSIDED
            if (primary && primary->vs20) {
                out.common.MaxStreams = RS8_STREAMS;
                // Receive the unclamped factor between specular and
                // texture coordinates for software vertex processing.
                out.common.PrimitiveMiscCaps |= 0x2000; // _NT_D3DPMISCCAPS_FOGINFVF
                out.common.VertexShaderVersion = RS8_VS20;
                out.common.MaxVertexShaderConst = RS8_VS20_CONSTANTS;
                // Below SM3 the reported version stays at 2.0. Optional
                // capabilities let the runtime accept a vs_2_x program.
                out.vs20[0] = primary->vs2x ? 1 : 0; // PREDICATION
                out.vs20[1] = primary->vs2x ? RS8_VS2X_DEPTH : 0;
                out.vs20[2] = primary->vs2x ? RS8_VS2X_TEMPS : 12;
                out.vs20[3] = RS8_VS20_DEPTH;
                out.maxVS = RS8_VS20_EXEC;
                if (primary->sm3) {
                    out.common.VertexShaderVersion = RS8_VS30;
                    out.common.GuardBandLeft = out.common.GuardBandTop = -8192.f;
                    out.common.GuardBandRight = out.common.GuardBandBottom = 8192.f;
                    out.common.RasterCaps |= D3DPRASTERCAPS_FOGVERTEX;
                    out.vs30 = RS8_VS30_SLOTS;
                    out.vertexFilter = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MAGFPOINT |
                                       D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MAGFLINEAR |
                                       D3DPTFILTERCAPS_MIPFPOINT | D3DPTFILTERCAPS_MIPFLINEAR;
                }
            }
            if (primary && primary->ps20) {
                // Shader samplers are independent of the fixed-function
                // limit. Even a six-stage device can expose sixteen.
                out.common.PixelShaderVersion = RS8_PS20;
                out.common.FVFCaps = (out.common.FVFCaps & ~0xffffu) | RS8_PS20_COORDS;
                // ps_2_b adds 32 temporaries and a single slot budget.
                // All 2.x profiles report 2.0 as NT5 expects.
                // ps_2_a also supports swizzles, gradients, predication
                // and unlimited dependent reads.
                out.ps20[0] = primary->ps2a ? 0x1f : primary->ps2b ? 0x10 : 0;
                out.ps20[1] = primary->ps_dynamic ? RS8_PS2D_DEPTH : 0;
                out.ps20[2] = primary->ps2b ? RS8_PS2X_TEMPS : RS8_PS20_TEMPS;
                out.ps20[4] = primary->ps2b ? RS8_PS2X_SLOTS : RS8_PS20_SLOTS;
                out.ps20[3] = primary->ps_static ? RS8_PS2F_REP : 0;
                out.maxPS = primary->ps_static ? RS8_PS2F_EXEC : out.ps20[4];
                if (primary->sm3) {
                    out.common.PixelShaderVersion = RS8_PS30;
                    out.common.PrimitiveMiscCaps |= D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CLIPTLVERTS |
                                                    D3DPMISCCAPS_CLIPPLANESCALEDPOINTS;
                    // This NT5 runtime still tests the obsolete paired blend
                    // factors while it constructs a PS 3.0 HAL device.
                    out.common.SrcBlendCaps |= D3DPBLENDCAPS_BOTHSRCALPHA | D3DPBLENDCAPS_BOTHINVSRCALPHA;
                    out.common.RasterCaps |= D3DPRASTERCAPS_COLORPERSPECTIVE;
                    out.ps30 = RS8_PS2X_SLOTS;
                    out.maxPS = RS8_PS30_EXEC;
                }
            }
            d->dwActualSize = min(sizeof out, expected);
            vertex_copy8(args, &out, d->dwActualSize);
            break;
        }
#endif
        d->dwActualSize = min(sizeof c, expected);
        vertex_copy8(args, &c, d->dwActualSize);
        break;
    }
    case FORMAT_COUNT:
        if (expected < 24) return FALSE;
        args[4] = formats_offered;
        args[5] = 0;
        d->dwActualSize = 24;
        break;
    case GET_FORMAT: {
        // D3DFORMAT values for the RGB and signed bump formats in
        // stream.h order. The five compressed formats use their FOURCC.
        static const BYTE formats[] = {23, 24, 25, 26, 22, 21, 60, 61, 62};
        _Static_assert(sizeof formats == RS8_DXT1 - 1 && RS8_FORMATS == RS8_DXT5, "format map");
        DDPIXELFORMAT f;
        if (expected < 20 + sizeof f || args[4] >= formats_offered) return FALSE;
        unsigned format = args[4] + 1;
        zero_bytes(&f, sizeof f);
        f.dwSize = sizeof f;
        f.dwFlags = DDPF_D3DFORMAT;
#ifdef RS_XPDM_DDI9
        if (format == d32f || format == d24fs8 || format == d32) {
            f.dwFourCC = format == d32 ? D32_9 : format == d32f ? D32F_LOCKABLE9 : D24FS8_9;
            f.dwOperations = D3DFORMAT_OP_ZSTENCIL | D3DFORMAT_OP_ZSTENCIL_WITH_ARBITRARY_COLOR_DEPTH;
        } else if (format == d24x4s4 || format == d15s1) {
            f.dwFourCC = format == d15s1 ? 73 : 79; // D3DFMT_D15S1 or D3DFMT_D24X4S4
            f.dwOperations = D3DFORMAT_OP_ZSTENCIL | D3DFORMAT_OP_ZSTENCIL_WITH_ARBITRARY_COLOR_DEPTH;
        } else if (format > video) {
            f.dwFourCC = args[4] == video ? RGBG_9 : GRGB_9;
            if (args[5] >= 0x900) f.dwOperations = D3DFORMAT_OP_TEXTURE;
        } else if (format > indexed) {
            f.dwFourCC = args[4] == indexed ? ND2_RECT_YUY2 : ND2_RECT_UYVY;
            f.dwOperations = D3DFORMAT_OP_OFFSCREENPLAIN | D3DFORMAT_OP_CONVERT_TO_ARGB;
            if (texture_422_9() && args[5] >= 0x900) f.dwOperations |= D3DFORMAT_OP_TEXTURE;
        } else if (format > normals) {
            f.dwFourCC = args[4] == normals ? P8_9 : A8P8_9;
            f.dwOperations = D3DFORMAT_OP_TEXTURE;
        } else if (format > previous) {
            f.dwFourCC = format > wide ? CXV8U8_9 :
                         format > normalized ? signed9[args[4] - normalized] :
                         channels8[CHANNELS8 + args[4] - previous].id;
            f.dwOperations = D3DFORMAT_OP_TEXTURE | D3DFORMAT_OP_CUBETEXTURE;
        } else if (format == d24x8) {
            f.dwFourCC = 77; // D3DFMT_D24X8
            f.dwOperations = D3DFORMAT_OP_ZSTENCIL | D3DFORMAT_OP_ZSTENCIL_WITH_ARBITRARY_COLOR_DEPTH;
        } else if (format > packed) {
            f.dwFourCC = FIRST_FLOAT9 + args[4] - packed;
            f.dwOperations = D3DFORMAT_OP_TEXTURE | D3DFORMAT_OP_CUBETEXTURE | D3DFORMAT_OP_VERTEXTEXTURE;
            if (primary->fp_targets)
                f.dwOperations |= D3DFORMAT_OP_OFFSCREEN_RENDERTARGET | D3DFORMAT_OP_OFFSCREENPLAIN;
        } else if (format > traditional) {
            // Texture operations only. Never make these formats display
            // modes or render targets. Preserve all earlier format indices.
            f.dwFourCC = channels8[args[4] - traditional].id;
            f.dwOperations = D3DFORMAT_OP_TEXTURE | D3DFORMAT_OP_CUBETEXTURE;
        } else
#endif
        if (format >= FORMATS) {
            // The runtime also accepts ordinary D16 when the driver
            // offers D16_LOCKABLE. Only RS-GPU reloads the guest depth
            // surface after returning a completed frame to DirectDraw.
#ifdef RS_XPDM_GPU
            f.dwFourCC = format == FORMATS ? 70 : 75; // D16_LOCKABLE, D24S8
#else
            f.dwFourCC = 80; // D16
#endif
            f.dwOperations = D3DFORMAT_OP_ZSTENCIL | D3DFORMAT_OP_ZSTENCIL_WITH_ARBITRARY_COLOR_DEPTH;
        } else if (format > RS8_FORMATS) {
            // Programmable samples only. These two indices follow DXT5,
            // while their wire IDs skip RS8_COLOR_ONLY. The signed UV
            // decoder that supplies (1,1) for missing W,Q came with FP.
            f.dwFourCC = format == RS8_FORMATS + 1 ? 63 : 64;
            f.dwOperations = D3DFORMAT_OP_TEXTURE;
#ifdef RS_XPDM_DDI9
            if (primary && primary->ddi9 && primary->float_textures && args[5] >= 0x900)
                f.dwOperations |= D3DFORMAT_OP_VERTEXTEXTURE | D3DFORMAT_OP_CUBETEXTURE;
#endif
        } else {
            f.dwFourCC = format < RS8_DXT1 ? formats[format - 1] :
                         RS8_DXT_FIRST + ((format - RS8_DXT1) << 24);
            f.dwOperations = D3DFORMAT_OP_TEXTURE;
#ifdef RS_XPDM_PS
            if (rs8_matches_image(2, format)) f.dwOperations |= D3DFORMAT_OP_CUBETEXTURE;
#ifdef RS_XPDM_DDI9
            if (primary && primary->sm3) f.dwOperations |= D3DFORMAT_OP_VERTEXTEXTURE;
            if (primary && primary->ddi9 && primary->float_textures && args[5] >= 0x900 &&
                format >= RS8_V8U8 && format <= RS8_X8L8V8U8)
                f.dwOperations |= D3DFORMAT_OP_CUBETEXTURE;
#endif
#endif
            if (format == RS8_565 || format == RS8_X8888)
                f.dwOperations |= D3DFORMAT_OP_DISPLAYMODE | D3DFORMAT_OP_3DACCELERATION |
                                  D3DFORMAT_OP_SAME_FORMAT_RENDERTARGET;
        }
#ifdef RS_XPDM_DDI9
        // On entry the first DWORD of the union contains dwDXVersion.
        // Older runtimes request the same formats through GetDriverInfo2.
        if (primary && primary->ddi9 && args[5] >= 0x900 && format != d24x8 && format <= indexed) {
            // GET_FORMAT also enumerates D16 and optionally D24S8 before
            // the channel textures. Their indices are not RS8 formats.
            unsigned image = format > normals ? RS8_P8 + args[4] - normals :
                             format > wide ? RS8_CXV8U8 :
                             format > normalized ? RS8_A2W10V10U10 + args[4] - normalized :
                             format > previous ? RS8_A2B10G10R10 + args[4] - previous :
                             format > packed ? RS8_R16F + args[4] - packed :
                             format > traditional ? RS8_L8 + args[4] - traditional :
                             format >= FORMATS ? 0 :
                             // Wire ID 15 denotes an untextured stage.
                             format > RS8_FORMATS ? RS8_Q8W8V8U8 + format - (RS8_FORMATS + 1) : format;
            // Packed channels and normalized textures share the pixel
            // sampler. Exclude depths and palette indices, even when
            // optional entries move. Older hosts filter CxV8U8 first.
            if (primary->sm3 && ((format > traditional && format <= packed) ||
                                 (format > previous && format <= normals)) &&
                (image != RS8_CXV8U8 || (primary->vertex_cxv8u8 &&
                 nd2_features6(primary->registers[ND2_GPU_FEATURES6 / 4], ND2_VERTEX_CXV8U8))))
                f.dwOperations |= D3DFORMAT_OP_VERTEXTEXTURE;
            if ((rs8_unorm_target(image) && unorm_targets9()) || (format == RS8_565 && offscreen565_9()))
                f.dwOperations |= D3DFORMAT_OP_OFFSCREEN_RENDERTARGET | D3DFORMAT_OP_OFFSCREENPLAIN;
            if (primary->volume && rs8_volume_format(image, primary->volume_formats))
                f.dwOperations |= D3DFORMAT_OP_VOLUMETEXTURE;
            if (rs8_auto_enabled(primary->autogen, image)) f.dwOperations |= D3DFORMAT_OP_AUTOGENMIPMAP;
            // image, not the enumeration index, names the actual
            // channel layout when optional depth/float entries exist.
            if (rs8_srgb_channels(image) && srgb_channels9())
                f.dwOperations |= D3DFORMAT_OP_SRGBREAD;
            if (primary->srgb && rs8_srgb_format(format)) {
                f.dwOperations |= D3DFORMAT_OP_SRGBREAD;
                if (format == RS8_X8888 || (format == RS8_8888 && primary->argb))
                    f.dwOperations |= D3DFORMAT_OP_SRGBWRITE;
            }
            if (format == RS8_565 || format == RS8_X8888) f.dwOperations |= D3DFORMAT_OP_OFFSCREENPLAIN;
            if (yuv && (format == RS8_565 || format == RS8_X8888 || (format == RS8_8888 && primary->argb)))
                f.dwOperations |= D3DFORMAT_MEMBEROFGROUP_ARGB;
            if (format == RS8_8888 && primary->argb)
                f.dwOperations |= D3DFORMAT_OP_SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET | D3DFORMAT_OP_OFFSCREENPLAIN;
            if (format >= RS8_V8U8 && format <= RS8_X8L8V8U8) f.dwOperations |= D3DFORMAT_OP_BUMPMAP;
        }
#endif
#ifdef RS_XPDM_GPU
#ifdef RS_XPDM_DDI9
        // Only 2D pixel samplers may read the negotiated depth surfaces.
        if (args[5] >= 0x900 && primary &&
            depth_sampler9(shadow_surface9(f.dwFourCC), primary->shadow_depths))
            f.dwOperations |= D3DFORMAT_OP_TEXTURE;
#endif
        if (sample_format8(f.dwFourCC) &&
            (f.dwOperations & (D3DFORMAT_OP_ZSTENCIL | D3DFORMAT_OP_SAME_FORMAT_RENDERTARGET |
                                D3DFORMAT_OP_SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET))) {
            // Bit (n-1) offers n samples. D3D9 also requires the
            // NONMASKABLE bit or it ignores the numbered schemes.
            f.MultiSampleCaps.wFlipMSTypes = 2 | 8 | (args[5] >= 0x900 && args[5] < 0xa00);
#ifdef RS_XPDM_DDI9
            if (primary->samples9) f.MultiSampleCaps.wFlipMSTypes |= 1u << 8;
#endif
            f.MultiSampleCaps.wBltMSTypes = f.MultiSampleCaps.wFlipMSTypes;
#ifdef RS_XPDM_DDI9
            if (!sample_blt9(f.dwFourCC)) f.MultiSampleCaps.wBltMSTypes = 0;
#endif
        }
#endif
        vertex_copy8(args + 5, &f, sizeof f);
        d->dwActualSize = 20 + sizeof f;
        break;
    }
    case DX_VERSION:
        if (expected < 24) return FALSE;
        d->dwActualSize = 0;
        break;
    default: return FALSE;
    }
    d->ddRVal = DD_OK;
    return TRUE;
}
