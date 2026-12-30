// Compare bands to constants derived from the original clear and
// diffuse values, independently of the driver and the Mac renderer.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned output_color(unsigned pass, unsigned x)
{
    static const unsigned mask[] = {0x203040, 0xff3040, 0x20ff40, 0x2030ff};
    if (pass == COLOR_MASK) return mask[x/32];
    // Only the subtraction crosses a quantization boundary when the
    // RGB565 destination expands from 0x203040 to 0x213042.
    if (x < 32) return 0x80f060;
    if (x < 64) return bits == 32 ? 0x409000 : 0x3f9000;
    if (x < 96) return 0x000020;
    if (x < 112) return 0x203020;
    return 0x60c040;
}

static BOOL output_slope(unsigned left, unsigned right, DWORD color, float z, float dx, float dy)
{
    typedef struct { float x, y, z, rw; DWORD color; } Corner;
    Corner v[4];
    for (unsigned i = 0; i < 4; ++i) {
        float x = (width - SIDE)/2.f + (i & 1 ? right : left) - .5f;
        float y = (height - SIDE)/2.f + (i & 2 ? SIDE : 0) - .5f;
        v[i] = (Corner){x, y, z + (i & 1 ? dx : 0.f) + (i & 2 ? dy : 0.f), 1, color};
    }
    TRY("Output band", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof *v));
    return TRUE;
}

static BOOL output_band(unsigned left, unsigned right, DWORD color, float z)
{
    return output_slope(left, right, color, z, 0.f, 0.f);
}

static BOOL draw_output(unsigned pass)
{
    TRY("Output FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    TRY("Output unbind", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    if (pass == BIASED) {
        if (!output_band(0, SIDE, 0xff000000, .5f)) return FALSE;
        // Move red toward us and green away. With no bias the two
        // bands give exactly the opposite results under strict LESS.
        TRY("Negative depth", IDirect3DDevice9_SetRenderState(dev, D3DRS_DEPTHBIAS, 0xbd800000)); // -1/16
        if (!output_band(0, 32, 0xffff0000, .5f)) return FALSE;
        TRY("Positive depth", IDirect3DDevice9_SetRenderState(dev, D3DRS_DEPTHBIAS, 0x3d800000));
        if (!output_band(32, 64, 0xff00ff00, .46875f)) return FALSE;
        // The blue strip has dz/dx=1/256 and moves forward by
        // 64/256 - 1/16. The white strip has dz/dy=1/1024 and
        // moves back by 256/1024 + 1/16.
        TRY("Negative slope", IDirect3DDevice9_SetRenderState(dev, D3DRS_SLOPESCALEDEPTHBIAS, 0xc2800000));
        if (!output_slope(64, 96, 0xff0000ff, .53125f, .125f, 0.f)) return FALSE;
        TRY("Positive slope", IDirect3DDevice9_SetRenderState(dev, D3DRS_SLOPESCALEDEPTHBIAS, 0x43800000));
        if (!output_slope(96, SIDE, 0xffffffff, .25f, 0.f, .125f)) return FALSE;
        TRY("Restore depth", IDirect3DDevice9_SetRenderState(dev, D3DRS_DEPTHBIAS, 0));
        TRY("Restore slope", IDirect3DDevice9_SetRenderState(dev, D3DRS_SLOPESCALEDEPTHBIAS, 0));
        return TRUE;
    }
    if (pass == CONSTANT_BLEND) {
        if (!output_band(0, SIDE, 0xffffffff, .75f)) return FALSE;
        TRY("Blend factor", IDirect3DDevice9_SetRenderState(dev, D3DRS_BLENDFACTOR, 0xff40c080));
        TRY("Enable constant", IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, TRUE));
        for (unsigned i = 0; i < 2; ++i) {
            TRY("Preserve red", IDirect3DDevice9_SetRenderState(dev, D3DRS_COLORWRITEENABLE, i ? 15 : 14));
            DWORD a = D3DBLEND_BLENDFACTOR, b = D3DBLEND_INVBLENDFACTOR;
            TRY("Constant source", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRCBLEND, i ? b : a));
            TRY("Constant destination", IDirect3DDevice9_SetRenderState(dev, D3DRS_DESTBLEND, i ? a : b));
            if (!output_band(i*64, i*64+64, 0xff000000, .25f)) return FALSE;
        }
        TRY("Reset constant", IDirect3DDevice9_SetRenderState(dev, D3DRS_BLENDFACTOR, 0xffffffff));
        TRY("Disable constant", IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, FALSE));
        TRY("Reset source", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRCBLEND, D3DBLEND_ONE));
        TRY("Reset destination", IDirect3DDevice9_SetRenderState(dev, D3DRS_DESTBLEND, D3DBLEND_ZERO));
        return TRUE;
    }
    if (pass == COLOR_MASK) {
        for (unsigned i = 0; i < 4; ++i) {
            DWORD mask = i ? 1u << (i-1) : 0;
            TRY("Write channels", IDirect3DDevice9_SetRenderState(dev, D3DRS_COLORWRITEENABLE, mask));
            if (!output_band(i*32, (i+1)*32, 0xffffffff, .25f)) return FALSE;
        }
        TRY("Restore channels", IDirect3DDevice9_SetRenderState(dev, D3DRS_COLORWRITEENABLE, 15));
        // Even the invisible first band must have written depth.
        return output_band(0, SIDE, 0xff000000, .75f);
    }
    static const unsigned edges[] = {0,32,64,96,112,128};
    TRY("Enable blend", IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, TRUE));
    for (unsigned i = 0; i < 5; ++i) {
        // MIN/MAX compare unweighted colors, even with both factors zero.
        DWORD a = i >= 3 ? D3DBLEND_ZERO : D3DBLEND_DESTALPHA;
        DWORD b = i >= 3 ? D3DBLEND_ZERO : D3DBLEND_ONE;
        TRY("Source factor", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRCBLEND, a));
        TRY("Destination factor", IDirect3DDevice9_SetRenderState(dev, D3DRS_DESTBLEND, b));
        TRY("Blend op", IDirect3DDevice9_SetRenderState(dev, D3DRS_BLENDOP, D3DBLENDOP_ADD+i));
        if (!output_band(edges[i], edges[i+1], 0xff60c020, .25f)) return FALSE;
    }
    TRY("Disable blend", IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, FALSE));
    TRY("Restore operation", IDirect3DDevice9_SetRenderState(dev, D3DRS_BLENDOP, D3DBLENDOP_ADD));
    TRY("Restore source", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRCBLEND, D3DBLEND_ONE));
    TRY("Restore destination", IDirect3DDevice9_SetRenderState(dev, D3DRS_DESTBLEND, D3DBLEND_ZERO));
    return TRUE;
}
