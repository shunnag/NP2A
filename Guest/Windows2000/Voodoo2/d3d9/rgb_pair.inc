// Direct3D 9 packed RGB. On the wire, each little-endian word
// carries green and one of the two shared channels.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *rgb_readers[4];
static const BYTE rgb_pairs[][4] = {
    // R G0 B G1
    {16,32,64,128}, {48,80,112,160}, {208,192,144,96}, {255,0,224,240}
};

static unsigned rgb_expected(unsigned x, unsigned y)
{
    unsigned row = (y/8) & 7;
    unsigned column = x/16;
    if (row == 5 || row == 6) return 0x206858; // midway across pairs 0 and 1
    if (row == 7) return 0xd0c090; // first pixel of the last level
    const BYTE *p = rgb_pairs[column/2];
    return (p[0] << 16) | (p[1+2*(column&1)] << 8) | p[2];
}

static BOOL rgb_shader(unsigned model)
{
    if (!model) {
        TRY("RGB fixed", IDirect3DDevice9_SetPixelShader(dev, NULL));
        return TRUE;
    }
    IDirect3DPixelShader9 **reader = rgb_readers + model-1;
    if (!*reader) {
        // MOV before MUL catches an incorrect +/-8 clamp on intermediate
        // values in 1.x, even when the texture read itself was correct.
        static const DWORD ps11[] = {
            D3DPS_VERSION(1,1), D3DSIO_TEX,0xb00f0000,
            D3DSIO_MOV,0x800f0000,0xb0e40000,
            D3DSIO_MUL,0x800f0000,0x80e40000,0xa0e40000,D3DPS_END()
        };
        static const DWORD ps14[] = {
            D3DPS_VERSION(1,4), D3DSIO_TEX,0x800f0000,0xb0e40000,
            D3DSIO_MOV,0x800f0001,0x80e40000,
            D3DSIO_MUL,0x800f0000,0x80e40001,0xa0e40000,D3DPS_END()
        };
        BOOL sm3 = model == 4;
        const DWORD ps23[] = {
            sm3 ? D3DPS_VERSION(3,0) : D3DPS_VERSION(2,0),
            0x0200001f,sm3 ? 0x80000005 : 0x80000000,sm3 ? 0x900f0000 : 0xb00f0000,
            0x0200001f,0x90000000,0xa00f0800,
            0x03000042,0x800f0000,sm3 ? 0x90e40000 : 0xb0e40000,0xa0e40800,
            0x03000005,0x800f0001,0x80e40000,0xa0e40000,
            0x02000001,0x800f0800,0x80e40001,D3DPS_END()
        };
        const DWORD *code = model == 1 ? ps11 : model == 2 ? ps14 : ps23;
        TRY(model == 1 ? "RGB PS1.1" : model == 2 ? "RGB PS1.4" : sm3 ? "RGB PS3" : "RGB PS2", IDirect3DDevice9_CreatePixelShader(dev,code,reader));
    }
    const float scale[4] = {1.f/255,1.f/255,1.f/255,1.f};
    TRY("RGB bind", IDirect3DDevice9_SetPixelShader(dev,*reader));
    TRY("RGB scale", IDirect3DDevice9_SetPixelShaderConstantF(dev,0,scale,1));
    return TRUE;
}

static BOOL draw_rgb_pairs(void)
{
    for (unsigned i = 0; i < 2; ++i) {
        D3DFORMAT fmt = i ? D3DFMT_G8R8_G8B8 : D3DFMT_R8G8_B8G8;
        TRY("Packed texture", IDirect3DDevice9_CreateTexture(dev,8,1,0,0,fmt,D3DPOOL_MANAGED,&dynamic,NULL));
        if (IDirect3DTexture9_GetLevelCount(dynamic) != 4) return fail("RGB levels");
        for (unsigned level = 0; level < 4; ++level) {
            D3DLOCKED_RECT lock;
            TRY("RGB lock", IDirect3DTexture9_LockRect(dynamic,level,&lock,NULL,0));
            unsigned pairs = level < 3 ? 4u >> level : 1u;
            BOOL valid = lock.pBits && lock.Pitch >= (int)(4*pairs);
            if (valid) for (unsigned x = 0; x < pairs; ++x) {
                const BYTE *p = rgb_pairs[level == 3 ? 2 : x];
                BYTE *dst = (BYTE *)lock.pBits + 4*x;
                for (unsigned k = 0; k < 4; ++k) dst[k] = p[k ^ (1-i)];
            }
            TRY("RGB unlock", IDirect3DTexture9_UnlockRect(dynamic,level));
            if (!valid) return fail("RGB pitch");
        }
        TRY("RGB texture", IDirect3DDevice9_SetTexture(dev,0,(IDirect3DBaseTexture9 *)dynamic));
        for (unsigned row = 0; row < 8; ++row) {
            const unsigned shaders[8] = {0,1,2,3,4,0,3,4};
            if (!rgb_shader(shaders[row])) return FALSE;
            BOOL linear = row == 5 || row == 6;
            DWORD filter = linear ? D3DTEXF_LINEAR : D3DTEXF_POINT;
            TRY("RGB min", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MINFILTER,filter));
            TRY("RGB mag", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAGFILTER,filter));
            TRY("RGB mip", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MIPFILTER,row == 7 ? D3DTEXF_POINT : D3DTEXF_NONE));
            TRY("RGB level", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAXMIPLEVEL,row == 7 ? 3 : 0));
            Screen v[4];
            for (unsigned j = 0; j < 4; ++j) {
                float x = (width-SIDE)/2.f + SIDE*(j&1) - .5f;
                float y = (height-SIDE)/2.f + 64*i + 8*(row + (j >> 1)) - .5f;
                v[j] = (Screen){x,y,.5f,1,0xffffffff,linear ? .25f : (float)(j&1),.5f};
            }
            TRY("RGB draw", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,v,sizeof(Screen)));
        }
        TRY("RGB unbind", IDirect3DDevice9_SetTexture(dev,0,NULL));
        release_dynamic();
    }
    TRY("RGB mip reset", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MIPFILTER,D3DTEXF_NONE));
    TRY("RGB level reset", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAXMIPLEVEL,0));
    return rgb_shader(0);
}
