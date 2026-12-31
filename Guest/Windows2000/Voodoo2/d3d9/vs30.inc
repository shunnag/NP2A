// Independently exercise non-consecutive shader outputs and vertex
// samplers. PS3 reads the colour via a different register number.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexDeclaration9 *vs30_decl;
static IDirect3DVertexShader9 *vs30_shader[4];
static IDirect3DTexture9 *vs30_image;
static IDirect3DPixelShader9 *vs30_copy;

static DWORD vs30_color(unsigned pass)
{
    static const DWORD expected_rgb[] = {0x00ffff,0xff0000,0x00ff00,0x0000ff};
    return expected_rgb[pass - VS30_MOVE];
}

static BOOL vs30_bind_color(void)
{
    static const D3DVERTEXELEMENT9 input[] = {
        {0,0,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
        D3DDECL_END()
    };
    if (!vs30_decl)
        TRY("VS30 declaration", IDirect3DDevice9_CreateVertexDeclaration(dev,input,&vs30_decl));
    static const DWORD copy[] = {
        D3DPS_VERSION(3,0),
        0x0200001f,0x8000000a,0x900f0000,
        0x02000001,0x800f0800,0x90e40000,D3DPS_END()
    };
    if (!vs30_copy) TRY("VS30 paired PS", IDirect3DDevice9_CreatePixelShader(dev,copy,&vs30_copy));
    TRY("VS30 colour", IDirect3DDevice9_SetPixelShader(dev,vs30_copy));
    TRY("VS30 no texture", IDirect3DDevice9_SetTexture(dev,0,NULL));
    TRY("VS30 input", IDirect3DDevice9_SetVertexDeclaration(dev,vs30_decl));
    return TRUE;
}

static BOOL draw_vs30(unsigned pass)
{
    static const DWORD simple[] = {
        D3DVS_VERSION(3,0),
        0x0200001f,0x80000000,0x900f0000,
        0x0200001f,0x80000000,0xe00f0009,
        0x0200001f,0x8000000a,0xe00f0007,
        0x02000001,0xe00f0009,0x90e40000,
        0x02000001,0xe01f0007,0xabe4000a, D3DVS_END()
    };
    unsigned k = pass - VS30_MOVE, unit = k == 1 ? 0 : k == 2 ? 2 : 3;
    DWORD texture_read[] = {
        D3DVS_VERSION(3,0),
        0x0200001f,0x80000000,0x900f0000,
        0x0200001f,0x80000000,0xe00f0009,
        0x0200001f,0x8000000a,0xe00f0007,
        0x0200001f,0x90000000,0xa00f0800+unit,
        0x02000001,0xe00f0009,0x90e40000,
        0x02000001,0x800f001e,0xa0e4000a,             // mov r30, c10
        0x03000005,0x8004001e,0xa0aa000a,0xa0aa000a,  // mul r30.z, c10.z, c10.z
        0x0300005f,0x800f001f,k == 2 ? 0x80e4001e : 0xa0e4000a,0xa0e40800+unit,
        0x02000001,0xe00f0007,0x80e4001f, D3DVS_END()
    };
    DWORD sampler = D3DVERTEXTEXTURESAMPLER0 + unit;
    if (!vs30_shader[k])
        TRY("VS30 shader", IDirect3DDevice9_CreateVertexShader(dev,k ? texture_read : simple,&vs30_shader[k]));
    if (!vs30_bind_color()) return FALSE;
    TRY("VS30 program", IDirect3DDevice9_SetVertexShader(dev,vs30_shader[k]));
    const float value[] = {0.f,-1.f,2.f,1.f};
    // The green level still comes from W=1 when the unused Z overflows.
    const float coord[] = {.125f,.125f,k == 2 ? 0x1p80f : 0.f,k == 1 ? -1.f : k == 2 ? 1.f : 0.f};
    TRY("VS30 constant", IDirect3DDevice9_SetVertexShaderConstantF(dev,10,k ? coord : value,1));
    if (k) {
        if (!vs30_image) {
            TRY("VS30 image", IDirect3DDevice9_CreateTexture(dev,4,4,3,0,D3DFMT_A8R8G8B8,
                software ? D3DPOOL_SCRATCH : D3DPOOL_MANAGED,&vs30_image,NULL));
            for (unsigned j = 0; j < 3; ++j) {
                D3DLOCKED_RECT lock;
                TRY("VS30 lock", IDirect3DTexture9_LockRect(vs30_image,j,&lock,NULL,0));
                for (unsigned y=0; y<(4u>>j); ++y) {
                    DWORD *row = (DWORD *)((BYTE *)lock.pBits + y*lock.Pitch);
                    for (unsigned x=0; x<(4u>>j); ++x)
                        row[x] = 0xff000000u | (0xff0000u >> (8*j));
                }
                TRY("VS30 unlock", IDirect3DTexture9_UnlockRect(vs30_image,j));
            }
        }
        TRY("VS30 texture", IDirect3DDevice9_SetTexture(dev,sampler,(IDirect3DBaseTexture9 *)vs30_image));
        TRY("VS30 mip", IDirect3DDevice9_SetSamplerState(dev,sampler,D3DSAMP_MIPFILTER,D3DTEXF_POINT));
        TRY("VS30 level", IDirect3DDevice9_SetSamplerState(dev,sampler,D3DSAMP_MAXMIPLEVEL,k == 3 ? 2 : 0));
    }
    float quad[4][4];
    for (unsigned i=0; i<4; ++i) {
        quad[i][0] = ((i & 1 ? SIDE : -SIDE) - 1.f) / width;
        quad[i][1] = ((i & 2 ? -SIDE : SIDE) + 1.f) / height;
        quad[i][2] = .25f;
        quad[i][3] = 1.f;
    }
    TRY("VS30 draw", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,quad,16));
    if (k) {
        TRY("VS30 reset", IDirect3DDevice9_SetSamplerState(dev,sampler,D3DSAMP_MAXMIPLEVEL,0));
        TRY("VS30 detach", IDirect3DDevice9_SetTexture(dev,sampler,NULL));
    }
    TRY("VS30 unbind", IDirect3DDevice9_SetVertexShader(dev,NULL));
    TRY("VS30 reset PS", IDirect3DDevice9_SetPixelShader(dev,NULL));
    return TRUE;
}
