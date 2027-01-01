// Read the stencil and depth results through ordinary comparisons.
// None of the tested stencil surfaces is lockable in Direct3D 9.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#define DS(name, value) TRY(#name, IDirect3DDevice9_SetRenderState(dev, D3DRS_##name, value))

static unsigned stencil_mask(void) { return stencil1 ? 1 : stencil4 ? 15 : 255; }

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
    // Clear with the actual maximum to distinguish arithmetic at
    // one and four bits from a write mask on an eight-bit surface.
    unsigned mask = stencil_mask();
    TRY("Clear high", IDirect3DDevice9_Clear(dev, 2, high, D3DCLEAR_STENCIL, 0, 0, mask));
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
        DS(STENCILREF, result[i] & stencil_mask());
        if (!output_band(16*i, 16*i+16, 0xff00ff00, .75f)) return FALSE;
    }
    return TRUE;
}

static BOOL stencil_depth(void)
{
    // The first two depths coincide at D15 but differ at D16. The S4
    // and S8 probes distinguish D24 from D16 as before.
    const float z[] = {.25f - (stencil1 ? 1.f/131072 : 1.f/1048576), .25f, .5f, .125f};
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
        DS(STENCILREF, stencil1 && !i ? 1 : result[i] & stencil_mask());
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
    TRY("Restore packed depth", IDirect3DDevice9_SetDepthStencilSurface(dev, depth));
    release_surfaces();
    D3DRECT left = stencil_rect(0, 32), right = stencil_rect(64, 128);
    TRY("Stencil only", IDirect3DDevice9_Clear(dev, 1, &left, D3DCLEAR_STENCIL, 0, 1, 0xc5));
    TRY("Depth only", IDirect3DDevice9_Clear(dev, 1, &right, D3DCLEAR_ZBUFFER, 0, .5f, 0));
    DS(STENCILENABLE, TRUE);
    DS(STENCILFUNC, D3DCMP_EQUAL);
    DS(STENCILPASS, D3DSTENCILOP_KEEP);
    DS(ZFUNC, D3DCMP_EQUAL);
    DS(COLORWRITEENABLE, 15);
    DS(STENCILREF, 0xc5 & stencil_mask());
    if (!output_band(0, 32, 0xff00ffff, .25f)) return FALSE;
    DS(STENCILREF, 0x54 & stencil_mask());
    return output_band(32, 64, 0xff00ffff, .25f) && output_band(64, 128, 0xff00ffff, .5f);
}

static const DWORD side_colors[] = {0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffff00};

static BOOL stencil_sides(void)
{
    // One draw, four columns: front pass, back pass, back stencil
    // failure, back depth failure. All but the third start at 0x3c.
    static const BYTE order[][6] = {{0, 1, 2, 2, 1, 3}, {0, 2, 1, 2, 3, 1}};
    static const BYTE result[] = {0x2c, 0x3d, 0x44, 0};
    typedef struct { float x, y, z, rw; DWORD color; } Corner;
    Corner list[24];
    for (unsigned i = 0; i < 4; ++i) for (unsigned n = 0; n < 6; ++n) {
        unsigned k = order[i != 0][n];
        float x = (width - SIDE)/2.f + 32*(i + (k & 1)) - .5f;
        float y = (height - SIDE)/2.f + (k & 2 ? SIDE : 0) - .5f;
        list[6*i+n] = (Corner){x, y, i == 3 ? .875f : .5f, 1, 0xffffffff};
    }
    D3DRECT third = stencil_rect(64, 96);
    TRY("Back stencil clear", IDirect3DDevice9_Clear(dev, 1, &third, D3DCLEAR_STENCIL, 0, 1, 0x3b));
    DS(TWOSIDEDSTENCILMODE, TRUE);
    DS(STENCILREF, 0x2c);
    DS(STENCILMASK, 15);
    DS(STENCILWRITEMASK, 0x7f);
    DS(STENCILPASS, D3DSTENCILOP_REPLACE);
    DS(CCW_STENCILFUNC, D3DCMP_EQUAL);
    DS(CCW_STENCILPASS, D3DSTENCILOP_INCR);
    DS(CCW_STENCILFAIL, D3DSTENCILOP_INVERT);
    DS(CCW_STENCILZFAIL, D3DSTENCILOP_ZERO);
    TRY("Both stencil faces", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLELIST, 8, list, sizeof *list));
    DS(TWOSIDEDSTENCILMODE, FALSE);
    DS(STENCILMASK, 0xffffffff);
    DS(STENCILWRITEMASK, 0);
    DS(STENCILFUNC, D3DCMP_EQUAL);
    DS(ZFUNC, D3DCMP_EQUAL);
    DS(COLORWRITEENABLE, 15);
    for (unsigned i = 0; i < 4; ++i) {
        DS(STENCILREF, result[i] & stencil_mask());
        // Both stencil failure and Z failure leave the clear depth.
        if (!output_band(32*i, 32*i+32, side_colors[i], i >= 2 ? .75f : .5f)) return FALSE;
    }
    return TRUE;
}

static BOOL draw_stencil(unsigned pass)
{
    TRY("Stencil FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    DS(STENCILENABLE, TRUE);
    DS(COLORWRITEENABLE, 0);
    if (!(pass == STENCIL_OPS ? stencil_ops() :
          pass == STENCIL_DEPTH ? stencil_depth() :
          pass == STENCIL_SIDES ? stencil_sides() : stencil_switch())) return FALSE;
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
