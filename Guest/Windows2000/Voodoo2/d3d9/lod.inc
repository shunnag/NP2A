// Signed sampler bias, trilinear taps and the finest allowed level on
// the NT5 runtime. A level has the same colour everywhere, including
// the seam between the two triangles and the wrap between repeats.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned lod_color(unsigned x)
{
    static const DWORD expected_rgb[] = {
        0xff0000, 0x00ff00, 0x0000ff, 0x00bf40, 0x0000ff, 0xffffff, 0xff0000, 0x00ff00
    };
    return expected_rgb[x / 16];
}

static BOOL bind_lod(BOOL striped)
{
    static const DWORD color[] = {0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff};
    TRY("LOD chain", IDirect3DDevice9_CreateTexture(dev, 8, 8, 4, 0, D3DFMT_A8R8G8B8,
                                                     D3DPOOL_MANAGED, &dynamic, NULL));
    for (unsigned l = 0; l < 4; ++l) {
        D3DLOCKED_RECT r;
        TRY("Lock LOD", IDirect3DTexture9_LockRect(dynamic, l, &r, NULL, 0));
        unsigned n = 8u >> l;
        BOOL ok = r.pBits && r.Pitch >= (int)n * 4;
        for (unsigned y = 0; ok && y < n; ++y) {
            DWORD *row = (DWORD *)((BYTE *)r.pBits + r.Pitch * y);
            for (unsigned x = 0; x < n; ++x)
                row[x] = striped && !l && x >= 4 ? 0xff00ffff : color[l];
        }
        TRY("Unlock LOD", IDirect3DTexture9_UnlockRect(dynamic, l));
        if (!ok) return fail("LOD pitch");
    }
    TRY("Bind LOD", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)dynamic));
    return TRUE;
}

static BOOL draw_lod(void)
{
    if (!bind_lod(FALSE)) return FALSE;
    // Each band is 16 pixels wide, so the footprint is span * 8 / 16.
    // In band 1, clamping before bias would select blue (2), not green.
    static const struct { float span, offset; DWORD finest, filter; } strip[] = {
        {2, 0, 0, D3DTEXF_POINT},     {1, 2, 0, D3DTEXF_POINT},
        {16, -1.25f, 0, D3DTEXF_POINT}, {4, .25f, 0, D3DTEXF_LINEAR},
        {.5f, 0, 2, D3DTEXF_LINEAR},  {4, 0, 8, D3DTEXF_POINT},
        {8, 1, 1, D3DTEXF_NONE},      {4, 0, 0, D3DTEXF_POINT}
    };
    for (unsigned i = 0; i < sizeof strip / sizeof *strip; ++i) {
        union { float f; DWORD u; } b = {strip[i].offset};
        TRY("LOD bias", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPMAPLODBIAS, b.u));
        TRY("Max mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXMIPLEVEL, strip[i].finest));
        TRY("Mip filter", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, strip[i].filter));
        Screen v[4];
        for (unsigned j = 0; j < 4; ++j) {
            float x = (width-SIDE)/2.f + 16*(i + (j&1)) - .5f;
            float y = (height-SIDE)/2.f + SIDE*(j>>1) - .5f;
            v[j] = (Screen){x, y, .5f, 1, 0xffffffff, strip[i].span*(j&1), .5f};
        }
        TRY("LOD band", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Screen)));
    }
    TRY("Reset mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    TRY("Unbind LOD", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    return TRUE;
}
