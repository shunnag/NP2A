// Use independent reference values at each format's native precision.
// The four strips show the encoded texel, the IEC 61966-2-1 decoded
// texel, the mean of two decoded texels, and the original alpha.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static const struct {
    D3DFORMAT format;
    unsigned bytes;
    DWORD lo, hi, result[4];
} linear_cases[] = {
    {D3DFMT_R5G6B5,           2, 0x00009b3b, 0x00000000, {0x9c65de, 0x5521ba, 0x2b115d, 0xffffff}},
    {D3DFMT_X1R5G5B5,         2, 0x00003977, 0x00000000, {0x735abd, 0x2c1a82, 0x160d41, 0xffffff}},
    {D3DFMT_A1R5G5B5,         2, 0x000032b1, 0x00000000, {0x63ad8c, 0x206a43, 0x103521, 0x000000}},
    {D3DFMT_A4R4G4B4,         2, 0x0000896b, 0x00000000, {0x9966bb, 0x51227f, 0x29113f, 0x888888}},
    {D3DFMT_L8,               1, 0x0000008e, 0x00000000, {0x8e8e8e, 0x454545, 0x222222, 0xffffff}},
    {D3DFMT_A4L4,             1, 0x00000097, 0x00000000, {0x777777, 0x2f2f2f, 0x181818, 0x999999}},
    {D3DFMT_R3G3B2,           1, 0x00000095, 0x00000000, {0x92b655, 0x497717, 0x243c0c, 0xffffff}},
    {D3DFMT_A8L8,             2, 0x0000546d, 0x00000000, {0x6d6d6d, 0x272727, 0x131313, 0x545454}},
    {D3DFMT_A8R3G3B2,         2, 0x0000afae, 0x00000000, {0xb66daa, 0x772767, 0x3c1433, 0xafafaf}},
    {D3DFMT_X4R4G4B4,         2, 0x00000b75, 0x00000000, {0xbb7755, 0x7f2f17, 0x3f180c, 0xffffff}},
    {D3DFMT_L16,              2, 0x0000bc62, 0x00000000, {0xbcbcbc, 0x808080, 0x404040, 0xffffff}},
    {D3DFMT_A8B8G8R8,         4, 0x85c5a572, 0x00000000, {0x72a5c5, 0x2b608e, 0x153047, 0x858585}},
    {D3DFMT_X8B8G8R8,         4, 0x006583d1, 0x00000000, {0xd18365, 0xa33a21, 0x511d11, 0xffffff}},
    {D3DFMT_A2B10G10R10,      4, 0xb5662ec7, 0x00000000, {0xb162d5, 0x701fa9, 0x381055, 0xaaaaaa}},
    {D3DFMT_G16R16,           4, 0xdf4e7606, 0x00000000, {0x76deff, 0x2ebbff, 0x175eff, 0xffffff}},
    {D3DFMT_A2R10G10B10,      4, 0x5a790ba5, 0x00000000, {0x6990e9, 0x2447cf, 0x122467, 0x555555}},
    {D3DFMT_A16B16G16R16,     8, 0xa3f949cc, 0xa0f8d60f, {0x4aa3d5, 0x115eaa, 0x092f55, 0xa0a0a0}}
};

static unsigned linear_texel(unsigned x, unsigned y)
{
    if (y >= 96) return linear_cases[16].result[(y-96)/8];
    return linear_cases[4*(y/24) + x/32].result[(y%24)/6];
}

static BOOL linear_formats(IDirect3D9 *api, D3DFORMAT display)
{
    for (unsigned j = 0; j < sizeof linear_cases / sizeof *linear_cases; ++j) {
        TRY("sRGB read formats", IDirect3D9_CheckDeviceFormat(api,0,D3DDEVTYPE_HAL,display,
            D3DUSAGE_QUERY_SRGBREAD,D3DRTYPE_TEXTURE,linear_cases[j].format));
    }
    return TRUE;
}

static BOOL draw_linear_texels(void)
{
    for (unsigned j = 0; j < sizeof linear_cases / sizeof *linear_cases; ++j) {
        D3DLOCKED_RECT lock;
        TRY("sRGB input", IDirect3DDevice9_CreateTexture(dev,2,1,1,0,linear_cases[j].format,
            D3DPOOL_MANAGED,&dynamic,NULL));
        TRY("sRGB lock", IDirect3DTexture9_LockRect(dynamic,0,&lock,NULL,0));
        unsigned n = linear_cases[j].bytes;
        BOOL valid = lock.pBits && lock.Pitch >= (int)(2*n);
        if (valid) {
            DWORD words[2] = {linear_cases[j].lo, linear_cases[j].hi};
            BYTE *dst = lock.pBits;
            for (unsigned k = 0; k < n; ++k) {
                dst[k] = ((BYTE *)words)[k];
                dst[n+k] = 0;
            }
        }
        TRY("sRGB unlock", IDirect3DTexture9_UnlockRect(dynamic,0));
        if (!valid) return fail("sRGB pitch");
        TRY("sRGB source", IDirect3DDevice9_SetTexture(dev,0,(IDirect3DBaseTexture9 *)dynamic));
        for (unsigned strip = 0; strip < 4; ++strip) {
            DWORD filter = strip == 2 ? D3DTEXF_LINEAR : D3DTEXF_POINT;
            TRY("sRGB decode", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_SRGBTEXTURE,strip != 0));
            TRY("sRGB min", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MINFILTER,filter));
            TRY("sRGB mag", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAGFILTER,filter));
            if (strip < 2) {
                TRY("sRGB fixed", IDirect3DDevice9_SetPixelShader(dev,NULL));
            } else if (!p8_shader(strip == 3)) return FALSE;
            Screen v[4];
            for (unsigned k = 0; k < 4; ++k) {
                unsigned left = j == 16 ? 0 : (j%4)*32;
                unsigned top = j == 16 ? 96 : (j/4)*24;
                float x = (width-SIDE)/2.f + left + (j == 16 ? SIDE : 32)*(k&1) - .5f;
                float y = (height-SIDE)/2.f + top + (j == 16 ? 8 : 6)*(strip + (k>>1)) - .5f;
                v[k] = (Screen){x,y,.5f,1,0xffffffff,strip == 2 ? .5f : .25f,.5f};
            }
            TRY("sRGB strips", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,v,sizeof(Screen)));
        }
        TRY("sRGB unbind", IDirect3DDevice9_SetTexture(dev,0,NULL));
        release_dynamic();
    }
    TRY("sRGB fixed reset", IDirect3DDevice9_SetPixelShader(dev,NULL));
    TRY("sRGB read reset", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_SRGBTEXTURE,FALSE));
    return TRUE;
}
