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

static BOOL reset_aniso(void)
{
    TRY("Reset min", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT));
    TRY("Reset anisotropy", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXANISOTROPY, 1));
    TRY("Reset bias", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPMAPLODBIAS, 0));
    TRY("Reset mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    TRY("Unbind aniso", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    return TRUE;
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
    return reset_aniso();
}

// Six faces in two-pixel bands. The long axis alternates between
// projected U and V. Four of 16 taps see red (+) or green (-), the
// remainder blue. A single lookup sees the middle of a stripe.
static unsigned cube_aniso_color(unsigned x, unsigned y)
{
    static const DWORD rgb[] = {
        0xffff00, 0xffffff, 0x0000ff, 0x00ff00, 0x4000bf, 0x4000bf, 0x0000ff, 0x008080
    };
    unsigned band = x / 16;
    if ((band == 4 || band == 5) && (y & 2)) return 0x0040bf;
    return rgb[band];
}

static BOOL draw_cube_aniso(void)
{
    static const DWORD color[] = {0xff0000ff, 0xff00ff00, 0xff0000ff, 0xffffffff, 0xffffff00};
    static const unsigned index[] = {0,1,2,2,1,3};
    static const DWORD limits[] = {1,2,4,8,16,16,16,8};
    TRY("Anisotropic cube", IDirect3DDevice9_CreateCubeTexture(dev, 32, 5, 0, D3DFMT_A8R8G8B8,
                                                               D3DPOOL_MANAGED, &auto_cube, NULL));
    for (unsigned side = 0; side < 6; ++side) for (unsigned l = 0; l < 5; ++l) {
        D3DLOCKED_RECT r;
        TRY("Lock cube", IDirect3DCubeTexture9_LockRect(auto_cube, side, l, &r, NULL, 0));
        unsigned n = 32u >> l;
        BOOL ok = r.pBits && r.Pitch >= (int)n * 4;
        for (unsigned y = 0; ok && y < n; ++y) {
            DWORD *row = (DWORD *)((BYTE *)r.pBits + r.Pitch*y);
            for (unsigned x = 0; x < n; ++x) {
                BOOL stripe = !l && ((x+10)%16 < 4 || (y+10)%16 < 4);
                row[x] = stripe ? (side & 1 ? 0xff00ff00 : 0xffff0000) : color[l];
            }
        }
        TRY("Unlock cube", IDirect3DCubeTexture9_UnlockRect(auto_cube, side, l));
        if (!ok) return fail("Cube pitch");
    }
    TRY("Bind cube", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)auto_cube));
    TRY("Cube FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1 |
                                           D3DFVF_TEXCOORDSIZE3(0)));
    TRY("Cube min", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_ANISOTROPIC));
    TRY("Cube mag", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR));
    for (unsigned i = 0; i < 8; ++i) {
        DWORD mip = i == 5 ? D3DTEXF_NONE : i == 7 ? D3DTEXF_LINEAR : D3DTEXF_POINT;
        TRY("Cube limit", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXANISOTROPY, limits[i]));
        TRY("Cube bias", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPMAPLODBIAS, i == 7 ? 0x3f000000 : 0));
        TRY("Cube mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, mip));
        TRY("Cube finest", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAXMIPLEVEL, i == 6 ? 2 : 0));
        static struct { float x,y,z,rhw; DWORD color; float tex[3]; } v[3*SIDE];
        for (unsigned j = 0; j < SIDE/2; ++j) for (unsigned k = 0; k < 6; ++k) {
            unsigned side = j%6, at = j*6+k;
            v[at].x = (width-SIDE)/2.f + 16*(i + (index[k]&1)) - .5f;
            v[at].y = (height-SIDE)/2.f + 2*(j + (index[k]>>1)) - .5f;
            v[at].z = .5f;
            v[at].rhw = 1.f;
            v[at].color = 0xffffffff;
            v[at].tex[0] = v[at].tex[1] = v[at].tex[2] = 0.f;
            v[at].tex[side/2] = side & 1 ? -1.f : 1.f;
            v[at].tex[(side/2 + 1 + (j/6)%2)%3] = index[k] & 2 ? 1.f : -1.f;
        }
        TRY("Cube bands", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLELIST, SIDE, v, sizeof v[0]));
    }
    TRY("Reset mag", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
    return reset_aniso();
}
