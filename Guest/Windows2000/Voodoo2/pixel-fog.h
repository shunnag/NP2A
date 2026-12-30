/* Pixel fog through the Windows 2000 Direct3D 8 and 9 runtimes.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

#if DIRECT3D_VERSION >= 0x0900
typedef IDirect3DSurface9 FogSurface;
#else
typedef IDirect3DSurface8 FogSurface;
#endif

static BOOL pixel_fog_test;

static BOOL fog_row(unsigned row)
{
    static const DWORD modes[] = {D3DFOG_LINEAR, D3DFOG_EXP, D3DFOG_EXP2};
    static const BYTE indices[] = {0,1,2, 2,1,3};
    typedef struct { float x, y, z, rw; DWORD color, specular; } Corner;
    Corner v[48];
    BOOL eye = row >= 3 && row < 6;
    D3DMATRIX m = {0};
    m._11 = m._22 = 1;
    m._33 = row == 4 ? 1.0625f : row == 5 ? 1.5f : 1.f;
    m._34 = eye ? 1.f : 0.f;
    m._43 = row == 4 ? -1.0625f : row == 5 ? -.75f : eye ? -.25f : 0.f;
    m._44 = eye ? 0.f : 1.f;
    TRY("Fog projection", dev->lpVtbl->SetTransform(dev, D3DTS_PROJECTION, &m));
    TRY("Fog table", dev->lpVtbl->SetRenderState(dev, D3DRS_FOGTABLEMODE, modes[row % 3]));
    TRY("Fog vertex", dev->lpVtbl->SetRenderState(dev, D3DRS_FOGVERTEXMODE,
        row == 6 ? D3DFOG_EXP : D3DFOG_NONE));
    TRY("Fog start", dev->lpVtbl->SetRenderState(dev, D3DRS_FOGSTART,
        eye ? 0x3f800000 : row == 6 ? 0x3e800000 : 0));         // 1, 1/4, 0
    TRY("Fog end", dev->lpVtbl->SetRenderState(dev, D3DRS_FOGEND,
        eye ? 0x40000000 : row == 6 ? 0x3f400000 : 0x3f800000)); // 2, 3/4, 1
    TRY("Fog density", dev->lpVtbl->SetRenderState(dev, D3DRS_FOGDENSITY,
        eye ? 0x3d800000 : 0x3f800000));                       // 1/16, 1
    TRY("Fog enable", dev->lpVtbl->SetRenderState(dev, D3DRS_FOGENABLE, row != 7));
    for (unsigned i = 0; i < 48; ++i) {
        unsigned k = i / 6, p = indices[i % 6], x = 16 * (k + (p & 1));
        float z = eye ? .25f : row == 0 ? x / 128.f : (2 * k + 1) / 16.f;
        float rw = !eye ? 1.f : row == 3 ? 1.f - x / 256.f : 1.f / (2 * k + 1);
        v[i] = (Corner){x + 15.5f, 8 * (row + (p >> 1)) + 15.5f, z, rw, 0xff0000ff, 0};
    }
    TRY("Draw table fog", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLELIST, 16, v, sizeof *v));
    return TRUE;
}

static unsigned fog_red(unsigned x, unsigned row)
{
    // Round 255 * (1 - exp(-d)) and 255 * (1 - exp(-d*d)) for the
    // eight odd sixteenths. No dependency on the renderer or host libm.
    static const BYTE exp1[] = {15,44,68,90,110,127,142,155};
    static const BYTE exp2[] = {1,9,24,44,69,96,123,149};
    static const BYTE inset[] = {0,0,32,96,159,223,255,255};
    unsigned k = x >> 4;
    switch (row) {
    case 0: return (255 * (2*x + 1) + 128) / 256;
    case 3: { // Interpolate 1/W from 1 to 1/2, then evaluate W - 1.
        unsigned n = 2*x + 1;
        return (255*n + (512 - n)/2) / (512 - n);
    }
    case 1: case 4: return exp1[k];
    case 2: case 5: return exp2[k];
    case 6: return inset[k]; // Table wins over vertex fog. Clamp both ends.
    default: return 0;       // FOGENABLE off, mode still set.
    }
}

static BOOL fog_pixels(FogSurface *surface)
{
    D3DLOCKED_RECT r;
    RECT box = {16,16,144,80};
    TRY("Read table fog", surface->lpVtbl->LockRect(surface, &r, &box, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= 128 * (int)(bits / 8);
    for (unsigned y = 0; ok && y < 64; ++y) {
        BYTE *line = (BYTE *)r.pBits + y * r.Pitch;
        for (unsigned x = 0; x < 128; ++x) {
            unsigned red = fog_red(x, y / 8), blue = 255 - red;
            expected = bits == 16 ? ((red >> 3) << 11) | (blue >> 3) : (red << 16) | blue;
            actual = bits == 16 ? ((WORD *)line)[x] : ((DWORD *)line)[x] & 0xffffff;
            if (expected != actual) {
#if DIRECT3D_VERSION >= 0x0900
                bad_x = x;
                bad_y = y;
#endif
                ok = FALSE;
                break;
            }
        }
    }
    TRY("Unlock table fog", surface->lpVtbl->UnlockRect(surface));
    if (!ok) {
        operation = "Z/W pixel fog";
        hr = E_FAIL;
    }
    return ok;
}

static BOOL check_pixel_fog(void)
{
#if DIRECT3D_VERSION >= 0x0900
    D3DCAPS9 c;
#else
    D3DCAPS8 c;
#endif
    TRY("Fog caps", dev->lpVtbl->GetDeviceCaps(dev, &c));
    DWORD mask = D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_ZFOG | D3DPRASTERCAPS_WFOG;
    if ((c.RasterCaps & mask) != mask) {
        expected = mask;
        actual = c.RasterCaps & mask;
        hr = E_FAIL;
        return FALSE;
    }
    TRY("Fog clear", dev->lpVtbl->Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xff00ff00, 1, 0));
    TRY("Fog lighting", dev->lpVtbl->SetRenderState(dev, D3DRS_LIGHTING, FALSE));
    TRY("Fog cull", dev->lpVtbl->SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("Fog depth off", dev->lpVtbl->SetRenderState(dev, D3DRS_ZENABLE, D3DZB_FALSE));
    TRY("Fog red", dev->lpVtbl->SetRenderState(dev, D3DRS_FOGCOLOR, 0x00ff0000));
    const DWORD fvf = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR;
#if DIRECT3D_VERSION >= 0x0900
    TRY("Fog FVF", IDirect3DDevice9_SetFVF(dev, fvf));
#else
    TRY("Fog FVF", IDirect3DDevice8_SetVertexShader(dev, fvf));
#endif
    TRY("Begin table fog", dev->lpVtbl->BeginScene(dev));
    for (unsigned i = 0; i < 8; ++i) {
        if (!fog_row(i)) {
            dev->lpVtbl->EndScene(dev);
            return FALSE;
        }
    }
    TRY("End table fog", dev->lpVtbl->EndScene(dev));
    TRY("Restore fog mode", dev->lpVtbl->SetRenderState(dev, D3DRS_FOGTABLEMODE, D3DFOG_NONE));
    TRY("Restore fog color", dev->lpVtbl->SetRenderState(dev, D3DRS_FOGCOLOR, 0));
    FogSurface *surface;
#if DIRECT3D_VERSION >= 0x0900
    TRY("Fog back buffer", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &surface));
#else
    TRY("Fog back buffer", IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &surface));
#endif
    BOOL ok = fog_pixels(surface);
    surface->lpVtbl->Release(surface);
    return ok;
}
