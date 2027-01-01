// Distinct interpretations of the same vertex bytes. No D3DX dependency.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexDeclaration9 *shared_layout[4];
static IDirect3DVertexShader9 *shared_vs;
static IDirect3DVertexBuffer9 *shared_buffer;

static void release_shared(void)
{
    if (shared_buffer) IDirect3DVertexBuffer9_Release(shared_buffer);
    shared_buffer = NULL;
}

static DWORD shared_color(unsigned pass)
{
    static const DWORD colors[] = {0xff0000, 0x00ff00, 0x0000ff, 0xffff00};
    return colors[pass - SHARED_TYPE];
}

static BOOL draw_shared(unsigned pass)
{
    // R = COLOR0.x, G = COLOR1.x, B = COLOR1.y. D3DCOLOR and
    // UBYTE4N select different red/blue components at the same offset.
    static const DWORD code[] = {
        D3DVS_VERSION(2,0),
        0x0200001f,0x80000000,0x900f0000,
        0x0200001f,0x8000000a,0x900f0001,
        0x0200001f,0x8001000a,0x900f0002,
        0x02000001,0xc00f0000,0x90e40000,
        0x02000001,0xd0010000,0x90000001,
        0x02000001,0xd0020000,0x90000002,
        0x02000001,0xd0040000,0x90550002,
        0x02000001,0xd0080000,0x90ff0000, D3DVS_END()
    };
    enum { POS = D3DDECLUSAGE_POSITION, COLOR = D3DDECLUSAGE_COLOR };
    D3DVERTEXELEMENT9 elements[] = {
        {0, 0, D3DDECLTYPE_FLOAT4, 0, POS, 0},
        {0,16, D3DDECLTYPE_D3DCOLOR, 0, COLOR, 0},
        {0,16, D3DDECLTYPE_UBYTE4N, 0, COLOR, 1},
        D3DDECL_END()
    };
    BOOL second = pass == SHARED_STREAM;
    if (second) {
        elements[1].Stream = elements[2].Stream = 1;
        elements[1].Offset = elements[2].Offset = 0;
    } else if (pass == SHARED_PART || pass == SHARED_ORDER) {
        elements[1].Type = D3DDECLTYPE_FLOAT4;
        elements[2].Type = D3DDECLTYPE_FLOAT2;
        elements[2].Offset = pass == SHARED_PART ? 20 : 24;
        if (pass == SHARED_ORDER) {
            D3DVERTEXELEMENT9 first = elements[0];
            elements[0] = elements[2];
            elements[2] = first;
        }
    }
    unsigned index = pass - SHARED_TYPE;
    if (!shared_layout[index])
        TRY("Shared declaration", IDirect3DDevice9_CreateVertexDeclaration(dev, elements, &shared_layout[index]));
    if (!shared_vs) TRY("Shared shader", IDirect3DDevice9_CreateVertexShader(dev, code, &shared_vs));
    TRY("Shared texture", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    TRY("Shared layout", IDirect3DDevice9_SetVertexDeclaration(dev, shared_layout[index]));
    TRY("Shared vs", IDirect3DDevice9_SetVertexShader(dev, shared_vs));

    typedef struct { float p[4]; union { float f[4]; DWORD color; }; } Input;
    Input local[4], *data = local;
    BOOL direct = pass == SHARED_TYPE || pass == SHARED_ORDER;
    if (!direct) {
        BYTE *p;
        TRY("Shared buffer", IDirect3DDevice9_CreateVertexBuffer(dev, 8 + sizeof local,
            D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, 0, D3DPOOL_DEFAULT, &shared_buffer, NULL));
        TRY("Shared lock", IDirect3DVertexBuffer9_Lock(shared_buffer, 0, 0, (void **)&p, D3DLOCK_DISCARD));
        data = (Input *)(p + 8);
    }
    for (unsigned j = 0; j < 4; ++j) {
        float x = ((j & 1 ? SIDE : -SIDE) - 1.f) / width;
        float y = ((j & 2 ? -SIDE : SIDE) + 1.f) / height;
        data[j] = (Input){.p = {x,y,.25f,1.f}, .f = {0,pass == SHARED_PART ? 1.f : 0,0,1}};
        if (pass == SHARED_TYPE || second) data[j].color = second ? 0xffff00ff : 0xffff0000;
    }
    if (direct) {
        TRY("Shared UP", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,local,sizeof(Input)));
    } else {
        TRY("Shared unlock", IDirect3DVertexBuffer9_Unlock(shared_buffer));
        TRY("Shared stream", IDirect3DDevice9_SetStreamSource(dev,0,shared_buffer,8,sizeof(Input)));
        if (second) TRY("Shared second", IDirect3DDevice9_SetStreamSource(dev,1,shared_buffer,24,sizeof(Input)));
        TRY("Shared draw", IDirect3DDevice9_DrawPrimitive(dev,D3DPT_TRIANGLESTRIP,0,2));
        for (unsigned i = 0; i <= (unsigned)second; ++i)
            TRY("Shared detach", IDirect3DDevice9_SetStreamSource(dev,i,NULL,0,0));
    }
    TRY("Shared unbind", IDirect3DDevice9_SetVertexShader(dev,NULL));
    return TRUE;
}
