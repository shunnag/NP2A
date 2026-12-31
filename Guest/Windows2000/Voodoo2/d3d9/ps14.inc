// Two phases of ps_1_4, with a fresh depth and a dependent texture
// fetch. All six stages must stay bound across the phase boundary.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *depth14, *color14;

static unsigned shader14_color(unsigned x, unsigned y)
{
    if (x < 48) return 0xffff00;
    if (y < 64) return x < 64 ? 0xff0000 : 0x00ff00;
    return x < 64 ? 0x0000ff : 0xffffff;
}

static BOOL draw_shader14(void)
{
    static const DWORD depth[] = {
        D3DPS_VERSION(1, 4),
        D3DSIO_TEXCOORD, 0x80070005, 0xb0e40005, // texcrd r5.rgb, t5
        D3DSIO_PHASE,
        D3DSIO_TEXDEPTH, 0x800f0005,             // texdepth r5
        D3DSIO_MOV, 0x800f0000, 0x90e40000,
        D3DPS_END()
    };
    static const DWORD colors[] = {
        D3DPS_VERSION(1, 4),
        D3DSIO_TEX, 0x800f0000, 0xb0e40000,      // red
        D3DSIO_TEX, 0x800f0001, 0xb0e40001,      // green
        D3DSIO_TEX, 0x800f0002, 0xb0e40002,      // blue
        D3DSIO_TEX, 0x800f0003, 0xb0e40003,      // white
        D3DSIO_TEX, 0x800f0004, 0xb0e40004,      // green
        D3DSIO_TEXCOORD, 0x80070005, 0xb0e40005,
        D3DSIO_MUL, 0x80070000, 0x80000000, 0x80550001, // r0.r * r1.g
        D3DSIO_MUL, 0x80070000, 0x80e40000, 0x80aa0002, // * r2.b
        D3DSIO_MUL, 0x80070000, 0x80e40000, 0x80e40003, // * r3
        D3DSIO_MUL, 0x80070000, 0x80e40000, 0x80550004, // * r4.g
        D3DSIO_PHASE,
        D3DSIO_TEX, 0x800f0005, 0x89e40005,      // texld r5, r5_dz
        D3DSIO_MUL, 0x80070000, 0x80e40000, 0x80e40005,
        D3DSIO_MOV, 0x80080000, 0x90ff0000,
        D3DPS_END()
    };
    typedef struct { float x, y, z, rw; DWORD color; float t[6][3]; } Vertex;
    if (!depth14) TRY("Create ps_1_4 Z", IDirect3DDevice9_CreatePixelShader(dev, depth, &depth14));
    if (!color14) TRY("Create ps_1_4 RGB", IDirect3DDevice9_CreatePixelShader(dev, colors, &color14));
    DWORD fvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX6;
    for (unsigned i = 0; i < 6; ++i) fvf |= D3DFVF_TEXCOORDSIZE3(i);
    TRY("ps_1_4 FVF", IDirect3DDevice9_SetFVF(dev, fvf));
    if (!set_unused_c7()) return FALSE;
    for (unsigned layer = 0; layer < 2; ++layer) {
        Vertex v[4];
        for (unsigned i = 0; i < 4; ++i) {
            float u = (float)(i & 1), t = (float)(i >> 1);
            float x = (width - SIDE) / 2.f + u * SIDE - .5f;
            float y = (height - SIDE) / 2.f + t * SIDE - .5f;
            v[i] = (Vertex){x, y, layer ? .375f : .875f, 1, 0xffffff00,
                            {{.25f,.25f,1}, {.75f,.25f,1}, {.25f,.75f,1},
                             {.75f,.75f,1}, {.75f,.25f,1},
                             {layer ? .5f*u : u, layer ? .5f*t : 1.f, .5f}}};
        }
        TRY("Select ps_1_4", IDirect3DDevice9_SetPixelShader(dev, layer ? color14 : depth14));
        if (layer) for (unsigned i = 0; i < 6; ++i)
            TRY("Bind ps_1_4", IDirect3DDevice9_SetTexture(dev, i, (IDirect3DBaseTexture9 *)texture));
        TRY("Draw ps_1_4", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Vertex)));
    }
    for (unsigned i = 0; i < 6; ++i)
        TRY("Unbind ps_1_4", IDirect3DDevice9_SetTexture(dev, i, NULL));
    TRY("Clear ps_1_4", IDirect3DDevice9_SetPixelShader(dev, NULL));
    return TRUE;
}

// Fixed function uses the same six bindings as ps_1_4 on NT5.
// Modulate white everywhere except stage 4 in the upper half, and
// stage 5 in the reflected lower half. Omitting either changes RGB.
static unsigned six_color(unsigned x, unsigned y)
{
    if (y >= 64) x = 127 - x;
    if (y % 64 < 32) return x < 64 ? 0xff0000 : 0x00ff00;
    return x < 64 ? 0x0000ff : 0xffffff;
}

static BOOL draw_six(void)
{
    typedef struct { float x, y, z, rw; DWORD color; float t[6][2]; } Six;
    DWORD fvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX6;
    TRY("Six stages FVF", IDirect3DDevice9_SetFVF(dev, fvf));
    for (unsigned i = 0; i < 6; ++i) {
        TRY("Six textures", IDirect3DDevice9_SetTexture(dev, i, (IDirect3DBaseTexture9 *)texture));
        TRY("Modulate", IDirect3DDevice9_SetTextureStageState(dev, i, D3DTSS_COLOROP, D3DTOP_MODULATE));
        TRY("Select alpha", IDirect3DDevice9_SetTextureStageState(dev, i, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1));
    }
    for (unsigned half = 0; half < 2; ++half) {
        Six v[4];
        for (unsigned i = 0; i < 4; ++i) {
            float u = (float)(i & 1), t = (float)(i >> 1);
            float x = (width - SIDE) / 2.f + u * SIDE - .5f;
            float y = (height - SIDE) / 2.f + (half + t) * (SIDE / 2) - .5f;
            v[i].x = x;
            v[i].y = y;
            v[i].z = .375f;
            v[i].rw = 1.f;
            v[i].color = 0xffffffff;
            for (unsigned j = 0; j < 6; ++j) {
                v[i].t[j][0] = j == 4 + half ? (half ? 1.f-u : u) : .75f;
                v[i].t[j][1] = j == 4 + half ? t : .75f;
            }
        }
        TRY("Draw six stages", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Six)));
    }
    for (unsigned i = 0; i < 6; ++i) {
        TRY("Unbind six", IDirect3DDevice9_SetTexture(dev, i, NULL));
        if (i) {
            TRY("End color", IDirect3DDevice9_SetTextureStageState(dev, i, D3DTSS_COLOROP, D3DTOP_DISABLE));
            TRY("End alpha", IDirect3DDevice9_SetTextureStageState(dev, i, D3DTSS_ALPHAOP, D3DTOP_DISABLE));
        }
    }
    return TRUE;
}
