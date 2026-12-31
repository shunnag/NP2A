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
    if (!set_unused_c7()) return FALSE;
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

// The last sampler's own coordinates never change across a triangle.
// The left half reads mip zero. On the right, each vertical pair spans
// two texels in the final address, even for a projected cube direction.
static IDirect3DTexture9 *dependent_map, *dependent_bump;
static IDirect3DCubeTexture9 *dependent_cube;
static IDirect3DPixelShader9 *dependent_ps;

static void release_dependent(void)
{
    if (dependent_ps) IDirect3DPixelShader9_Release(dependent_ps);
    if (dependent_map) IDirect3DTexture9_Release(dependent_map);
    if (dependent_bump) IDirect3DTexture9_Release(dependent_bump);
    if (dependent_cube) IDirect3DCubeTexture9_Release(dependent_cube);
    dependent_ps = NULL;
    dependent_map = dependent_bump = NULL;
    dependent_cube = NULL;
}

// Exercise the fixed-function path with no pixel shader. A signed
// displacement in alternate lanes creates a two-texel step in U, or
// cancels an existing one in Y. Only the right half is displaced.
static BOOL prepare_bump_mip(BOOL cancel)
{
    TRY("Bump map", IDirect3DDevice9_CreateTexture(dev, SIDE, SIDE, 1, 0, D3DFMT_V8U8,
                                                   D3DPOOL_MANAGED, &dependent_bump, NULL));
    D3DLOCKED_RECT lock;
    TRY("Lock bump", IDirect3DTexture9_LockRect(dependent_bump, 0, &lock, NULL, 0));
    for (unsigned y = 0; y < SIDE; ++y) {
        WORD *row = (WORD *)((BYTE *)lock.pBits + y * lock.Pitch);
        for (unsigned x = 0; x < SIDE; ++x)
            row[x] = x >= SIDE/2 && ((cancel ? y : x) & 1) ? 0x007f : 0;
    }
    TRY("Unlock bump", IDirect3DTexture9_UnlockRect(dependent_bump, 0));
    return TRUE;
}

