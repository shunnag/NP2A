/* Direct3D 9 smooth lines. Exact box coverage of horizontal and
 * vertical segments, independent of RS clipping and triangulation.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static BOOL smooth_line_test;

static BOOL smooth_line_caps(const D3DCAPS9 *caps)
{
    DWORD initial;
    if (!(caps->LineCaps & D3DLINECAPS_ANTIALIAS)) {
        expected = D3DLINECAPS_ANTIALIAS;
        actual = caps->LineCaps;
        return fail("AA line caps");
    }
    TRY("Default line AA", IDirect3DDevice9_GetRenderState(dev, D3DRS_ANTIALIASEDLINEENABLE, &initial));
    if (initial) return fail("Line AA enabled by default");
    return TRUE;
}

static BOOL smooth_line_shader(void)
{
    // ps_1_1: output c0, independent of the zero-alpha vertex color.
    static const DWORD program[] = {0xffff0101, 1, 0x800f0000, 0xa0e40000, 0xffff};
    static const float color[] = {0.f,0.f,1.f,.5f};
    static const LineVertex strip[] = {
        {20,30.5f,.25f,1,0}, {76,30.5f,.25f,1,0}
    };
    static const WORD indices[] = {1,0};
    IDirect3DPixelShader9 *shader;
    TRY("Line constant", IDirect3DDevice9_SetPixelShaderConstantF(dev, 0, color, 1));
    TRY("Line pixel shader", IDirect3DDevice9_CreatePixelShader(dev, program, &shader));
    HRESULT result = IDirect3DDevice9_SetPixelShader(dev, shader);
    IDirect3DPixelShader9_Release(shader);
    TRY("Bind line shader", result);
    TRY("Indexed AA strip", IDirect3DDevice9_DrawIndexedPrimitiveUP(dev, D3DPT_LINESTRIP, 0, 2, 1,
        indices, D3DFMT_INDEX16, strip, sizeof *strip));
    TRY("Remove line shader", IDirect3DDevice9_SetPixelShader(dev, NULL));
    return TRUE;
}

static BOOL smooth_line_scene(void)
{
    static const LineVertex bars[] = {
        {20,20.25f,.25f,1,0xffffffff}, {76,20.25f,.25f,1,0xffffffff},
        {84.5f,28,.25f,1,0x8000ff00}, {84.5f,18,.25f,1,0x8000ff00},
        {58,20.25f,.75f,1,0xffff0000}, {41,20.25f,.75f,1,0xffff0000},
        {20,22,.75f,1,0xffff0000}, {76,22,.75f,1,0xffff0000}
    };
    static const LineVertex restored[] = {
        {20,42,.25f,1,0xffffff00}, {76,42,.25f,1,0xffffff00}
    };
    TRY("Line source", IDirect3DDevice9_SetRenderState(dev,D3DRS_SRCBLEND,D3DBLEND_SRCALPHA));
    TRY("Line destination", IDirect3DDevice9_SetRenderState(dev,D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA));
    TRY("Line blend", IDirect3DDevice9_SetRenderState(dev,D3DRS_ALPHABLENDENABLE,TRUE));
    TRY("Enable line AA", IDirect3DDevice9_SetRenderState(dev,D3DRS_ANTIALIASEDLINEENABLE,TRUE));
    TRY("AA line list", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_LINELIST,4,bars,sizeof *bars));
    if (!smooth_line_shader()) return FALSE;
    TRY("Disable line AA", IDirect3DDevice9_SetRenderState(dev,D3DRS_ANTIALIASEDLINEENABLE,FALSE));
    TRY("Aliased line", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_LINELIST,1,restored,sizeof *restored));
    TRY("Disable line blend", IDirect3DDevice9_SetRenderState(dev,D3DRS_ALPHABLENDENABLE,FALSE));
    TRY("Reset source", IDirect3DDevice9_SetRenderState(dev,D3DRS_SRCBLEND,D3DBLEND_ONE));
    TRY("Reset destination", IDirect3DDevice9_SetRenderState(dev,D3DRS_DESTBLEND,D3DBLEND_ZERO));
    return TRUE;
}

static DWORD smooth_line_rgb(unsigned x, unsigned y)
{
    if ((x == 84 || x == 85) && y >= 18 && y <= 28)
        return (y == 18 || y == 28 ? 32 : 64) << 8;
    if (x < 20 || x > 76) return 0;
    BOOL cap = x == 20 || x == 76;
    if (y == 20) return (cap ? 96 : 191) * 0x10101;
    if (y == 21) return (cap ? 32 : 64) * 0x10101;
    if (y == 22) return (cap ? 128 : 255) << 16;
    if (y == 30 || y == 31) return cap ? 32 : 64;
    if (y == 42) return 0xffff00;
    return 0;
}
