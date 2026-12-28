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

// Level 0 contains eight distinct stripes. Level 1 is solid red.
// The sampler uses the projected length of each segment, excluding
// any extra geometry the driver uses for partial coverage.
static BOOL smooth_line_stripes(IDirect3DTexture9 *image)
{
    static const struct { float x,y,z,w; DWORD rgb; float u,v; } lines[] = {
        {28,50,.25f,1,0xffffffff,1.015625f,.5f}, {20,50,.25f,1,0xffffffff,.015625f,.5f},
        {24,56,.25f,1,0xffffffff,1.015625f,.5f}, {20,56,.25f,1,0xffffffff,.015625f,.5f}
    };
    for (unsigned j=0; j<2; ++j) {
        D3DLOCKED_RECT r;
        TRY("Lock line texture", IDirect3DTexture9_LockRect(image,j,&r,NULL,0));
        for (unsigned i=0; i<(8u>>j); ++i)
            ((DWORD *)r.pBits)[i] = j ? 0xffff0000 : 0xff000000 | (i+1)*0x101010;
        TRY("Unlock line texture", IDirect3DTexture9_UnlockRect(image,j));
    }
    TRY("Line texture FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1));
    TRY("Bind line texture", IDirect3DDevice9_SetTexture(dev,0,(IDirect3DBaseTexture9 *)image));
    TRY("Clamp line texture", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP));
    TRY("Line mips", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MIPFILTER,D3DTEXF_POINT));
    TRY("Line alpha test", IDirect3DDevice9_SetRenderState(dev,D3DRS_ALPHATESTENABLE,TRUE));
    TRY("Line alpha compare", IDirect3DDevice9_SetRenderState(dev,D3DRS_ALPHAFUNC,D3DCMP_GREATER));
    TRY("Textured AA lines", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_LINELIST,2,lines,sizeof *lines));
    TRY("Reset line alpha compare", IDirect3DDevice9_SetRenderState(dev,D3DRS_ALPHAFUNC,D3DCMP_ALWAYS));
    TRY("Reset line alpha test", IDirect3DDevice9_SetRenderState(dev,D3DRS_ALPHATESTENABLE,FALSE));
    TRY("Reset line mips", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MIPFILTER,D3DTEXF_NONE));
    TRY("Reset line address", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP));
    TRY("Remove line texture", IDirect3DDevice9_SetTexture(dev,0,NULL));
    TRY("Restore line FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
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
    IDirect3DTexture9 *image;
    TRY("Create line texture", IDirect3DDevice9_CreateTexture(dev,8,1,2,0,D3DFMT_A8R8G8B8,
                                                             D3DPOOL_MANAGED,&image,NULL));
    BOOL ok = smooth_line_stripes(image);
    IDirect3DTexture9_Release(image);
    if (!ok) return FALSE;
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
    if (y == 50 && x <= 28)
        return x == 20 ? 0x080808 : x == 28 ? 0x404040 : (x-19)*0x101010;
    if (y == 56 && x <= 24) return x == 20 || x == 24 ? 0x800000 : 0xff0000;
    return 0;
}