static BOOL draw_bump_mip(unsigned pass)
{
    typedef struct { float x, y, z, rw; DWORD color; float t[6][2]; } Vertex;
    Vertex v[4];
    BOOL cancel = pass == BUMP_MIDDLE || pass == BUMP_SIX;
    unsigned b = pass == BUMP_SIX ? 4 : pass == BUMP_FOUR ? 2 : pass == BUMP_MIDDLE ? 1 : 0;
    for (unsigned i = 0; i < 4; ++i) {
        float u = (float)(i & 1), t = (float)(i >> 1);
        float x = (width - SIDE) / 2.f + u * SIDE - .5f;
        float y = (height - SIDE) / 2.f + t * SIDE - .5f;
        v[i] = (Vertex){x, y, .5f, 1, 0xffffffff, {{0}}};
        for (unsigned j = 0; j < b; ++j) v[i].t[j][0] = v[i].t[j][1] = .75f;
        v[i].t[b][0] = u;
        v[i].t[b][1] = t;
        v[i].t[b+1][0] = cancel ? t*(SIDE/4) : .25f;
        v[i].t[b+1][1] = .25f;
    }
    TRY("Bump FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX6));
    for (unsigned j = 0; j < b; ++j) {
        TRY("Bump base", IDirect3DDevice9_SetTexture(dev, j, (IDirect3DBaseTexture9 *)texture));
        TRY("Base colour", IDirect3DDevice9_SetTextureStageState(dev, j, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
    }
    TRY("Bump source", IDirect3DDevice9_SetTexture(dev, b, (IDirect3DBaseTexture9 *)dependent_bump));
    TRY("Displacement", IDirect3DDevice9_SetTextureStageState(dev, b, D3DTSS_COLOROP, D3DTOP_BUMPENVMAP));
    TRY("Bump U", IDirect3DDevice9_SetTextureStageState(dev, b, D3DTSS_BUMPENVMAT00,
                                                       cancel ? 0xbe800000 : 0x3e800000)); // -/+ .25
    TRY("Bump target", IDirect3DDevice9_SetTexture(dev, b+1, (IDirect3DBaseTexture9 *)dependent_map));
    TRY("Select mip", IDirect3DDevice9_SetTextureStageState(dev, b+1, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
    TRY("Point mip", IDirect3DDevice9_SetSamplerState(dev, b+1, D3DSAMP_MIPFILTER, D3DTEXF_POINT));
    TRY("Draw bump", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Vertex)));
    TRY("Reset mip", IDirect3DDevice9_SetSamplerState(dev, b+1, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    TRY("Reset matrix", IDirect3DDevice9_SetTextureStageState(dev, b, D3DTSS_BUMPENVMAT00, 0));
    for (unsigned j = 0; j <= b+1; ++j) {
        TRY("Reset colour", IDirect3DDevice9_SetTextureStageState(dev, j, D3DTSS_COLOROP,
                                                                 j ? D3DTOP_DISABLE : D3DTOP_MODULATE));
        TRY("Reset bump", IDirect3DDevice9_SetTexture(dev, j, NULL));
    }
    return TRUE;
}

static BOOL prepare_dependent(unsigned pass)
{
    static const DWORD plane[] = {
        D3DPS_VERSION(1,1), D3DSIO_TEXCOORD,0xb00f0000,
        D3DSIO_TEXM3x2PAD,0xb00f0001,0xb0e40000, D3DSIO_TEXM3x2TEX,0xb00f0002,0xb0e40000,
        D3DSIO_MOV,0x800f0000,0xb0e40002, D3DPS_END()
    };
    static const DWORD cube[] = {
        D3DPS_VERSION(1,1), D3DSIO_TEXCOORD,0xb00f0000,
        D3DSIO_TEXM3x3PAD,0xb00f0001,0xb0e40000, D3DSIO_TEXM3x3PAD,0xb00f0002,0xb0e40000,
        D3DSIO_TEXM3x3TEX,0xb00f0003,0xb0e40000, D3DSIO_MOV,0x800f0000,0xb0e40003, D3DPS_END()
    };
    static const DWORD rgb[] = {
        D3DPS_VERSION(1,2), D3DSIO_TEXCOORD,0xb00f0000,
        D3DSIO_TEXREG2RGB,0xb00f0001,0xb0e40000, D3DSIO_MOV,0x800f0000,0xb0e40001, D3DPS_END()
    };
    const DWORD *code = pass == MIP_PLANE ? plane : pass == MIP_CUBE ? cube : rgb;
    if (pass >= BUMP_FIRST) {
        if (!prepare_bump_mip(pass == BUMP_MIDDLE || pass == BUMP_SIX)) return FALSE;
    } else TRY("Dependent ps_1_x", IDirect3DDevice9_CreatePixelShader(dev, code, &dependent_ps));
    if (pass != MIP_CUBE && pass != MIP_RGB)
        TRY("Dependent 2D", IDirect3DDevice9_CreateTexture(dev, 8, 8, 4, 0, D3DFMT_A8R8G8B8,
                                                            D3DPOOL_MANAGED, &dependent_map, NULL));
    else
        TRY("Dependent cube", IDirect3DDevice9_CreateCubeTexture(dev, 8, 4, 0, D3DFMT_A8R8G8B8,
                                                                  D3DPOOL_MANAGED, &dependent_cube, NULL));
    const DWORD colors[] = {0xffff0000,0xff00ff00,0xff0000ff,0xffffffff};
    for (unsigned side = 0; side < (dependent_cube ? 6u : 1u); ++side) for (unsigned l = 0; l < 4; ++l) {
        D3DLOCKED_RECT lock;
        TRY("Lock dependent mip", dependent_cube ?
            IDirect3DCubeTexture9_LockRect(dependent_cube, (D3DCUBEMAP_FACES)side, l, &lock, NULL, 0) :
            IDirect3DTexture9_LockRect(dependent_map, l, &lock, NULL, 0));
        for (unsigned y = 0; y < (8u >> l); ++y) {
            DWORD *p = (DWORD *)((BYTE *)lock.pBits + y * lock.Pitch);
            for (unsigned x = 0; x < (8u >> l); ++x) p[x] = colors[l];
        }
        TRY("Unlock dependent mip", dependent_cube ?
            IDirect3DCubeTexture9_UnlockRect(dependent_cube, (D3DCUBEMAP_FACES)side, l) :
            IDirect3DTexture9_UnlockRect(dependent_map, l));
    }
    return TRUE;
}

static BOOL draw_dependent(unsigned pass)
{
    unsigned j = pass == MIP_PLANE ? 2 : pass == MIP_CUBE ? 3 : 1;
    IDirect3DBaseTexture9 *map = dependent_cube ? (IDirect3DBaseTexture9 *)dependent_cube :
                                                  (IDirect3DBaseTexture9 *)dependent_map;
    DWORD fvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX4 |
                D3DFVF_TEXCOORDSIZE3(0) | D3DFVF_TEXCOORDSIZE3(1) |
                D3DFVF_TEXCOORDSIZE3(2) | D3DFVF_TEXCOORDSIZE3(3);
    TRY("Dependent FVF", IDirect3DDevice9_SetFVF(dev, fvf));
    TRY("Dependent sampler", IDirect3DDevice9_SetTexture(dev, j, map));
    TRY("Dependent mip", IDirect3DDevice9_SetSamplerState(dev, j, D3DSAMP_MIPFILTER, D3DTEXF_POINT));
    TRY("Set dependent ps", IDirect3DDevice9_SetPixelShader(dev, dependent_ps));
    for (unsigned half = 0; half < 2; ++half) for (unsigned y = 0; y < SIDE; y += 2) {
        typedef struct { float x,y,z,rw; DWORD color; float t[4][3]; } Vertex;
        Vertex v[4];
        for (unsigned i = 0; i < 4; ++i) {
            float a = (width-SIDE)*.5f + (half+(i&1))*(SIDE/2) - .5f;
            float b = (height-SIDE)*.5f + y + (i&2) - .5f;
            float z = half && (i&2) ? (pass == MIP_PLANE ? .5f : 1.f) : 0.f;
            v[i] = (Vertex){a,b,.25f,1,0xffffffff,{{1,0,z},{1,0,0},{0,1,0},{0,0,1}}};
            if (pass == MIP_PLANE) {
                v[i].t[2][1] = 0;
                v[i].t[2][2] = 1;
            }
        }
        TRY("Draw dependent pair", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Vertex)));
    }
    TRY("Clear dependent ps", IDirect3DDevice9_SetPixelShader(dev, NULL));
    TRY("Clear dependent sampler", IDirect3DDevice9_SetTexture(dev, j, NULL));
    TRY("Clear dependent mip", IDirect3DDevice9_SetSamplerState(dev, j, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    return TRUE;
}
