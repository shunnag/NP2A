// Each column uses a different D3DDECLTYPE. The upper half shows XYZ,
// the lower half shows W (including the implicit 1 in shorter formats).
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexShader9 *formats_vs[2];

static const struct {
    BYTE type;
    DWORD lo, hi;
    float sx, sy, sz;
    DWORD rgb, w;
} vertex_cases[] = {
    {D3DDECLTYPE_UBYTE4N,    0x55e98329, 0,           1, 1, 1, 0x2983e9, 0x555555},
    {D3DDECLTYPE_SHORT2N,    0x6000e000, 0,          -1, 1, 1, 0x40bf00, 0xffffff},
    {D3DDECLTYPE_SHORT4N,    0x6000e000, 0x20008001, -1, 1,-1, 0x40bfff, 0x404040},
    {D3DDECLTYPE_USHORT2N,   0x4040ffff, 0,           1, 1, 1, 0xff4000, 0xffffff},
    {D3DDECLTYPE_USHORT4N,   0x4040ffff, 0xbfbf8080,  1, 1, 1, 0xff4080, 0xbfbfbf},
    {D3DDECLTYPE_UDEC3,      0xfffc0100, 0, 1.f/1024, 1.f/1024, 1.f/1024, 0x40bfff, 0xffffff},
    {D3DDECLTYPE_DEC3N,      0xe015ff80, 0,          -1, 1,-1, 0x40bfff, 0xffffff},
    {D3DDECLTYPE_FLOAT16_2,  0x3a00b400, 0,          -1, 1, 1, 0x40bf00, 0xffffff},
    {D3DDECLTYPE_FLOAT16_4,  0x3a00b400, 0x3800bc00, -1, 1,-1, 0x40bfff, 0x808080}
};

static DWORD format_color(unsigned x, unsigned y)
{
    unsigned i = x < 112 ? x / 14 : 8;
    return y < 64 ? vertex_cases[i].rgb : vertex_cases[i].w;
}

static BOOL draw_formats(BOOL model20)
{
    DWORD vs_code[] = {
        D3DVS_VERSION(2, 0),
        0x0200001f, 0x80000000, 0x900f0000,                         // dcl_position v0
        0x0200001f, 0x80000005, 0x900f0001,                         // dcl_texcoord v1
        0x02000001, 0xc00f0000, 0x90e40000,                         // mov oPos, v0
        0x03000005, 0x800f0000, 0x90e40001, 0xa0e40000,             // mul r0, v1, c0
        0x04000004, 0xd00f0000, 0x90ff0001, 0xa0e40001, 0x80e40000, // mad oD0, v1.w, c1, r0
        D3DVS_END()
    };
    if (!model20) {
        vs_code[0] = D3DVS_VERSION(1, 1);
        vs_code[1] = vs_code[4] = D3DSIO_DCL;
        vs_code[7] = D3DSIO_MOV;
        vs_code[10] = D3DSIO_MUL;
        vs_code[14] = D3DSIO_MAD;
    }
    IDirect3DVertexShader9 **shader = &formats_vs[model20];
    if (!*shader) TRY("Packed VS", IDirect3DDevice9_CreateVertexShader(dev, vs_code, shader));
    D3DVIEWPORT9 area = {(width-SIDE)/2, (height-SIDE)/2, SIDE, SIDE, 0, 1};
    D3DVIEWPORT9 full = {0, 0, width, height, 0, 1};
    TRY("Packed viewport", IDirect3DDevice9_SetViewport(dev, &area));
    TRY("Packed texture", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    TRY("Set packed VS", IDirect3DDevice9_SetVertexShader(dev, *shader));
    for (unsigned k = 0; k < sizeof vertex_cases / sizeof *vertex_cases; ++k) {
        D3DVERTEXELEMENT9 fields[] = {
            {0, 0, D3DDECLTYPE_FLOAT3, 0, D3DDECLUSAGE_POSITION, 0},
            {0, 12, vertex_cases[k].type, 0, D3DDECLUSAGE_TEXCOORD, 0},
            D3DDECL_END()
        };
        IDirect3DVertexDeclaration9 *decl = NULL;
        TRY("Packed declaration", IDirect3DDevice9_CreateVertexDeclaration(dev, fields, &decl));
        HRESULT set = IDirect3DDevice9_SetVertexDeclaration(dev, decl);
        IDirect3DVertexDeclaration9_Release(decl);
        TRY("Set packed declaration", set);
        for (unsigned row = 0; row < 2; ++row) {
            float c[8] = {vertex_cases[k].sx, vertex_cases[k].sy, vertex_cases[k].sz, 1, 0, 0, 0, 0};
            if (row) for (unsigned i = 0; i < 4; ++i) { c[i] = 0; c[i+4] = 1; }
            TRY("Packed scale", IDirect3DDevice9_SetVertexShaderConstantF(dev, 0, c, 2));
            struct { float x, y, z; DWORD lo, hi; } v[4];
            for (unsigned i = 0; i < 4; ++i) {
                unsigned edge = k + (i & 1);
                v[i].x = edge == 9 ? 1 : 14.f * edge / 64 - 1;
                v[i].y = 1.f - row - (i >> 1);
                v[i].z = .5f;
                v[i].lo = vertex_cases[k].lo;
                v[i].hi = vertex_cases[k].hi;
            }
            TRY("Packed input", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof v[0]));
        }
    }
    TRY("Unbind packed VS", IDirect3DDevice9_SetVertexShader(dev, NULL));
    TRY("Restore packed viewport", IDirect3DDevice9_SetViewport(dev, &full));
    return TRUE;
}
