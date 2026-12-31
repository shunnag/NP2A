// One draw covers all four columns of the test patch. The
// position and colour advance independently of the mesh's vertex index.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexDeclaration9 *instance_layout;
static IDirect3DVertexShader9 *instance_shader[2];
static IDirect3DVertexBuffer9 *instance_vb[3];
static IDirect3DIndexBuffer9 *instance_ib;

static void release_instances(void)
{
    if (instance_ib) IDirect3DIndexBuffer9_Release(instance_ib);
    instance_ib = NULL;
    for (unsigned i = 0; i < 3; ++i) {
        if (instance_vb[i]) IDirect3DVertexBuffer9_Release(instance_vb[i]);
        instance_vb[i] = NULL;
    }
}

static DWORD instance_color(unsigned pass, unsigned x)
{
    static const DWORD rgb[4] = {0xff0000, 0x00ff00, 0x0000ff, 0xffff00};
    unsigned i = x / (SIDE / 4);
    if (pass == INSTANCE_FOUR) return rgb[0];
    if (pass == INSTANCE_THREE) return rgb[i == 3];
    return rgb[pass == INSTANCE_DIV ? i / 2 : i];
}

static BOOL draw_instances(unsigned pass)
{
    static const DWORD code[] = {
        D3DVS_VERSION(2,0),
        0x0200001f,0x80000000,0x900f0000, // dcl_position v0
        0x0200001f,0x80000005,0x900f0001, // dcl_texcoord v1
        0x0200001f,0x8000000a,0x900f0002, // dcl_color v2
        0x02000001,0x800f0000,0x90e40000,
        0x03000002,0xc0030000,0x80e40000,0x90e40001,
        0x02000001,0xc00c0000,0x80e40000,
        0x02000001,0xd00f0000,0x90e40002, D3DVS_END()
    };
    // Software-only vertex shader 3.0. Both outputs have FVF
    // equivalents so the rasterizer can use the diffuse colour.
    static const DWORD code_sw[] = {
        D3DVS_VERSION(3,0),
        0x0200001f,0x80000000,0x900f0000,
        0x0200001f,0x80000005,0x900f0001,
        0x0200001f,0x8000000a,0x900f0002,
        0x0200001f,0x80000000,0xe00f0000,
        0x0200001f,0x8000000a,0xe00f0001,
        0x02000001,0x800f0000,0x90e40000,
        0x03000002,0x80030000,0x80e40000,0x90e40001,
        0x02000001,0xe00f0000,0x80e40000,
        0x02000001,0xe00f0001,0x90e40002, D3DVS_END()
    };
    static const D3DVERTEXELEMENT9 elements[] = {
        {0,0,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_POSITION,0},
        {1,0,D3DDECLTYPE_FLOAT2,0,D3DDECLUSAGE_TEXCOORD,0},
        {2,0,D3DDECLTYPE_D3DCOLOR,0,D3DDECLUSAGE_COLOR,0},
        D3DDECL_END()
    };
    if (!instance_layout)
        TRY("Instance layout", IDirect3DDevice9_CreateVertexDeclaration(dev,elements,&instance_layout));
    BOOL expanded = software && pass >= INSTANCE_THREE;
    IDirect3DVertexShader9 **shader = &instance_shader[expanded];
    if (!*shader) TRY("Instance shader", IDirect3DDevice9_CreateVertexShader(dev,expanded ? code_sw : code,shader));
    TRY("Instance texture", IDirect3DDevice9_SetTexture(dev,0,NULL));
    TRY("Instance declaration", IDirect3DDevice9_SetVertexDeclaration(dev,instance_layout));
    TRY("Instance program", IDirect3DDevice9_SetVertexShader(dev,*shader));

    DWORD usage = D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC;
    if (software) usage |= D3DUSAGE_SOFTWAREPROCESSING;
    unsigned divisor = pass - INSTANCE_ONCE + 1;
    static const WORD pattern[6] = {0,1,2,2,1,3};
    static const DWORD stride[] = {16,8,4};
    for (unsigned i = 0; i < 3; ++i) {
        unsigned prefix = 4 * (i + 1);
        unsigned records = i == 2 ? 1 + 3 / divisor : !i && expanded ? 24 : 4;
        unsigned size = prefix + records * stride[i];
        TRY("Instance VB", IDirect3DDevice9_CreateVertexBuffer(dev,size,usage,0,D3DPOOL_DEFAULT,&instance_vb[i],NULL));
        BYTE *data;
        IDirect3DVertexBuffer9 *buf = instance_vb[i];
        TRY("Instance lock", IDirect3DVertexBuffer9_Lock(buf,0,0,(void **)&data,D3DLOCK_DISCARD));
        for (unsigned j = 0; j < records; ++j) {
            float *v = (float *)(data + prefix + j * stride[i]);
            if (!i) {
                unsigned corner = expanded ? pattern[j % 6] : j;
                v[0] = ((corner & 1 ? -SIDE/2 : -SIDE) - 1.f) / width;
                v[1] = ((corner & 2 ? -SIDE : SIDE) + 1.f) / height;
                v[2] = .25f;
                v[3] = 1.f;
            } else if (i == 1) {
                v[0] = (SIDE / 2.f) * j / width;
                v[1] = 0.f;
            } else {
                static const DWORD colors[4] = {0xffff0000,0xff00ff00,0xff0000ff,0xffffff00};
                *(DWORD *)v = colors[j];
            }
        }
        TRY("Instance unlock", IDirect3DVertexBuffer9_Unlock(buf));
        TRY("Instance source", IDirect3DDevice9_SetStreamSource(dev,i,buf,prefix,stride[i]));
    }
    unsigned minimum = pass == INSTANCE_DIV ? 5 : 0;
    if (!expanded) {
        TRY("Instance IB", IDirect3DDevice9_CreateIndexBuffer(dev,16,usage,D3DFMT_INDEX16,D3DPOOL_DEFAULT,&instance_ib,NULL));
        WORD *idx;
        TRY("Instance IB lock", IDirect3DIndexBuffer9_Lock(instance_ib,0,0,(void **)&idx,D3DLOCK_DISCARD));
        for (unsigned j = 0; j < 6; ++j) idx[2+j] = pattern[j] + minimum;
        TRY("Instance IB unlock", IDirect3DIndexBuffer9_Unlock(instance_ib));
        TRY("Instance indices", IDirect3DDevice9_SetIndices(dev,instance_ib));
    }
    BOOL state = !software && pass == INSTANCE_THREE;
    if (state) TRY("Instance begin", IDirect3DDevice9_BeginStateBlock(dev));
    UINT freq[] = {D3DSTREAMSOURCE_INDEXEDDATA | 4, D3DSTREAMSOURCE_INSTANCEDATA | 1,
                   D3DSTREAMSOURCE_INSTANCEDATA | divisor};
    if (expanded) {
        // The non-indexed SWVP path counts vertices, not instances.
        freq[0] = 1;
        freq[1] = 6;
        freq[2] = 6 * divisor;
    }
    for (unsigned i = 0; i < 3; ++i)
        TRY("Instance divisor", IDirect3DDevice9_SetStreamSourceFreq(dev,i,freq[i]));
    if (state) {
        IDirect3DStateBlock9 *block;
        TRY("Instance end", IDirect3DDevice9_EndStateBlock(dev,&block));
        HRESULT status = IDirect3DStateBlock9_Apply(block);
        IDirect3DStateBlock9_Release(block);
        TRY("Instance apply", status);
    }
    for (unsigned i = 0; i < 3; ++i) {
        UINT result;
        TRY("Instance query", IDirect3DDevice9_GetStreamSourceFreq(dev,i,&result));
        if (result != freq[i]) return fail("Instance divisor mismatch");
    }
    if (expanded) TRY("Instance unindexed", IDirect3DDevice9_DrawPrimitive(dev,D3DPT_TRIANGLELIST,0,8));
    else TRY("Instance draw", IDirect3DDevice9_DrawIndexedPrimitive(dev,D3DPT_TRIANGLELIST,-(INT)minimum,minimum,4,2,2));
    for (unsigned i = 0; i < 3; ++i) {
        TRY("Instance reset", IDirect3DDevice9_SetStreamSourceFreq(dev,i,1));
        TRY("Instance detach", IDirect3DDevice9_SetStreamSource(dev,i,NULL,0,0));
    }
    TRY("Instance detach IB", IDirect3DDevice9_SetIndices(dev,NULL));
    TRY("Instance unbind", IDirect3DDevice9_SetVertexShader(dev,NULL));
    return TRUE;
}
