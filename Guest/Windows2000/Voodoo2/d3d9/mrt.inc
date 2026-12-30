// Use all four ps_2_0 colour outputs and read the complete targets.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DTexture9 *mrt_image[4];
static IDirect3DSurface9 *mrt_view[4];
static IDirect3DPixelShader9 *mrt_four, *mrt_two, *mrt_outputs;

static void release_mrt(void)
{
    for (unsigned i = 0; i < 4; ++i) {
        if (mrt_view[i]) IDirect3DSurface9_Release(mrt_view[i]);
        if (mrt_image[i]) IDirect3DTexture9_Release(mrt_image[i]);
        mrt_view[i] = NULL;
        mrt_image[i] = NULL;
    }
    if (mrt_four) IDirect3DPixelShader9_Release(mrt_four);
    if (mrt_two) IDirect3DPixelShader9_Release(mrt_two);
    if (mrt_outputs) IDirect3DPixelShader9_Release(mrt_outputs);
    mrt_four = mrt_two = mrt_outputs = NULL;
}

// In ps_3_0 each export can be computed directly and written in parts.
// On the second draw b14 is false. RT0 and RT2 must retain their clear
// colour while RT1 becomes magenta and RT3 gets the sampled red texel.
static BOOL mrt_draw30(void)
{
    static const DWORD outputs[] = {
        D3DPS_VERSION(3,0),
        0x0200001f,0x90000000,0xa00f080b,
        0x02000001,0x80030801,0xa0e40000,
        0x02000001,0x800f0000,0xa0e40002,
        0x03000005,0x800c0801,0x80e40000,0xa0e40003,
        0x01000028,0xe0e4080e,
        0x02000001,0x800f0800,0xa0e40003,
        0x02000001,0x800f0802,0xa0e40001,43,
        0x02000001,0x800f0000,0xa0e40004,
        0x0300005f,0x800f0803,0x80e40000,0xa0e4080b,D3DPS_END()
    };
    TRY("MRT30 shader", IDirect3DDevice9_CreatePixelShader(dev,outputs,&mrt_outputs));
    TRY("MRT30 bind", IDirect3DDevice9_SetPixelShader(dev,mrt_outputs));
    TRY("MRT30 texel", IDirect3DDevice9_SetTexture(dev,11,(IDirect3DBaseTexture9 *)texture));
    const float coord[] = {.25f,.25f,0,0};
    TRY("MRT30 coordinates", IDirect3DDevice9_SetPixelShaderConstantF(dev,4,coord,1));
    for (unsigned j=0; j<2; ++j) {
        BOOL on = !j;
        TRY("MRT30 branch", IDirect3DDevice9_SetPixelShaderConstantB(dev,14,&on,1));
        if (!rt_rect(56,j ? 56 : 0,8,8,0xffffffff)) return FALSE;
    }
    TRY("MRT30 detach", IDirect3DDevice9_SetTexture(dev,11,NULL));
    return TRUE;
}

static BOOL mrt_draw(void)
{
    static const DWORD four[] = {
        0xffff0200,
        0x02000001,0x800f0000,0xa0e40000, 0x02000001,0x800f0800,0x80e40000,
        0x02000001,0x800f0000,0xa0e40001, 0x02000001,0x800f0801,0x80e40000,
        0x02000001,0x800f0000,0xa0e40002, 0x02000001,0x800f0802,0x80e40000,
        0x02000001,0x800f0000,0xa0e40003, 0x02000001,0x800f0803,0x80e40000, 0xffff
    };
    static const DWORD two[] = {
        0xffff0200,
        0x02000001,0x800f0000,0xa0e40001, 0x02000001,0x800f0800,0x80e40000,
        0x02000001,0x800f0000,0xa0e40002, 0x02000001,0x800f0801,0x80e40000, 0xffff
    };
    static const float colors[] = {1,0,0,1, 0,1,0,1, 0,0,1,1, 1,1,1,1};
    // Only output zero fails the alpha test.
    static const float black[16] = {[7]=1, [11]=1, [15]=1};
    TRY("Four outputs", IDirect3DDevice9_CreatePixelShader(dev, four, &mrt_four));
    TRY("Two outputs", IDirect3DDevice9_CreatePixelShader(dev, two, &mrt_two));
    TRY("MRT shader", IDirect3DDevice9_SetPixelShader(dev, mrt_four));
    TRY("MRT colors", IDirect3DDevice9_SetPixelShaderConstantF(dev, 0, colors, 4));
#define MRT_STATE(state, value) TRY(#state, IDirect3DDevice9_SetRenderState(dev, D3DRS_##state, value))
    MRT_STATE(COLORWRITEENABLE1, 2);
    MRT_STATE(COLORWRITEENABLE2, 12);
    MRT_STATE(COLORWRITEENABLE3, 13);
    TRY("Begin MRT count", IDirect3DQuery9_Issue(visibility[0], D3DISSUE_BEGIN));
    if (!rt_rect(8, 8, 48, 48, 0xffffffff)) return FALSE;
    TRY("MRT black", IDirect3DDevice9_SetPixelShaderConstantF(dev, 0, black, 4));
    if (!rt_rect(8, 8, 48, 48, 0xffffffff)) return FALSE; // equal depth
    MRT_STATE(ZFUNC, D3DCMP_ALWAYS);
    MRT_STATE(ALPHAFUNC, D3DCMP_GREATER);
    MRT_STATE(ALPHAREF, 127);
    MRT_STATE(ALPHATESTENABLE, TRUE);
    if (!rt_rect(4, 4, 56, 56, 0xffffffff)) return FALSE;
    TRY("End MRT count", IDirect3DQuery9_Issue(visibility[0], D3DISSUE_END));
    if (!visible_count(0, 48*48)) return FALSE;
    MRT_STATE(ALPHATESTENABLE, FALSE);
    MRT_STATE(ALPHAFUNC, D3DCMP_ALWAYS);
    MRT_STATE(ALPHAREF, 0);
    MRT_STATE(COLORWRITEENABLE1, 15);
    MRT_STATE(COLORWRITEENABLE2, 15);
    MRT_STATE(COLORWRITEENABLE3, 15);
    MRT_STATE(SRCBLEND, D3DBLEND_ONE);
    MRT_STATE(DESTBLEND, D3DBLEND_ONE);
    MRT_STATE(ALPHABLENDENABLE, TRUE);
    TRY("MRT pair", IDirect3DDevice9_SetPixelShader(dev, mrt_two));
    TRY("Restore colors", IDirect3DDevice9_SetPixelShaderConstantF(dev, 0, colors, 4));
    if (!rt_rect(16, 16, 32, 32, 0xffffffff)) return FALSE;
    MRT_STATE(ALPHABLENDENABLE, FALSE);
    MRT_STATE(DESTBLEND, D3DBLEND_ZERO);
    if (ps30 && !mrt_draw30()) return FALSE;
    MRT_STATE(ZFUNC, D3DCMP_LESS);
    TRY("MRT shader off", IDirect3DDevice9_SetPixelShader(dev, NULL));
#undef MRT_STATE
    return TRUE;
}

