// Draw the same sloping surface twice with one vertex program.
// Changing the pixel program must not affect vertex or depth rounding.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexShader9 *mesh_vs;
static IDirect3DPixelShader9 *mesh_ps[2];

static BOOL draw_multipass(BOOL reverse)
{
    static const DWORD vertex[] = {
        D3DVS_VERSION(1, 1),
        D3DSIO_DCL, 0x80000000 | D3DDECLUSAGE_POSITION, 0x900f0000,
        D3DSIO_MOV, 0xc00f0000, 0x90e40000,
        D3DVS_END()
    };
    static const DWORD old[] = {
        D3DPS_VERSION(1, 1), D3DSIO_MOV, 0x800f0000, 0xa0e40000, D3DPS_END()
    };
    static const DWORD newer[] = {
        D3DPS_VERSION(2, 0), 0x02000001, 0x800f0800, 0xa0e40000, D3DPS_END()
    };
    if (!mesh_vs) TRY("Mesh vs_1_1", IDirect3DDevice9_CreateVertexShader(dev, vertex, &mesh_vs));
    if (!mesh_ps[0]) TRY("Mesh ps_1_1", IDirect3DDevice9_CreatePixelShader(dev, old, &mesh_ps[0]));
    if (!mesh_ps[1]) TRY("Mesh ps_2_0", IDirect3DDevice9_CreatePixelShader(dev, newer, &mesh_ps[1]));
    enum { N = 8, V = (N+1)*(N+1), F = N*N*2 };
    static float vertices[V][3];
    static WORD indices[F*3];
    WORD *ix = indices;
    for (unsigned y = 0; y <= N; ++y) for (unsigned x = 0; x <= N; ++x) {
        unsigned i = y*(N+1)+x, j = i+N+1;
        float dx = !x ? -1.f : x == N ? 1.f : .023f;
        vertices[i][0] = (2.f*(x*(SIDE/N) + dx) - SIDE) / width;
        vertices[i][1] = (SIDE - 2.f*y*(SIDE/N) + (!y ? 2.f : y == N ? -2.f : 0.f)) / height;
        vertices[i][2] = x & 1 ? .74f : .23f;
        if (x == N || y == N) continue;
        *ix++ = i; *ix++ = i+1; *ix++ = j;
        *ix++ = j; *ix++ = i+1; *ix++ = j+1;
    }
    TRY("Mesh texture", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    TRY("Mesh FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZ));
    TRY("Mesh VS", IDirect3DDevice9_SetVertexShader(dev, mesh_vs));
    static const float colors[][4] = {{1,1,1,1}, {0,1,0,1}};
    for (unsigned layer = 0; layer < 2; ++layer) {
        TRY("Mesh PS", IDirect3DDevice9_SetPixelShader(dev, mesh_ps[reverse ? layer : 1-layer]));
        TRY("Mesh color", IDirect3DDevice9_SetPixelShaderConstantF(dev, 0, colors[layer], 1));
        if (layer) {
            TRY("Keep depth", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZWRITEENABLE, FALSE));
            TRY("Compare depth", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZFUNC,
                                                               reverse ? D3DCMP_EQUAL : D3DCMP_LESSEQUAL));
            if (reverse) TRY("Keep red", IDirect3DDevice9_SetRenderState(dev, D3DRS_COLORWRITEENABLE, 14));
        }
        TRY("Draw mesh", IDirect3DDevice9_DrawIndexedPrimitiveUP(dev, D3DPT_TRIANGLELIST, 0, V, F,
                                                               indices, D3DFMT_INDEX16, vertices, sizeof *vertices));
    }
    TRY("Restore mask", IDirect3DDevice9_SetRenderState(dev, D3DRS_COLORWRITEENABLE, 15));
    TRY("Restore write", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZWRITEENABLE, TRUE));
    TRY("Restore test", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESS));
    TRY("Unset mesh PS", IDirect3DDevice9_SetPixelShader(dev, NULL));
    TRY("Unset mesh VS", IDirect3DDevice9_SetVertexShader(dev, NULL));
    return TRUE;
}
