/* Independent fixed-function texture tests for the RS 0.5.3 driver.
 * All inputs are ordinary Direct3D 8 managed textures and DP2 state.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static IDirect3DTexture8 *dots[2][IMAGES], *delta[2][IMAGES], *environment;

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

static BOOL effect_textures(void)
{
    static const DWORD normals[2][IMAGES] = {
        {0xbf8080, 0xbf8080, 0xff8080, 0xff0000, 0x00ff00, 0xbfbfbf},
        {0xbf8080, 0x3f8080, 0xbf8080, 0xff0000, 0x0000ff, 0xbfbfbf}
    };
    static const DWORD uv[IMAGES] = {0, 0x007f, 0x7f00, 0x7f7f, 0x0080, 0x8000};
    static const DWORD lum[IMAGES] = {0xfc00, 0xff007f, 0xfde0, 0xff7f7f, 0x0010, 0x8000};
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
    environment = NULL;
}

static BOOL effect_stage(unsigned level)
{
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

static unsigned effect_result(unsigned n, unsigned level)
{
    static const WORD results[3][IMAGES] = {
        {0x39e7, 0, 0x7bef, 0xffff, 0, 0xbdf7},
        {0xf800, 0x001f, 0x07e0, 0xffff, 0x001f, 0x07e0},
        {0xf800, 0x001f, 0x07e0, 0xffff, 0x0008, 0x0200}
    };
    return results[level][n];
}
