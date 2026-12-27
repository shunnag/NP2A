// Sample a freshly rendered texture twice within a scene, overwriting
// the source between draws without a LockRect or readback in between.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).

static unsigned rt_color(unsigned x, unsigned y)
{
    if (bits == 32) {
        if (x < SIDE/2) return y < SIDE/2 ? 0x400000 : 0x008000;
        return y < SIDE/2 ? 0x000091 : 0x202000;
    }
    if (x < SIDE/2) return y < SIDE/2 ? 0xff0000 : 0x00ff00;
    return y < SIDE/2 ? 0x0000ff : 0xffff00;
}

static BOOL rt_rect(float x, float y, float w, float h, DWORD color)
{
    x -= .5f;
    y -= .5f;
    const Screen q[] = {
        {x, y, .5f, 1, color, 0, 0}, {x+w, y, .5f, 1, color, 1, 0},
        {x, y+h, .5f, 1, color, 0, 1}, {x+w, y+h, .5f, 1, color, 1, 1}
    };
    TRY("Draw RT quad", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, q, sizeof(Screen)));
    return TRUE;
}

static BOOL rt_draws(void)
{
    for (unsigned i = 0; i < 2; ++i) {
        TRY("Attach texture", IDirect3DDevice9_SetRenderTarget(dev, 0, target));
        TRY("Clear texture", IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET,
            i ? 0x20ffff00 : 0x8000ff00, 1, 0));
        // The second write must leave the alpha-only pass intact. The blue
        // channel then passes through two factors of 192/255, rounding to 145.
        if (bits == 32 && i) {
            TRY("RT alpha only", IDirect3DDevice9_SetRenderState(dev, D3DRS_COLORWRITEENABLE, 8));
            if (!rt_rect(0, 0, 64, 32, 0xc0000000)) return FALSE;
            TRY("RT RGB only", IDirect3DDevice9_SetRenderState(dev, D3DRS_COLORWRITEENABLE, 7));
            TRY("Use dest alpha", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRCBLEND, D3DBLEND_DESTALPHA));
            TRY("RT blend on", IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, TRUE));
        }
        if (!rt_rect(0, 0, 64, 32, i ? 0xff0000ff : 0x40ff0000)) return FALSE;
        TRY("RT write all", IDirect3DDevice9_SetRenderState(dev, D3DRS_COLORWRITEENABLE, 15));
        TRY("Attach screen", IDirect3DDevice9_SetRenderTarget(dev, 0, back));
        TRY("Sample RT", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)rt_texture));
        if (bits == 32) {
            TRY("Use source alpha", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRCBLEND, D3DBLEND_SRCALPHA));
            TRY("Screen blend on", IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, TRUE));
        }
        if (!rt_rect((width-SIDE)/2 + i*64, (height-SIDE)/2, 64, SIDE, 0xffffffff)) return FALSE;
        TRY("RT blend off", IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHABLENDENABLE, FALSE));
        TRY("Detach sampler", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    }
    TRY("Restore RT source", IDirect3DDevice9_SetRenderState(dev, D3DRS_SRCBLEND, D3DBLEND_ONE));
    return TRUE;
}

static BOOL rt_check_alpha(void)
{
    TRY("Create ARGB readback", IDirect3DDevice9_CreateOffscreenPlainSurface(dev, 64, 64,
        D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback, NULL));
    TRY("Read ARGB texture", IDirect3DDevice9_GetRenderTargetData(dev, target, readback));
    D3DLOCKED_RECT r;
    TRY("Lock ARGB", IDirect3DSurface9_LockRect(readback, &r, NULL, D3DLOCK_READONLY));
    BOOL match = r.pBits && r.Pitch >= 256 && !(r.Pitch & 3) && r.Pitch <= 0x7fffffff / 64;
    for (unsigned y = 0; y < 64 && match; ++y) {
        const DWORD *row = (const DWORD *)((const BYTE *)r.pBits + r.Pitch * y);
        for (unsigned x = 0; x < 64; ++x) {
            expected = y < 32 ? 0xc00000c0 : 0x20ffff00;
            actual = row[x];
            if (expected != actual) {
                bad_x = x;
                bad_y = y;
                match = FALSE;
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock ARGB", IDirect3DSurface9_UnlockRect(readback));
    if (!match) return fail("ARGB readback");
    return TRUE;
}

static BOOL rt_pass(D3DFORMAT format)
{
    D3DFORMAT rt_format = bits == 32 ? D3DFMT_A8R8G8B8 : format;
    TRY("Create RT texture", IDirect3DDevice9_CreateTexture(dev, 64, 64, 1, D3DUSAGE_RENDERTARGET,
                                                           rt_format, D3DPOOL_DEFAULT, &rt_texture, NULL));
    TRY("Get RT level", IDirect3DTexture9_GetSurfaceLevel(rt_texture, 0, &target));
    TRY("Get RT back", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back));
    TRY("Get RT depth", IDirect3DDevice9_GetDepthStencilSurface(dev, &depth));
    TRY("RT depth off", IDirect3DDevice9_SetDepthStencilSurface(dev, NULL));
    TRY("RT Z off", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZENABLE, D3DZB_FALSE));
    TRY("RT FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1));
    TRY("Clear RT screen", IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xff203040, 1, 0));
    TRY("Begin RT", IDirect3DDevice9_BeginScene(dev));
    BOOL ok = rt_draws();
    HRESULT end = IDirect3DDevice9_EndScene(dev);
    if (!ok) return FALSE;
    TRY("End RT", end);
    if (bits == 32 && !rt_check_alpha()) return FALSE;
    TRY("Restore RT depth", IDirect3DDevice9_SetDepthStencilSurface(dev, depth));
    TRY("Restore RT Z", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZENABLE, D3DZB_TRUE));
    IDirect3DSurface9_Release(back);
    back = NULL;
    return TRUE;
}
