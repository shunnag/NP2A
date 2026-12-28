// Maximum edge and row pitch, including independent addresses for
// levels 11 and 12. The odd width follows the 12-level layout.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static DWORD wide_texel(unsigned level)
{
    return 0x10f840 + level * 0x07f008;
}

static DWORD wide_color(unsigned pass, unsigned x)
{
    unsigned band = x / 8;
    unsigned last = pass == WIDE_ODD ? 11 : 12;
    return wide_texel(band > 13 ? 0 : band < last ? band : last);
}

static BOOL draw_wide(unsigned pass)
{
    unsigned u = pass == WIDE_V ? 4 : pass == WIDE_ODD ? 4095 : 4096;
    unsigned v = pass == WIDE_V ? 4096 : pass == WIDE_ODD ? 7 : 4;
    unsigned levels = pass == WIDE_ODD ? 12 : 13;
    BOOL managed = pass != WIDE_DYNAMIC;
    TRY("Wide texture", IDirect3DDevice9_CreateTexture(dev, u, v, 0, managed ? 0 : D3DUSAGE_DYNAMIC,
        D3DFMT_A8R8G8B8, managed ? D3DPOOL_MANAGED : D3DPOOL_DEFAULT, &dynamic, NULL));
    if (IDirect3DTexture9_GetLevelCount(dynamic) != levels) return fail("Wide mip count");
    for (unsigned k = 0; k < levels; ++k) {
        D3DSURFACE_DESC desc;
        D3DLOCKED_RECT r;
        TRY("Wide dimensions", IDirect3DTexture9_GetLevelDesc(dynamic, k, &desc));
        if (desc.Width != u || desc.Height != v) return fail("Wide mip dimensions");
        TRY("Lock wide mip", IDirect3DTexture9_LockRect(dynamic, k, &r, NULL, 0));
        BOOL ok = r.pBits && r.Pitch >= (int)u * 4 && r.Pitch <= 65536;
        for (unsigned y = 0; ok && y < v; ++y) {
            DWORD *row = (DWORD *)((BYTE *)r.pBits + r.Pitch * y);
            for (unsigned x = 0; x < u; ++x) row[x] = 0xff000000;
            if (y == v - 1) row[u - 1] |= wide_texel(k);
        }
        TRY("Unlock wide mip", IDirect3DTexture9_UnlockRect(dynamic, k));
        if (!ok) return fail("Wide mip pitch");
        if (u > 1) u >>= 1;
        if (v > 1) v >>= 1;
    }
    TRY("Wide bind", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)dynamic));
    TRY("Wide mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_POINT));
    for (unsigned band = 0; band < 16; ++band) {
        // Bands 0..12 force each mip, band 13 selects the coarsest
        // from the footprint alone. Repeat either side of zero at
        // the largest magnitude that still retains 1/4096 precision.
        TRY("Wide finest", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXMIPLEVEL, band < 13 ? band : 0));
        Screen q[4];
        for (unsigned j = 0; j < 4; ++j) {
            float x = (width-SIDE)/2.f + 8*(band + (j&1)) - .5f;
            float y = (height-SIDE)/2.f + SIDE*(j>>1) - .5f;
            float t = band == 14 ? 4095.f : band == 15 ? -4096.f : 0.f;
            t += 4095.f / 4096.f;
            if (band == 13) t = 8.f * (j&1);
            q[j] = (Screen){x, y, .5f, 1, 0xffffffff, t, t};
        }
        TRY("Wide strip", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, q, sizeof(Screen)));
    }
    TRY("Wide point", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    TRY("Wide unbind", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    return TRUE;
}
