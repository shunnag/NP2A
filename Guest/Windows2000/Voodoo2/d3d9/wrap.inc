// Direct3D 9 coordinate wrapping on both sides of the interpolation seam.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Seam crossing from 15/16 to 3/16. Normally it crosses 1/2 at
// 7/12 of the edge. With coordinate wrapping it crosses 1 at 1/4.
static DWORD wrap_color(unsigned x, unsigned y)
{
    unsigned band = SIDE / 4, mask = wrap_fallback ? 0 : x / band;
    unsigned a = 2 * (x % band) + 1, b = 2*y + 1;
    BOOL u = mask & 1 ? 4*a < 2*band : 12*a < 14*band;
    BOOL v = mask & 2 ? 4*b < 2*SIDE : 12*b < 14*SIDE;
    return v ? (u ? 0xffffff : 0x0000ff) : (u ? 0x00ff00 : 0xff0000);
}

static BOOL draw_wrap(unsigned pass)
{
    BOOL model = pass == WRAP_MODEL, dual = pass == WRAP_DUAL, high = pass == WRAP_HIGH;
    unsigned sampler = high ? 15 : dual ? 1 : 0;
    DWORD fvf = (model ? D3DFVF_XYZ : D3DFVF_XYZRHW) |
                (high ? D3DFVF_TEX8 | 0x80000000u :
                 D3DFVF_DIFFUSE | (dual ? D3DFVF_TEX2 : D3DFVF_TEX1));
    TRY("Wrap FVF", IDirect3DDevice9_SetFVF(dev, fvf));
    if (high) {
        // Read both high components of the last coordinate, through
        // an unrelated sampler. The low components stay constant.
        static const DWORD lookup[] = {
            D3DPS_VERSION(2, 0),
            0x0200001f, 0x80000000, 0xb00f0007, // dcl t7
            0x0200001f, 0x90000000, 0xa00f080f, // dcl_2d s15
            0x02000001, 0x800f0000, 0xb0aa0007, // mov r0, t7.z
            0x02000001, 0x80020000, 0xb0ff0007, // mov r0.y, t7.w
            0x03000042, 0x800f0001, 0x80e40000, 0xa0e4080f, // texld r1, r0, s15
            0x02000001, 0x800f0800, 0x80e40001, // mov oC0, r1
            D3DPS_END()
        };
        IDirect3DPixelShader9 *shader;
        TRY("Wrap ps_2_0", IDirect3DDevice9_CreatePixelShader(dev, lookup, &shader));
        HRESULT bind = IDirect3DDevice9_SetPixelShader(dev, shader);
        IDirect3DPixelShader9_Release(shader);
        TRY("Wrap shader", bind);
    }
    if (dual) {
        TRY("First image", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)texture));
        TRY("Second colour", IDirect3DDevice9_SetTextureStageState(dev, 1, D3DTSS_COLOROP, D3DTOP_MODULATE));
    }
    TRY("Wrap image", IDirect3DDevice9_SetTexture(dev, sampler, (IDirect3DBaseTexture9 *)texture));
    for (unsigned i = 0; i < 4; ++i) {
        TRY("Wrap 0", IDirect3DDevice9_SetRenderState(dev, D3DRS_WRAP0, dual || high ? 3-i : i));
        if (dual) TRY("Wrap 1", IDirect3DDevice9_SetRenderState(dev, D3DRS_WRAP1, i));
        if (high) TRY("Wrap 7", IDirect3DDevice9_SetRenderState(dev, D3DRS_WRAP7, i << 2));
        typedef struct { Screen first; float u1, v1; } Pair;
        typedef struct { float x, y, z, rw, other[7][2], t[4]; } Last;
        Screen screen[4];
        Model object[4];
        Pair pair[4];
        Last last[4];
        for (unsigned j = 0; j < 4; ++j) {
            float x = (width-SIDE)/2.f + (SIDE/4)*(i + (j&1)) - .5f;
            float y = (height-SIDE)/2.f + SIDE*(j >> 1) - .5f;
            float u = (j&1) ? 3.f/16.f : 15.f/16.f;
            float v = (j&2) ? 3.f/16.f : 15.f/16.f;
            screen[j] = (Screen){x,y,.5f,1,0xffffffff,u,v};
            object[j] = (Model){2*x/width-1,1-2*y/height,.5f,0xffffffff,u,v};
            pair[j] = (Pair){{x,y,.5f,1,0xffffffff,.75f,.75f},u,v};
            last[j] = (Last){x,y,.5f,1,{{0}},{.25f,.25f,u,v}};
        }
        const void *data = high ? (void *)last : dual ? (void *)pair : model ? (void *)object : (void *)screen;
        unsigned stride = high ? sizeof *last : dual ? sizeof *pair : model ? sizeof *object : sizeof *screen;
        TRY("Wrap strip", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, data, stride));
    }
    TRY("Reset wrap 0", IDirect3DDevice9_SetRenderState(dev, D3DRS_WRAP0, 0));
    if (high) {
        TRY("Reset wrap 7", IDirect3DDevice9_SetRenderState(dev, D3DRS_WRAP7, 0));
        TRY("Clear shader", IDirect3DDevice9_SetPixelShader(dev, NULL));
    }
    if (dual) {
        TRY("Reset wrap 1", IDirect3DDevice9_SetRenderState(dev, D3DRS_WRAP1, 0));
        TRY("Disable second", IDirect3DDevice9_SetTextureStageState(dev, 1, D3DTSS_COLOROP, D3DTOP_DISABLE));
        TRY("Detach first", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    }
    TRY("Detach image", IDirect3DDevice9_SetTexture(dev, sampler, NULL));
    return TRUE;
}
