/* DirectX 8 fixed-function capabilities on NT5. Keep the existing
 * NT5 7.x headers for the older callbacks. The caps query uses a
 * DWORD for the device type and overwrites its own input header.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define D3DDEVTYPE DWORD
#include <d3d8caps.h>
#undef D3DDEVTYPE
_Static_assert(sizeof(D3DCAPS8) == 212 && sizeof(DDPIXELFORMAT) == 32, "NT5 DX8 wire sizes");

static const D3DNTHALDEVICEDESC_V1 *legacy8;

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
    DWORD type = args[2], expected = args[3];
    if (expected < 4 * sizeof(DWORD)) return FALSE;
    switch (type) {
    case GET_CAPS: {
        const D3DNTHALDEVICEDESC_V1 *h = legacy8;
        if (!h) return FALSE;
        const D3DPRIMCAPS *t = &h->dpcTriCaps;
        D3DCAPS8 c;
        zero_bytes(&c, sizeof c);
        c.DeviceType = 1; // HAL
        c.Caps2 = D3DCAPS2_CANRENDERWINDOWED;
        c.PresentationIntervals = D3DPRESENT_INTERVAL_IMMEDIATE;
        c.DevCaps = h->dwDevCaps;
        c.PrimitiveMiscCaps = t->dwMiscCaps;
        c.RasterCaps = t->dwRasterCaps;
        c.ZCmpCaps = t->dwZCmpCaps;
        c.SrcBlendCaps = t->dwSrcBlendCaps;
        c.DestBlendCaps = t->dwDestBlendCaps;
        c.AlphaCmpCaps = t->dwAlphaCmpCaps;
        c.ShadeCaps = t->dwShadeCaps;
        // Filter support alone does not enable multi-level textures.
        c.TextureCaps = t->dwTextureCaps | D3DPTEXTURECAPS_MIPMAP;
        c.TextureFilterCaps = t->dwTextureFilterCaps;
        c.TextureAddressCaps = t->dwTextureAddressCaps;
        c.MaxTextureWidth = x->dwMaxTextureWidth;
        c.MaxTextureHeight = x->dwMaxTextureHeight;
        c.MaxTextureRepeat = x->dwMaxTextureRepeat;
        c.MaxTextureAspectRatio = x->dwMaxTextureAspectRatio;
        c.MaxAnisotropy = x->dwMaxAnisotropy;
        vertex_copy8(&c.MaxVertexW, &x->dvMaxVertexW, sizeof c.MaxVertexW);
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
        c.TextureCaps |= D3DPTEXTURECAPS_CUBEMAP | D3DPTEXTURECAPS_CUBEMAP_POW2 | D3DPTEXTURECAPS_MIPCUBEMAP;
        c.CubeTextureFilterCaps = c.TextureFilterCaps;
#ifdef RS_XPDM_GPU
        c.MaxVertexBlendMatrices = 4;
        c.MaxVertexBlendMatrixIndex = 0;
        c.MaxPointSize = RS8_MAX_POINT_SIZE;
        c.FVFCaps |= D3DFVFCAPS_PSIZE;
#endif
#endif
#endif
        d->dwActualSize = min(sizeof c, expected);
        vertex_copy8(args, &c, d->dwActualSize);
        break;
    }
    case FORMAT_COUNT:
        if (expected < 24) return FALSE;
        args[4] = FORMATS;
        args[5] = 0;
        d->dwActualSize = 24;
        break;
    case GET_FORMAT: {
        // D3DFORMAT values for the RGB and signed bump formats in
        // stream.h order. The five compressed formats use their FOURCC.
        static const BYTE formats[] = {23, 24, 25, 26, 22, 21, 60, 61, 62};
        _Static_assert(sizeof formats == RS8_DXT1 - 1 && RS8_FORMATS == RS8_DXT5, "format map");
        DDPIXELFORMAT f;
        if (expected < 20 + sizeof f || args[4] >= FORMATS) return FALSE;
        unsigned format = args[4] + 1;
        zero_bytes(&f, sizeof f);
        f.dwSize = sizeof f;
        f.dwFlags = DDPF_D3DFORMAT;
        if (format == FORMATS) {
            f.dwFourCC = 80; // D3DFMT_D16
            f.dwOperations = D3DFORMAT_OP_ZSTENCIL | D3DFORMAT_OP_ZSTENCIL_WITH_ARBITRARY_COLOR_DEPTH;
        } else if (format > RS8_FORMATS) {
            // Programmable samples only. Do not request an RGB target,
            // a legacy bump/luminance stage or a cube on this surface.
            f.dwFourCC = format == RS8_FORMATS + 1 ? 63 : 64;
            f.dwOperations = D3DFORMAT_OP_TEXTURE;
        } else {
            f.dwFourCC = format < RS8_DXT1 ? formats[format - 1] :
                         RS8_DXT_FIRST + ((format - RS8_DXT1) << 24);
            f.dwOperations = D3DFORMAT_OP_TEXTURE;
#ifdef RS_XPDM_PS
            if (rs8_matches_image(2, format)) f.dwOperations |= D3DFORMAT_OP_CUBETEXTURE;
#endif
            if (format == RS8_565 || format == RS8_X8888)
                f.dwOperations |= D3DFORMAT_OP_DISPLAYMODE | D3DFORMAT_OP_3DACCELERATION |
                                  D3DFORMAT_OP_SAME_FORMAT_RENDERTARGET;
        }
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
