// Exercise the actual D3D9 runtime's sampler and write states. One
// strip is left untouched to test Clear. The black/white pair is
// mixed before encoding and the alpha strip exposes the raw A byte.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned srgb_color(unsigned x)
{
    // Off, decode, alpha, linear filter, encode, round trip, source
    // alpha over the stored clear colour, and the clear itself.
    static const DWORD wide[] = {0x804020, 0x370d04, 0x808080, 0xbfbfbf,
                                 0xbc8963, 0x804020, 0x988178, 0x637889};
    static const DWORD narrow[] = {0x804020, 0x370d04, 0x808080, 0xbfbfbf,
                                   0x804020, 0x370d04, 0x804020, 0x203040};
    return (bits == 32 ? wide : narrow)[x/16];
}

static BOOL srgb_formats(IDirect3D9 *api, D3DFORMAT display)
{
    static const D3DFORMAT read[] = {D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_DXT1,
        D3DFMT_DXT2, D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5};
    for (unsigned i = 0; i < sizeof read / sizeof *read; ++i)
        TRY("sRGB sampler", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, display,
            D3DUSAGE_QUERY_SRGBREAD, D3DRTYPE_TEXTURE, read[i]));
    if (bits == 32) for (unsigned i = 0; i < 2; ++i)
        TRY("sRGB target", IDirect3D9_CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, display,
            D3DUSAGE_RENDERTARGET | D3DUSAGE_QUERY_SRGBWRITE, D3DRTYPE_TEXTURE, read[i]));
    return TRUE;
}

static BOOL draw_srgb(void)
{
    TRY("sRGB source", IDirect3DDevice9_CreateTexture(dev, 2, 2, 1, 0, D3DFMT_A8R8G8B8,
                                                     D3DPOOL_MANAGED, &dynamic, NULL));
    D3DLOCKED_RECT r;
    TRY("Lock sRGB", IDirect3DTexture9_LockRect(dynamic, 0, &r, NULL, 0));
    BOOL ok = r.pBits && r.Pitch >= 8;
    if (ok) {
        DWORD *row = r.pBits;
        row[0] = 0x80804020;
        row[1] = 0x80000000;
        row = (DWORD *)((BYTE *)r.pBits + r.Pitch);
        row[0] = 0xffffffff;
        row[1] = 0x80000000;
    }
    TRY("Unlock sRGB", IDirect3DTexture9_UnlockRect(dynamic, 0));
    if (!ok) return fail("sRGB pitch");
    TRY("Bind sRGB", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)dynamic));
    TRY("sRGB source factor", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA));
    TRY("sRGB dest factor", IDirect3DDevice9_SetRenderState(dev, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA));
    for (unsigned i = 0; i < 7; ++i) {
        BOOL decode = (i >= 1 && i <= 3) || i == 5;
        TRY("sRGB read", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_SRGBTEXTURE, decode));
        TRY("sRGB write", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRGBWRITEENABLE, bits == 32 && i >= 4));
        TRY("sRGB blend", IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, bits == 32 && i == 6));
        TRY("sRGB filter", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER,
                                                           i == 3 ? D3DTEXF_LINEAR : D3DTEXF_POINT));
        TRY("sRGB alpha", IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1,
                                                               D3DTA_TEXTURE | (i == 2 ? D3DTA_ALPHAREPLICATE : 0)));
        Screen v[4];
        for (unsigned j = 0; j < 4; ++j) {
            float x = (width-SIDE)/2.f + 16*(i + (j&1)) - .5f;
            float y = (height-SIDE)/2.f + SIDE*(j>>1) - .5f;
            v[j] = (Screen){x, y, .5f, 1, 0xffffffff, i == 3 ? .375f : .25f, i == 3 ? .75f : .25f};
        }
        TRY("sRGB strip", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Screen)));
    }
    TRY("Restore write", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRGBWRITEENABLE, FALSE));
    TRY("Restore blend", IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, FALSE));
    TRY("Restore source", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRCBLEND, D3DBLEND_ONE));
    TRY("Restore dest", IDirect3DDevice9_SetRenderState(dev, D3DRS_DESTBLEND, D3DBLEND_ZERO));
    TRY("Unbind sRGB", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    return TRUE;
}
