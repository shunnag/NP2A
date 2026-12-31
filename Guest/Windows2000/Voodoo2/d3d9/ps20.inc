// Version 2 programs generated from the documented D3D9 tokens. No
// D3DX DLL, reference device or installed shader compiler is needed.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *depth20, *lookup20;

static unsigned pixel20_color(unsigned pass, unsigned x, unsigned y)
{
    if (pass == LOOKUP20) return odd_texel(2, (x / 2) & 1, 0);
    // The geometry fails the depth test everywhere without oDepth.
    // texkill rejects the first quarter using only the fourth component.
    if (x >= SIDE/2 || y < SIDE/4) return 0x203040;
    return y >= SIDE/2 ? 0xffff00 : 0x00ffff;
}

static BOOL draw_pixel20(unsigned pass)
{
    static const DWORD depth[] = {
        D3DPS_VERSION(2, 0),
        0x0200001f, 0x80000000, 0xb00f0007, // dcl t7
        0x0200001f, 0x90000000, 0xa00f080f, // dcl_2d s15
        0x05000051, 0xa00f001e, 0xbf000000, 0x3f800000, 0, 0,
        0x02000001, 0x800f0000, 0xa055001e, // mov r0, c30.y
        0x03000002, 0x80080000, 0xb0550007, 0xa000001e, // add r0.w, t7.y, c30.x
        0x01000041, 0x800f0000,             // texkill r0
        0x03010042, 0x800f000b, 0xb0e40007, 0xa0e4080f, // texldp r11, t7, s15
        0x03000002, 0x800f000b, 0xa0e4001f, 0x81e4000b, // add r11, c31, -r11
        0x02000001, 0x900f0800, 0xb0aa0007, // mov oDepth, t7.z
        0x02000001, 0x800f0800, 0x80e4000b, // mov oC0, r11
        D3DPS_END()
    };
    static const DWORD lookup[] = {
        D3DPS_VERSION(2, 0),
        0x0200001f, 0x80000000, 0xb00f0007,
        0x0200001f, 0x90000000, 0xa00f080f,
        0x03000005, 0x800f0004, 0xb0e40007, 0xa0e4001f, // mul r4, t7, c31
        0x03020042, 0x800f000b, 0x80e40004, 0xa0e4080f, // texldb r11, r4, s15
        0x02000001, 0x800f0800, 0x80e4000b,
        D3DPS_END()
    };
    BOOL mip = pass == LOOKUP20;
    if (!depth20) TRY("Create ps_2_0 depth", IDirect3DDevice9_CreatePixelShader(dev, depth, &depth20));
    if (!lookup20) TRY("Create ps_2_0 mip", IDirect3DDevice9_CreatePixelShader(dev, lookup, &lookup20));
    if (mip && !even_texture && !upload_chain(&even_texture, 8, 4)) return FALSE;
    typedef struct { float x, y, z, rw, unused[7][2], t[4]; } Vertex;
    Vertex v[4];
    for (unsigned j = 0; j < 4; ++j) {
        float x = j & 1, y = j >> 1;
        v[j] = (Vertex){(width-SIDE)/2.f + x*SIDE - .5f, (height-SIDE)/2.f + y*SIDE - .5f,
                       mip ? .25f : .75f, 1.f, {{0}},
                       {mip ? x : 2*x, mip ? .375f : 2*y, .25f + .5f*x, mip ? 1.f : 2.f}};
    }
    // TEXLDB uses XY and W. The large result in r4.z is unrelated.
    float value[4] = {mip ? 32.f : 1.f, 1.f, mip ? 0x1p110f : 1.f, 1.f};
    TRY("ps_2_0 FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_TEX8 | 0x80000000u));
    TRY("ps_2_0 bind", IDirect3DDevice9_SetPixelShader(dev, mip ? lookup20 : depth20));
    TRY("ps_2_0 c31", IDirect3DDevice9_SetPixelShaderConstantF(dev, 31, value, 1));
    TRY("ps_2_0 s15", IDirect3DDevice9_SetTexture(dev, 15, (IDirect3DBaseTexture9 *)(mip ? even_texture : texture)));
    TRY("ps_2_0 mip", IDirect3DDevice9_SetSamplerState(dev, 15, D3DSAMP_MIPFILTER,
                                                       mip ? D3DTEXF_POINT : D3DTEXF_NONE));
    TRY("ps_2_0 draw", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof *v));
    TRY("ps_2_0 unbind", IDirect3DDevice9_SetTexture(dev, 15, NULL));
    TRY("ps_2_0 clear", IDirect3DDevice9_SetPixelShader(dev, NULL));
    return TRUE;
}
