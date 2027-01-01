/* D16_LOCKABLE transfers on the automatic Direct3D 8 or 9 depth surface.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

#if DIRECT3D_VERSION >= 0x0900
typedef IDirect3DSurface9 ZSurface;
typedef IDirect3D9 ZApi;
#else
typedef IDirect3DSurface8 ZSurface;
typedef IDirect3D8 ZApi;
#endif

static BOOL lockz;

static BOOL check_z_formats(ZApi *api, D3DFORMAT color)
{
    const D3DFORMAT formats[] = {D3DFMT_D16, D3DFMT_D16_LOCKABLE};
    for (unsigned i = 0; i < 2; ++i) {
        TRY("D16 format", api->lpVtbl->CheckDeviceFormat(api, 0, D3DDEVTYPE_HAL, color,
            D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, formats[i]));
        TRY("D16 pairing", api->lpVtbl->CheckDepthStencilMatch(api, 0, D3DDEVTYPE_HAL,
            color, color, formats[i]));
    }
    return TRUE;
}

static WORD z_pattern(unsigned x, unsigned y)
{
    return (WORD)(((x * 197 + y * 421) & 32767) | (((x ^ y) & 1) << 15));
}

// Clear to 3/4 and write an inset with alternating near and far pixels.
// A strip at 1/2 must cover the entire border and only the far pixels.
static BOOL z_rectangle(ZSurface *z, BOOL check)
{
    RECT inner = {11, 13, 69, 67}, outer = {8, 8, 72, 72};
    RECT box = check ? outer : inner;
    D3DLOCKED_RECT r;
    TRY("Lock D16", z->lpVtbl->LockRect(z, &r, &box, check ? D3DLOCK_READONLY : 0));
    BOOL ok = r.pBits && r.Pitch >= (box.right - box.left) * 2 && !(r.Pitch & 1);
    for (LONG y = box.top; ok && y < box.bottom; ++y) {
        WORD *row = (WORD *)((BYTE *)r.pBits + (y - box.top) * r.Pitch);
        for (LONG x = box.left; x < box.right; ++x) {
            unsigned v = z_pattern(x, y);
            BOOL inside = x >= inner.left && x < inner.right && y >= inner.top && y < inner.bottom;
            expected = !check ? 49151 : inside && v < 32768 ? v : 32768;
            actual = row[x - box.left];
            if (actual != expected) {
                ok = FALSE;
                break;
            }
            if (!check) row[x - box.left] = (WORD)v;
        }
    }
    TRY("Unlock D16", z->lpVtbl->UnlockRect(z));
    if (!ok) {
        operation = check ? "D16 draw after lock" : "D16 partial lock";
        hr = E_FAIL;
    }
    return ok;
}

static BOOL z_pass(ZSurface *z)
{
    D3DSURFACE_DESC desc;
    TRY("Describe D16", z->lpVtbl->GetDesc(z, &desc));
    if (desc.Format != D3DFMT_D16_LOCKABLE || desc.Width != width || desc.Height != height) {
        operation = "Lockable D16 surface";
        hr = E_FAIL;
        return FALSE;
    }
    TRY("Clear D16", dev->lpVtbl->Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, .75f, 0));
    if (!z_rectangle(z, FALSE)) return FALSE;
    const DWORD fvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE;
#if DIRECT3D_VERSION >= 0x0900
    TRY("D16 FVF", IDirect3DDevice9_SetFVF(dev, fvf));
#else
    TRY("D16 FVF", IDirect3DDevice8_SetVertexShader(dev, fvf));
#endif
    TRY("D16 cull", dev->lpVtbl->SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("D16 comparison", dev->lpVtbl->SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESS));
    static const struct { float x, y, z, rw; DWORD color; } strip[] = {
        {8,8,.5f,1,~0u}, {72,8,.5f,1,~0u}, {8,72,.5f,1,~0u}, {72,72,.5f,1,~0u}
    };
    TRY("Begin D16", dev->lpVtbl->BeginScene(dev));
    HRESULT draw = dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, strip, sizeof *strip);
    TRY("End D16", dev->lpVtbl->EndScene(dev));
    TRY("Draw D16", draw);
    TRY("Restore D16 comparison", dev->lpVtbl->SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESSEQUAL));
    return z_rectangle(z, TRUE);
}

static BOOL check_lockz(void)
{
    ZSurface *z;
    TRY("Get D16", dev->lpVtbl->GetDepthStencilSurface(dev, &z));
    BOOL ok = z_pass(z);
    z->lpVtbl->Release(z);
    return ok;
}
