/* Independent fixed-function texture tests for the RS 0.5.3 / 0.5.6 drivers.
 * All inputs are ordinary Direct3D 8 managed textures and DP2 state.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static IDirect3DTexture8 *dots[2][IMAGES], *delta[2][IMAGES], *environment, *base_map;

static BOOL effect_texture(IDirect3DTexture8 **dst, D3DFORMAT fmt, DWORD color, BOOL map)
{
    static const DWORD palette[4] = {0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff};
    D3DLOCKED_RECT lock;
    TRY("Bump texture", IDirect3DDevice8_CreateTexture(dev, 4, 4, 1, 0, fmt, D3DPOOL_MANAGED, dst));
    TRY("Bump lock", IDirect3DTexture8_LockRect(*dst, 0, &lock, NULL, 0));
    for (unsigned y = 0; y < 4; ++y) {
        BYTE *row = (BYTE *)lock.pBits + y * lock.Pitch;
        for (unsigned x = 0; x < 4; ++x) {
            if (map) ((DWORD *)row)[x] = palette[(x >> 1) + (y & 2)];
            else if (fmt == D3DFMT_V8U8 || fmt == D3DFMT_L6V5U5) ((WORD *)row)[x] = (WORD)color;
            else ((DWORD *)row)[x] = color;
        }
    }
    TRY("Bump unlock", IDirect3DTexture8_UnlockRect(*dst, 0));
    return TRUE;
}

static const DWORD normals[2][IMAGES] = {
    {0xbf8080, 0xbf8080, 0xff8080, 0xff0000, 0x00ff00, 0xbfbfbf},
    {0xbf8080, 0x3f8080, 0xbf8080, 0xff0000, 0x0000ff, 0xbfbfbf}
};

static BOOL effect_textures(void)
{
    static const DWORD uv[IMAGES] = {0, 0x007f, 0x7f00, 0x7f7f, 0x0080, 0x8000};
    static const DWORD lum[IMAGES] = {0xfc00, 0xff007f, 0xfde0, 0xff7f7f, 0x0010, 0x8000};
    if (triple && !effect_texture(&base_map, D3DFMT_X8R8G8B8, 0xff402010, FALSE)) return FALSE;
    if (!effect_texture(&environment, D3DFMT_X8R8G8B8, 0, TRUE)) return FALSE;
    for (unsigned n = 0; n < IMAGES; ++n) {
        for (unsigned i = 0; i < 2; ++i)
            if (!effect_texture(&dots[i][n], D3DFMT_X8R8G8B8, normals[i][n], FALSE)) return FALSE;
        if (!effect_texture(&delta[0][n], D3DFMT_V8U8, uv[n], FALSE) ||
            !effect_texture(&delta[1][n], n & 1 ? D3DFMT_X8L8V8U8 : D3DFMT_L6V5U5, lum[n], FALSE)) return FALSE;
    }
    return TRUE;
}

static void release_effects(void)
{
    for (unsigned n = 0; n < IMAGES; ++n) for (unsigned i = 0; i < 2; ++i) {
        if (dots[i][n]) IDirect3DTexture8_Release(dots[i][n]);
        if (delta[i][n]) IDirect3DTexture8_Release(delta[i][n]);
        dots[i][n] = delta[i][n] = NULL;
    }
    if (environment) IDirect3DTexture8_Release(environment);
    if (base_map) IDirect3DTexture8_Release(base_map);
    base_map = environment = NULL;
}

// Same normal pairs and expected RGB as the two-texture path. Feed
// the second vector from the vertex instead. The second stage samples
// a white texel using the third coordinate set, not the first two.
typedef struct {
    float x, y, z, nx, ny, nz;
    DWORD diffuse, secondary;
    float u0, v0, u1, v1, u2, v2;
} DotVertex;

static BOOL dot_source(BOOL use_vertex)
{
    DWORD fvf = D3DFVF_XYZ | D3DFVF_NORMAL |
        (use_vertex ? D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX3 : D3DFVF_TEX2);
    TRY("Dot FVF", IDirect3DDevice8_SetVertexShader(dev, fvf));
    TRY("Light source", IDirect3DDevice8_SetRenderState(dev, D3DRS_LIGHTING, !use_vertex));
    TRY("Dot UV1", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_TEXCOORDINDEX, use_vertex ? 1 : 0));
    TRY("Dot UV2", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_TEXCOORDINDEX, use_vertex ? 2 : 1));
    DWORD arg = use_vertex ? D3DTA_SPECULAR : D3DTA_CURRENT;
    TRY("Specular color", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_COLORARG2, arg));
    TRY("Specular alpha", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_ALPHAARG2, arg));
    TRY("Dot alpha", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_ALPHAOP,
                                                          use_vertex ? D3DTOP_MODULATE : D3DTOP_SELECTARG1));
    if (use_vertex) {
        TRY("Vertex dot", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_COLOROP, D3DTOP_DOTPRODUCT3));
        TRY("Lit surface", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_COLOROP, D3DTOP_MODULATE));
    }
    return TRUE;
}

static BOOL effect_stage(unsigned level)
{
    if (level == 1 && !dot_source(FALSE)) return FALSE;
    // V displaces U and U displaces V. Negative values exercise wrap.
    static const D3DTEXTUREOP first[] = {D3DTOP_SELECTARG1, D3DTOP_BUMPENVMAP, D3DTOP_BUMPENVMAPLUMINANCE};
    TRY("Bump op", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_COLOROP, first[level]));
    TRY("Bump U", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_BUMPENVMAT10, 0x3f000000)); // 0.5
    TRY("Bump V", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_BUMPENVMAT01, 0x3f000000));
    TRY("Bump scale", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_BUMPENVLSCALE, 0x3f400000));
    TRY("Bump bias", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_BUMPENVLOFFSET, 0x3e800000));
    TRY("Dot product", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_COLOROP,
                                                           level ? D3DTOP_SELECTARG1 : D3DTOP_DOTPRODUCT3));
    return TRUE;
}

// Three distinct coordinate sets. When the middle stage is a bump,
// CURRENT must still contain the base colour at the final ADD.
static BOOL third_stage(unsigned level)
{
    static const D3DTEXTUREOP middle[] = {D3DTOP_ADD, D3DTOP_BUMPENVMAP, D3DTOP_BUMPENVMAPLUMINANCE};
    TRY("Three UV sets", IDirect3DDevice8_SetVertexShader(dev, D3DFVF_XYZ | D3DFVF_NORMAL |
        D3DFVF_DIFFUSE | D3DFVF_SPECULAR | D3DFVF_TEX3));
    TRY("Base", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
    TRY("Base texture", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
    TRY("Middle", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_COLOROP, middle[level]));
    TRY("Bump U", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_BUMPENVMAT10, 0x3f000000));
    TRY("Bump V", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_BUMPENVMAT01, 0x3f000000));
    TRY("Bump scale", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_BUMPENVLSCALE, 0x3f400000));
    TRY("Bump bias", IDirect3DDevice8_SetTextureStageState(dev, 1, D3DTSS_BUMPENVLOFFSET, 0x3e800000));
    TRY("Third UV", IDirect3DDevice8_SetTextureStageState(dev, 2, D3DTSS_TEXCOORDINDEX, 2));
    TRY("Third ADD", IDirect3DDevice8_SetTextureStageState(dev, 2, D3DTSS_COLOROP, D3DTOP_ADD));
    TRY("Environment", IDirect3DDevice8_SetTextureStageState(dev, 2, D3DTSS_COLORARG1, D3DTA_TEXTURE));
    TRY("Base result", IDirect3DDevice8_SetTextureStageState(dev, 2, D3DTSS_COLORARG2, D3DTA_CURRENT));
    TRY("Third alpha", IDirect3DDevice8_SetTextureStageState(dev, 2, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1));
    TRY("Base alpha", IDirect3DDevice8_SetTextureStageState(dev, 2, D3DTSS_ALPHAARG1, D3DTA_CURRENT));
    return TRUE;
}

static unsigned third_result(unsigned n, unsigned level)
{
    // RGB565 of #402010 + the sampled colours, with saturation. The
    // final two samples in the last row have quarter-strength reflection.
    static const WORD results[3][IMAGES] = {
        {0xffe2, 0x47ff, 0x47e2, 0xffe2, 0x47ff, 0x47e2},
        {0xf902, 0x411f, 0x47e2, 0xffff, 0x411f, 0x47e2},
        {0xf902, 0x411f, 0x47e2, 0xffff, 0x410a, 0x4302}
    };
    return results[level][n];
}

static unsigned effect_result(unsigned n, unsigned level)
{
    static const WORD results[3][IMAGES] = {
        {0x39e7, 0, 0x7bef, 0xffff, 0, 0xbdf7},
        {0xf800, 0x001f, 0x07e0, 0xffff, 0x001f, 0x07e0},
        {0xf800, 0x001f, 0x07e0, 0xffff, 0x0008, 0x0200}
    };
    return results[level][n];
}