static BOOL mrt_pass(D3DFORMAT format)
{
    if (bits == 32) format = D3DFMT_A8R8G8B8;
    TRY("MRT back", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back));
    for (unsigned i = 0; i < 4; ++i) {
        TRY("MRT texture", IDirect3DDevice9_CreateTexture(dev, 64, 64, 1, D3DUSAGE_RENDERTARGET,
                                                          format, D3DPOOL_DEFAULT, mrt_image+i, NULL));
        TRY("MRT surface", IDirect3DTexture9_GetSurfaceLevel(mrt_image[i], 0, mrt_view+i));
        TRY("Set MRT", IDirect3DDevice9_SetRenderTarget(dev, i, mrt_view[i]));
    }
    TRY("MRT FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1));
    TRY("Clear MRT", IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0x40204080, 1, 0));
    D3DRECT rect = {1, 1, 7, 5};
    RECT clip = {2, 3, 6, 6};
    TRY("MRT scissor", IDirect3DDevice9_SetScissorRect(dev, &clip));
    TRY("MRT scissor on", IDirect3DDevice9_SetRenderState(dev, D3DRS_SCISSORTESTENABLE, TRUE));
    TRY("Partial clear", IDirect3DDevice9_Clear(dev, 1, &rect, D3DCLEAR_TARGET, 0x81502810, 1, 0));
    TRY("MRT scissor off", IDirect3DDevice9_SetRenderState(dev, D3DRS_SCISSORTESTENABLE, FALSE));
    TRY("Begin MRT", IDirect3DDevice9_BeginScene(dev));
    BOOL ok = mrt_draw();
    HRESULT end = IDirect3DDevice9_EndScene(dev);
    if (!ok) return FALSE;
    TRY("End MRT", end);
    for (unsigned i = 1; i < 4; ++i) TRY("Release MRT", IDirect3DDevice9_SetRenderTarget(dev, i, NULL));
    TRY("Restore MRT back", IDirect3DDevice9_SetRenderTarget(dev, 0, back));
    IDirect3DSurface9_Release(back);
    back = NULL;
    TRY("MRT readback", IDirect3DDevice9_CreateOffscreenPlainSurface(dev, 64, 64, format,
        D3DPOOL_SYSTEMMEM, &readback, NULL));
    static const DWORD outer[] = {0xffff0000, 0x4020ff80, 0xff2040ff, 0xffff40ff};
    static const DWORD inner[] = {0xffffff00, 0xff20ffff, 0xff2040ff, 0xffff40ff};
    for (unsigned i = 0; i < 4; ++i) {
        TRY("Read MRT", IDirect3DDevice9_GetRenderTargetData(dev, mrt_view[i], readback));
        D3DLOCKED_RECT r;
        TRY("Lock MRT", IDirect3DSurface9_LockRect(readback, &r, NULL, D3DLOCK_READONLY));
        BOOL match = r.pBits && r.Pitch >= (int)(bits * 8) && !(r.Pitch & 3) && r.Pitch <= 0x7fffffff / 64;
        for (unsigned y = 0; y < 64 && match; ++y) {
            const BYTE *row = (const BYTE *)r.pBits + y * r.Pitch;
            for (unsigned x = 0; x < 64; ++x) {
                DWORD c = x < 8 || x >= 56 || y < 8 || y >= 56 ? 0x40204080 :
                          x >= 16 && x < 48 && y >= 16 && y < 48 ? inner[i] : outer[i];
                if (x >= 2 && x < 6 && y >= 3 && y < 5) c = 0x81502810;
                if (ps30 && x >= 56 && (y < 8 || y >= 56)) {
                    static const DWORD outputs[] = {0xffffffff,0xffff00ff,0xff00ff00,0xffff0000};
                    if (y < 8 || (i & 1)) c = outputs[i];
                }
                expected = pack_pixel(c);
                actual = bits == 32 ? ((const DWORD *)row)[x] : ((const WORD *)row)[x];
                if (expected != actual) {
                    bad_x = i * 64 + x;
                    bad_y = y;
                    match = FALSE;
                    break;
                }
                ++samples;
            }
        }
        TRY("Unlock MRT", IDirect3DSurface9_UnlockRect(readback));
        if (!match) return fail("MRT readback");
    }
    return TRUE;
}
