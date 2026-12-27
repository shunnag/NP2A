// Exercise a real D3D9 program through both vertex processors. The
// matrix ends at c255. The draw depends on i15, b15, aL and a0, with a
// local definition overriding the application's zero value for c245.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexShader9 *vertex20;

// All eight simultaneous streams are needed. Fog runs from -0.5 to
// 1.5 across the quad and must saturate *after* interpolation. v1.a
// in the pixel shader still contains the separate specular alpha.
static IDirect3DVertexShader9 *fog_vs;
static IDirect3DPixelShader9 *fog_ps, *pair_ps;
static IDirect3DVertexDeclaration9 *fog_decl;
static IDirect3DVertexBuffer9 *fog_stream[8];

static void release_fog_streams(void)
{
    for (unsigned i = 0; i < 8; ++i) if (fog_stream[i]) {
        IDirect3DVertexBuffer9_Release(fog_stream[i]);
        fog_stream[i] = NULL;
    }
}

static unsigned fog20_color(unsigned x)
{
    return (x < 32 ? 0 : x >= 96 ? 128 : 2*x - 63) * 0x010101;
}

static BOOL draw_fog20(BOOL paired)
{
    static const DWORD vertex[] = {
        D3DVS_VERSION(2, 0),
        0x0200001f, 0x80000000, 0x900f0000,
        0x0200001f, 0x8000000a, 0x900f0001,
        0x0200001f, 0x80000005, 0x900f0002,
        0x0200001f, 0x80010005, 0x900f0003,
        0x0200001f, 0x80020005, 0x900f0004,
        0x0200001f, 0x80030005, 0x900f0005,
        0x0200001f, 0x80040005, 0x900f0006,
        0x0200001f, 0x80050005, 0x900f0007,
        0x05000051, 0xa00f0000, 0x3f400000, 0x3f400000, 0, 0,
        0x02000001, 0xc00f0000, 0x90e40000,             // mov oPos, v0
        0x02000001, 0xd00f0000, 0x90e40001,             // mov oD0, v1
        0x02000001, 0xd00f0001, 0x90e40001,             // mov oD1, v1
        0x02000001, 0xe0030000, 0xa0e40000,             // select white texel
        0x02000001, 0x80010000, 0x90000002,             // mov r0.x, v2.x
        0x03000002, 0x80010000, 0x80000000, 0x90000003,
        0x03000002, 0x80010000, 0x80000000, 0x90000004,
        0x03000002, 0x80010000, 0x80000000, 0x90000005,
        0x03000002, 0x80010000, 0x80000000, 0x90000006,
        0x03000002, 0xc00f0001, 0x80000000, 0x90000007, // add oFog, r0.x, v7.x
        D3DVS_END()
    };
    static const DWORD pixel[] = {
        D3DPS_VERSION(1, 1), D3DSIO_TEX, 0xb00f0000,
        D3DSIO_MUL, 0x800f0000, 0xb0e40000, 0x90ff0001, D3DPS_END()
    };
    // Compute the same ramp with a 2.0 program. The signed temporary
    // and the local c31 override must both survive the vertex bindings.
    static const DWORD pair[] = {
        D3DPS_VERSION(2, 0),
        0x0200001f, 0x80000000, 0x900f0001, // dcl v1
        0x0200001f, 0x80000000, 0xb0030000, // dcl t0.xy
        0x0200001f, 0x90000000, 0xa00f0800, // dcl_2d s0
        0x05000051, 0xa00f001f, 0x3f800000, 0x3f800000, 0x3f800000, 0x3f800000,
        0x03000042, 0x800f000b, 0xb0e40000, 0xa0e40800, // texld r11, t0, s0
        0x03000002, 0x800f0000, 0x90ff0001, 0xa1e4001f, // add r0, v1.a, -c31
        0x02000023, 0x800f0000, 0x80e40000, // abs r0, r0
        // The NT5 runtime rejects a raw D3DSIO_SUB in this ps_2_0
        // program. Encode the difference with a negated ADD operand.
        0x03000002, 0x800f0001, 0x80e4000b, 0x81e40000, // add r1, r11, -r0
        0x02000001, 0x800f0800, 0x80e40001, D3DPS_END()
    };
    static const D3DVERTEXELEMENT9 layout[] = {
        {0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
        {1,0,D3DDECLTYPE_D3DCOLOR,0,D3DDECLUSAGE_COLOR,0},
        {2,0,D3DDECLTYPE_FLOAT1,0,D3DDECLUSAGE_TEXCOORD,0},
        {3,0,D3DDECLTYPE_FLOAT1,0,D3DDECLUSAGE_TEXCOORD,1},
        {4,0,D3DDECLTYPE_FLOAT1,0,D3DDECLUSAGE_TEXCOORD,2},
        {5,0,D3DDECLTYPE_FLOAT1,0,D3DDECLUSAGE_TEXCOORD,3},
        {6,0,D3DDECLTYPE_FLOAT1,0,D3DDECLUSAGE_TEXCOORD,4},
        {7,0,D3DDECLTYPE_FLOAT1,0,D3DDECLUSAGE_TEXCOORD,5}, D3DDECL_END()
    };
    if (!fog_decl) TRY("Fog declaration", IDirect3DDevice9_CreateVertexDeclaration(dev, layout, &fog_decl));
    if (!fog_vs) TRY("Fog vertex shader", IDirect3DDevice9_CreateVertexShader(dev, vertex, &fog_vs));
    if (paired && !pair_ps) TRY("Pair ps_2_0", IDirect3DDevice9_CreatePixelShader(dev, pair, &pair_ps));
    if (!paired && !fog_ps) TRY("Fog pixel shader", IDirect3DDevice9_CreatePixelShader(dev, pixel, &fog_ps));
    TRY("Set fog declaration", IDirect3DDevice9_SetVertexDeclaration(dev, fog_decl));
    TRY("Set fog vertex shader", IDirect3DDevice9_SetVertexShader(dev, fog_vs));
    TRY("Set fog pixel shader", IDirect3DDevice9_SetPixelShader(dev, paired ? pair_ps : fog_ps));
    TRY("Set fog", IDirect3DDevice9_SetRenderState(dev, D3DRS_FOGENABLE, TRUE));
    TRY("Fog texture", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)texture));
    for (unsigned i = 0; i < 8; ++i) {
        unsigned step = i == 0 ? 12 : i == 7 ? 8 : 4, offset = i * 4;
        DWORD flags = D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC;
        BYTE *p = NULL;
        TRY("Fog buffer", IDirect3DDevice9_CreateVertexBuffer(dev, offset + 8*step, flags, 0,
                                                              D3DPOOL_DEFAULT, &fog_stream[i], NULL));
        TRY("Fog lock", IDirect3DVertexBuffer9_Lock(fog_stream[i], 0, 0, (void **)&p, D3DLOCK_DISCARD));
        for (unsigned j = 0; j < 8; ++j) {
            float *v = (float *)(p + offset + j * step);
            if (i == 0) {
                v[0] = ((j & 1 ? SIDE : -SIDE) - 1.f) / width;
                v[1] = ((j & 2 ? -SIDE : SIDE) + 1.f) / height;
                v[2] = j >= 4 ? .75f : .25f;
            } else if (i == 1) *(DWORD *)v = j >= 4 ? 0 : 0x80000000;
            else *v = i == 2 ? (j & 1 ? .875f : -1.125f) : .125f;
        }
        TRY("Fog unlock", IDirect3DVertexBuffer9_Unlock(fog_stream[i]));
        TRY("Set fog stream", IDirect3DDevice9_SetStreamSource(dev, i, fog_stream[i], offset, step));
    }
    for (unsigned j = 0; j < 2; ++j)
        TRY("Draw fog", IDirect3DDevice9_DrawPrimitive(dev, D3DPT_TRIANGLESTRIP, j*4, 2));
    for (unsigned i = 0; i < 8; ++i)
        TRY("Unset fog stream", IDirect3DDevice9_SetStreamSource(dev, i, NULL, 0, 0));
    TRY("Unset fog", IDirect3DDevice9_SetRenderState(dev, D3DRS_FOGENABLE, FALSE));
    TRY("Clear fog texture", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    TRY("Unset fog VS", IDirect3DDevice9_SetVertexShader(dev, NULL));
    TRY("Unset fog PS", IDirect3DDevice9_SetPixelShader(dev, NULL));
    return TRUE;
}

