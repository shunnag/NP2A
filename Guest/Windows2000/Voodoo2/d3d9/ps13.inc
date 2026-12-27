// Check replacement depth, a dependent dot matrix, DP4 and CMP
// against an integer, screen-space oracle. No D3DX or shader compiler.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *depth_ps, *matrix_ps;

static unsigned shader13_color(unsigned x, unsigned y)
{
    // The first layer writes (x + 0.5) / 128 wherever it beats
    // 0.5. The second layer at 0.375 wins from column 48 onwards.
    if (x < 48) return 0xff0000;
    return y < 64 ? 0x0000ff : 0x00ff00;
}

static BOOL draw_shader13(void)
{
    static const DWORD z_program[] = {
        D3DPS_VERSION(1, 3),
        D3DSIO_TEXCOORD, 0xb00f0000,
        D3DSIO_TEXM3x2PAD, 0xb00f0001, 0xb0e40000,
        D3DSIO_TEXM3x2DEPTH, 0xb00f0002, 0xb0e40000,
        D3DSIO_MOV, 0x800f0000, 0x90e40000,
        D3DPS_END()
    };
    static const DWORD colors[] = {
        D3DPS_VERSION(1, 2),
        D3DSIO_TEXCOORD, 0xb00f0000,
        D3DSIO_TEXM3x3PAD, 0xb00f0001, 0xb0e40000,
        D3DSIO_TEXM3x3PAD, 0xb00f0002, 0xb0e40000,
        D3DSIO_TEXM3x3, 0xb00f0003, 0xb0e40000,
        D3DSIO_DP4, 0x800f0001, 0xb0e40003, 0xa0e40000,
        D3DSIO_CMP, 0x800f0000, 0x82e40001, 0x90e40000, 0xa0e40001,
        D3DPS_END()
    };
    static const float c[] = {0, .5f, 0, .25f, 0, 0, 1, 1};
    typedef struct { float x, y, z, rw; DWORD color; float t[4][3]; } Vertex;
    if (!depth_ps) TRY("Create ps_1_3", IDirect3DDevice9_CreatePixelShader(dev, z_program, &depth_ps));
    if (!matrix_ps) TRY("Create ps_1_2", IDirect3DDevice9_CreatePixelShader(dev, colors, &matrix_ps));
    DWORD fvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX4 |
                D3DFVF_TEXCOORDSIZE3(0) | D3DFVF_TEXCOORDSIZE3(1) |
                D3DFVF_TEXCOORDSIZE3(2) | D3DFVF_TEXCOORDSIZE3(3);
    TRY("ps_1_3 FVF", IDirect3DDevice9_SetFVF(dev, fvf));
    TRY("ps_1_2 c0/c1", IDirect3DDevice9_SetPixelShaderConstantF(dev, 0, c, 2));
    for (unsigned layer = 0; layer < 2; ++layer) {
        Vertex v[4];
        for (unsigned i = 0; i < 4; ++i) {
            float u = (float)(i & 1), t = (float)(i >> 1);
            float x = (width - SIDE) / 2.f + u * SIDE - .5f;
            float y = (height - SIDE) / 2.f + t * SIDE - .5f;
            v[i] = (Vertex){x, y, layer ? .375f : .875f, 1, layer ? 0xff00ff00 : 0xffff0000,
                            {{u, layer ? t : 1.f, 0}, {1,0,0}, {0,1,0}, {0,0,1}}};
        }
        TRY("Select pixel shader", IDirect3DDevice9_SetPixelShader(dev, layer ? matrix_ps : depth_ps));
        TRY("Draw pixel shader", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Vertex)));
    }
    TRY("Clear pixel shader", IDirect3DDevice9_SetPixelShader(dev, NULL));
    return TRUE;
}
