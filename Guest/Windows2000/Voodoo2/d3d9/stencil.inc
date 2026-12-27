// Read the stencil and depth results through ordinary comparisons.
// D24S8 has no lockable representation in Direct3D 9.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#define DS(name, value) TRY(#name, IDirect3DDevice9_SetRenderState(dev, D3DRS_##name, value))

static D3DRECT stencil_rect(unsigned left, unsigned right)
{
    LONG x = (width - SIDE)/2, y = (height - SIDE)/2;
    return (D3DRECT){x + left, y, x + right, y + SIDE};
}

static BOOL stencil_ops(void)
{
    // All columns start at 0x3c. Put the saturating and wrapping
    // operations on exactly the same two overflow boundaries.
    static const BYTE result[] = {0x3c, 0, 0x6d, 255, 0, 0xc3, 0, 255};
    D3DRECT high[] = {stencil_rect(48, 64), stencil_rect(96, 112)};
    D3DRECT low[] = {stencil_rect(64, 80), stencil_rect(112, 128)};
    TRY("Clear high", IDirect3DDevice9_Clear(dev, 2, high, D3DCLEAR_STENCIL, 0, 0, 255));
    TRY("Clear low", IDirect3DDevice9_Clear(dev, 2, low, D3DCLEAR_STENCIL, 0, 0, 0));
    DS(ZENABLE, D3DZB_FALSE);
    DS(STENCILREF, 0x6d);
    for (unsigned i = 0; i < 8; ++i) {
        DS(STENCILPASS, D3DSTENCILOP_KEEP + i);
        if (!output_band(16*i, 16*i+16, 0, .75f)) return FALSE;
    }
    DS(STENCILPASS, D3DSTENCILOP_KEEP);
    DS(STENCILFUNC, D3DCMP_EQUAL);
    DS(COLORWRITEENABLE, 15);
    for (unsigned i = 0; i < 8; ++i) {
        DS(STENCILREF, result[i]);
        if (!output_band(16*i, 16*i+16, 0xff00ff00, .75f)) return FALSE;
    }
    return TRUE;
}

static BOOL stencil_depth(void)
{
    // The first two depths are equal in D16, 16 units apart in D24.
    static const float z[] = {.25f - 1.f/1048576, .25f, .5f, .125f};
    static const BYTE result[] = {0x7c, 0x3d, 0x3d, 0xcd};
    if (!output_band(0, SIDE, 0, .25f)) return FALSE;
    DS(STENCILFUNC, D3DCMP_EQUAL);
    DS(STENCILMASK, 15);
    DS(STENCILWRITEMASK, 0xf1);
    DS(STENCILREF, 0x7c);
    DS(STENCILFAIL, D3DSTENCILOP_INVERT);
    DS(STENCILZFAIL, D3DSTENCILOP_INCR);
    DS(STENCILPASS, D3DSTENCILOP_REPLACE);
    // Reject before touching either field of the packed surface.
    DS(ALPHAFUNC, D3DCMP_GREATER);
    DS(ALPHATESTENABLE, TRUE);
    if (!output_band(0, SIDE, 0x00ffffff, .0625f)) return FALSE;
    DS(ALPHATESTENABLE, FALSE);
    DS(ALPHAFUNC, D3DCMP_ALWAYS);
    for (unsigned i = 0; i < 4; ++i) {
        if (i == 3) DS(STENCILREF, 0x7f);
        if (!output_band(32*i, 32*i+32, 0xffffffff, z[i])) return FALSE;
    }
    DS(COLORWRITEENABLE, 15);
    DS(ZFUNC, D3DCMP_EQUAL);
    DS(STENCILMASK, 0xffffffff);
    DS(STENCILWRITEMASK, 0);
    for (unsigned i = 0; i < 4; ++i) {
        DS(STENCILREF, result[i]);
        if (!output_band(32*i, 32*i+32, 0xffffff00, i ? .25f : z[0])) return FALSE;
    }
    return TRUE;
}

static BOOL stencil_switch(void)
{
    TRY("Get packed", IDirect3DDevice9_GetDepthStencilSurface(dev, &depth));
    TRY("Create D16", IDirect3DDevice9_CreateDepthStencilSurface(dev, width, height, D3DFMT_D16,
        D3DMULTISAMPLE_NONE, 0, FALSE, &plain, NULL));
    DS(STENCILPASS, D3DSTENCILOP_REPLACE);
    DS(STENCILREF, 0x54);
    if (!output_band(0, SIDE, 0, .25f)) return FALSE;
    DS(STENCILENABLE, FALSE);
    TRY("Switch D16", IDirect3DDevice9_SetDepthStencilSurface(dev, plain));
    TRY("Clear D16", IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_ZBUFFER, 0, 1, 0));
    if (!output_band(0, SIDE, 0, .75f)) return FALSE;
    TRY("Switch D24S8", IDirect3DDevice9_SetDepthStencilSurface(dev, depth));
    release_surfaces();
    D3DRECT left = stencil_rect(0, 32), right = stencil_rect(64, 128);
    TRY("Stencil only", IDirect3DDevice9_Clear(dev, 1, &left, D3DCLEAR_STENCIL, 0, 1, 0xc5));
    TRY("Depth only", IDirect3DDevice9_Clear(dev, 1, &right, D3DCLEAR_ZBUFFER, 0, .5f, 0));
    DS(STENCILENABLE, TRUE);
    DS(STENCILFUNC, D3DCMP_EQUAL);
    DS(STENCILPASS, D3DSTENCILOP_KEEP);
    DS(ZFUNC, D3DCMP_EQUAL);
    DS(COLORWRITEENABLE, 15);
    DS(STENCILREF, 0xc5);
    if (!output_band(0, 32, 0xff00ffff, .25f)) return FALSE;
    DS(STENCILREF, 0x54);
    return output_band(32, 64, 0xff00ffff, .25f) && output_band(64, 128, 0xff00ffff, .5f);
}

static BOOL draw_stencil(unsigned pass)
{
    TRY("Stencil FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    DS(STENCILENABLE, TRUE);
    DS(COLORWRITEENABLE, 0);
    if (!(pass == STENCIL_OPS ? stencil_ops() :
          pass == STENCIL_DEPTH ? stencil_depth() : stencil_switch())) return FALSE;
    DS(STENCILENABLE, FALSE);
    DS(STENCILFUNC, D3DCMP_ALWAYS);
    DS(STENCILFAIL, D3DSTENCILOP_KEEP);
    DS(STENCILZFAIL, D3DSTENCILOP_KEEP);
    DS(STENCILPASS, D3DSTENCILOP_KEEP);
    DS(STENCILWRITEMASK, 0xffffffff);
    DS(STENCILREF, 0);
    DS(ZENABLE, D3DZB_TRUE);
    DS(ZFUNC, D3DCMP_LESS);
    return TRUE;
}
#undef DS
