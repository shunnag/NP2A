/* A D24X8 HAL depth test shared by Direct3D 8 and 9 on NT5.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

static BOOL depth24;

static BOOL check_d24x8_format(ZApi *api, D3DFORMAT color)
{
    TRY("Check D24X8", api->lpVtbl->CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, color,
        D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D24X8));
    TRY("Match D24X8", api->lpVtbl->CheckDepthStencilMatch(api, 0, D3DDEVTYPE_HAL,
        color, color, D3DFMT_D24X8));
    return TRUE;
}

static BOOL depth24_strip(float right, float z, DWORD color)
{
    const struct { float x, y, z, rw; DWORD color; } v[4] = {
        {7.5f,7.5f,z,1,color}, {right,7.5f,z,1,color},
        {7.5f,71.5f,z,1,color}, {right,71.5f,z,1,color}
    };
    TRY("D24X8 strip", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof *v));
    return TRUE;
}

static BOOL depth24_draw(void)
{
    // These are three consecutive D24 codes (0x9fffff through
    // 0xa00001). They all round to the same value in a D16 buffer.
    const float z = .625f, step = 1.f / 16777216.f;
    if (!depth24_strip(71.5f, z + step, 0xffff0000) ||
        !depth24_strip(39.5f, z, 0xff00ff00) ||
        !depth24_strip(71.5f, z + 2 * step, 0xff0000ff)) return FALSE;
    TRY("D24X8 equal", dev->lpVtbl->SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_EQUAL));
    if (!depth24_strip(71.5f, z + step, 0xffff00ff)) return FALSE;
    D3DRECT inset = {24, 24, 56, 56};
    TRY("Clear D24X8 inset", dev->lpVtbl->Clear(dev, 1, &inset, D3DCLEAR_ZBUFFER, 0, 1, 0));
    TRY("D24X8 less", dev->lpVtbl->SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESS));
    return depth24_strip(71.5f, .75f, 0xffffff00);
}

static BOOL depth24_read(ZSurface *color)
{
    RECT area = {8, 8, 72, 72};
    D3DLOCKED_RECT lock;
    TRY("Lock D24X8 result", color->lpVtbl->LockRect(color, &lock, &area, D3DLOCK_READONLY));
    BOOL ok = lock.pBits && lock.Pitch >= (LONG)(64 * (bits / 8));
    for (unsigned y = 0; ok && y < 64; ++y) {
        BYTE *row = (BYTE *)lock.pBits + y * lock.Pitch;
        for (unsigned x = 0; x < 64; ++x) {
            BOOL inset = x >= 16 && x < 48 && y >= 16 && y < 48;
            if (bits == 16) {
                expected = inset ? 0xffe0 : x < 32 ? 0x07e0 : 0xf81f;
                actual = ((WORD *)row)[x];
            } else {
                expected = inset ? 0xffff00 : x < 32 ? 0x00ff00 : 0xff00ff;
                actual = ((DWORD *)row)[x] & 0xffffff;
            }
            if (actual != expected) {
                ok = FALSE;
                break;
            }
        }
    }
    TRY("Unlock D24X8 result", color->lpVtbl->UnlockRect(color));
    if (!ok) {
        operation = "D24X8 comparison";
        hr = E_FAIL;
    }
    return ok;
}

static BOOL check_d24x8_surface(D3DMULTISAMPLE_TYPE type)
{
    ZSurface *z;
    D3DSURFACE_DESC desc;
    TRY("Get D24X8", dev->lpVtbl->GetDepthStencilSurface(dev, &z));
    HRESULT description = z->lpVtbl->GetDesc(z, &desc);
    z->lpVtbl->Release(z);
    TRY("Describe D24X8", description);
    if (desc.Format != D3DFMT_D24X8 || desc.Width != width || desc.Height != height ||
        desc.MultiSampleType != type ||
        dev->lpVtbl->Clear(dev, 0, NULL, D3DCLEAR_STENCIL, 0, 1, 0) != D3DERR_INVALIDCALL) {
        operation = "D24X8 without stencil";
        hr = E_FAIL;
        return FALSE;
    }
    return TRUE;
}

static BOOL check_depth24(void)
{
    ZSurface *target;
    if (!check_d24x8_surface(D3DMULTISAMPLE_NONE)) return FALSE;
    TRY("Clear D24X8", dev->lpVtbl->Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0));
    const DWORD fvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE;
#if DIRECT3D_VERSION >= 0x0900
    TRY("D24X8 FVF", IDirect3DDevice9_SetFVF(dev, fvf));
#else
    TRY("D24X8 FVF", IDirect3DDevice8_SetVertexShader(dev, fvf));
#endif
    TRY("D24X8 cull", dev->lpVtbl->SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("D24X8 less", dev->lpVtbl->SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESS));
    TRY("Begin D24X8", dev->lpVtbl->BeginScene(dev));
    BOOL drawn = depth24_draw();
    HRESULT end = dev->lpVtbl->EndScene(dev);
    if (!drawn) return FALSE;
    TRY("End D24X8", end);
    TRY("Restore D24X8 comparison", dev->lpVtbl->SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL));
#if DIRECT3D_VERSION >= 0x0900
    TRY("D24X8 result", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &target));
#else
    TRY("D24X8 result", IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &target));
#endif
    BOOL ok = depth24_read(target);
    target->lpVtbl->Release(target);
    return ok;
}
