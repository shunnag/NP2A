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

static BOOL output_band(unsigned left, unsigned right, DWORD color, float z)
{
    typedef struct { float x, y, z, rw; DWORD color; } Corner;
    Corner v[4];
    for (unsigned i = 0; i < 4; ++i) {
        float x = (width - SIDE)/2.f + (i & 1 ? right : left) - .5f;
        float y = (height - SIDE)/2.f + (i & 2 ? SIDE : 0) - .5f;
        v[i] = (Corner){x, y, z, 1, color};
    }
    TRY("Output band", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof *v));
    return TRUE;
}

static BOOL draw_output(unsigned pass)
{
    TRY("Output FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    TRY("Output unbind", IDirect3DDevice9_SetTexture(dev, 0, NULL));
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
