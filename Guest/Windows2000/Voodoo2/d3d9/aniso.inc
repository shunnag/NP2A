// The same texture has a red/cyan split at level zero, followed by
// solid green, blue and white. Check the filter width AND tap locations.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned aniso_color(unsigned x)
{
    static const DWORD rgb[] = {
        0xffffff, 0x0000ff, 0x00ff00, 0x808080, 0xff0000, 0x00ff00, 0x808080, 0x008080
    };
    return rgb[x / 16];
}

static BOOL draw_aniso(void)
{
    if (!bind_lod(TRUE)) return FALSE;
    TRY("Anisotropic minification", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC));
    // Eight texels per pixel horizontally. Double the span as well as
    // the limit in columns 3, 4 and 6 on 16x devices. The first four limits resolve
    // LOD 3, 2, 1 and 0. A vertical footprint keeps the red column intact.
    // In column 5 both screen derivatives contribute to a single long
    // axis (sqrt(128) texels). The last column must blend levels 1 and 2.
    static const DWORD limits[] = {1, 2, 4, 8, 8, 8, 8, 4};
    for (unsigned i = 0; i < 8; ++i) {
        union { float f; DWORD u; } b = {i == 5 ? .25f : i == 7 ? .5f : 0.f};
        DWORD mip = i == 6 ? D3DTEXF_NONE : i == 7 ? D3DTEXF_LINEAR : D3DTEXF_POINT;
        BOOL wide = caps.MaxAnisotropy >= 16 && (i == 3 || i == 4 || i == 6);
        TRY("Anisotropy", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXANISOTROPY, wide ? 16 : limits[i]));
        TRY("Aniso bias", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPMAPLODBIAS, b.u));
        TRY("Aniso mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, mip));
        Screen v[4];
        for (unsigned j = 0; j < 4; ++j) {
            float x = (width-SIDE)/2.f + 16*(i + (j&1)) - .5f;
            float y = (height-SIDE)/2.f + SIDE*(j>>1) - .5f;
            float u = .1875f + (i == 4 ? 0 : (wide ? 32 : 16)*(j&1)) + (i == 5 ? SIDE*(j>>1) : 0);
            float t = i == 4 ? (wide ? 2 : 1)*SIDE*(j>>1) : .5f;
            v[j] = (Screen){x, y, .5f, 1, 0xffffffff, u, t};
        }
        TRY("Aniso band", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Screen)));
    }
    TRY("Reset min", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT));
    TRY("Reset anisotropy", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXANISOTROPY, 1));
    TRY("Reset bias", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPMAPLODBIAS, 0));
    TRY("Reset mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    TRY("Unbind aniso", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    return TRUE;
}