static unsigned vs20_color(unsigned x, unsigned y)
{
    static const unsigned map[4] = {0xff0000, 0x00ff00, 0x0000ff, 0xffffff};
    return map[(y >= SIDE / 2) * 2 + (x >= SIDE / 2)] | (software ? 0xff0000 : 0x0000ff);
}

static BOOL draw_vs20(void)
{
    static const DWORD code[] = {
        D3DVS_VERSION(2, 0),
        0x0200001f, 0x80000000, 0x900f0000, // dcl_position v0
        0x0200001f, 0x8000000a, 0x900f0001, // dcl_color v1
        0x0200001f, 0x80000005, 0x900f0002, // dcl_texcoord v2
        0x05000051, 0xa00f00f5, 0x3f800000, 0x3f800000, 0x3f800000, 0x3f800000,
        0x03000014, 0xc00f0000, 0x90e40000, 0xa0e400fc, // m4x4 oPos, v0, c252
        0x02000001, 0x800f0000, 0xa0e400f4,             // mov r0, c244
        0x0200001b, 0xf0e40800, 0xf0e4000f,             // loop aL, i15
        0x04000002, 0x800f0000, 0x80e40000, 0xa0e420fa, 0xf0e40800,
        0x0000001d,                                     // endloop
        0x01000028, 0xe0e4080f,                         // if b15
        0x0200002e, 0xb0010000, 0xa00000f3,             // mova a0.x, c243.x
        0x04000005, 0x800f0001, 0x90e40001, 0xa0e420f3, 0xb0000000,
        0x0000002a,                                     // else
        0x02000001, 0x800f0001, 0xa0e400f4,             // mov r1, c244
        0x0000002b,                                     // endif
        0x03000005, 0xd00f0000, 0x80e40000, 0x80e40001, // mul oD0, r0, r1
        0x02000001, 0xe0030000, 0x90e40002,             // mov oT0.xy, v2
        D3DVS_END()
    };
    static const float low[3][4] = {{2, 0, 0, 0}};
    static const float high[6][4] = {
        {.25f, .25f, .25f, .25f}, {.75f, .75f, .75f, .75f},
        {1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}
    };
    static const int loops[4] = {2, 0, 1, 0};
    static const BOOL yes = TRUE;
    if (!shaders()) return FALSE;
    if (!vertex20) TRY("Create vs_2_0", IDirect3DDevice9_CreateVertexShader(dev, code, &vertex20));
    TRY("Set vs_2_0", IDirect3DDevice9_SetVertexShader(dev, vertex20));
    TRY("vs_2_0 c243", IDirect3DDevice9_SetVertexShaderConstantF(dev, 243, low[0], 3));
    TRY("vs_2_0 c250", IDirect3DDevice9_SetVertexShaderConstantF(dev, 250, high[0], 6));
    TRY("vs_2_0 i15", IDirect3DDevice9_SetVertexShaderConstantI(dev, 15, loops, 1));
    TRY("vs_2_0 b15", IDirect3DDevice9_SetVertexShaderConstantB(dev, 15, &yes, 1));
    TRY("vs_2_0 texture", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)texture));
    if (!draw(PROGRAM, FALSE) || !draw(PROGRAM, TRUE)) return FALSE;
    TRY("Unbind vs_2_0", IDirect3DDevice9_SetVertexShader(dev, NULL));
    TRY("Clear pixel shader", IDirect3DDevice9_SetPixelShader(dev, NULL));
    TRY("Clear vs_2_0 texture", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    return TRUE;
}
