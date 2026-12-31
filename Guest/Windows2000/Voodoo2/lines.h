/* D3D8/9 line coverage through the NT5 runtimes. Keep the reference
 * independent of the host's clipping and edge setup.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

static BOOL line_test;

typedef struct { float x,y,z,w; DWORD color; } LineVertex;
#include "polygon.h"
#if DIRECT3D_VERSION >= 0x0900
#include "d3d9/lineaa.inc"
#endif

static BOOL line_fvf(DWORD fvf)
{
#if DIRECT3D_VERSION >= 0x0900
    TRY("Line FVF", IDirect3DDevice9_SetFVF(dev, fvf));
#else
    TRY("Line FVF", IDirect3DDevice8_SetVertexShader(dev, fvf));
#endif
    return TRUE;
}

static BOOL line_scene(void)
{
    static const LineVertex bars[] = {
        {20,20,.25f,1,0xffff0000}, {76,20,.25f,1,0xffff0000},
        {84,24,.25f,1,0xff00ff00}, {84,18,.25f,1,0xff00ff00},
        {58,20,.75f,1,0xff0000ff}, {41,20,.75f,1,0xff0000ff}
    };
    static const LineVertex strip[] = {
        {20,29,.25f,1,0xff00ffff}, {72,29,.25f,1,0xff00ffff},
        {72,42,.25f,1,0xff00ffff}, {20,42,.25f,1,0xff00ffff}
    };
    static const LineVertex ramps[] = {
        {132,52,.25f,1,0xffffff00}, {92,45,.25f,1,0xffffff00},
        {92,26,.25f,1,0xffff00ff}, {132,33,.25f,1,0xffff00ff}
    };
    static const WORD corners[] = {0,1,2,3};
    static const WORD pairs[] = {0,1,3,2};
    static const LineVertex elbow[] = {
        {21,49,.25f,1,0xffffffff}, {21,56,.25f,1,0xffffffff}, {70,56,.25f,1,0xffffffff}
    };
    TRY("Line list", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_LINELIST, 3, bars, sizeof *bars));
    TRY("Omit endpoint", dev->lpVtbl->SetRenderState(dev, D3DRS_LASTPIXEL, FALSE));
    TRY("Indexed strip", dev->lpVtbl->DrawIndexedPrimitiveUP(dev, D3DPT_LINESTRIP, 0, 4, 3,
        corners, D3DFMT_INDEX16, strip, sizeof *strip));
    TRY("Indexed lines", dev->lpVtbl->DrawIndexedPrimitiveUP(dev, D3DPT_LINELIST, 0, 4, 2,
        pairs, D3DFMT_INDEX16, ramps, sizeof *ramps));
    TRY("Include endpoint", dev->lpVtbl->SetRenderState(dev, D3DRS_LASTPIXEL, TRUE));
    TRY("Line strip", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_LINESTRIP, 2, elbow, sizeof *elbow));
    return TRUE;
}

static DWORD line_rgb(unsigned x, unsigned y)
{
    if (y == 20 && x >= 20 && x <= 76) return 0xff0000;
    if (x == 84 && y >= 18 && y <= 24) return 0x00ff00;
    if ((y == 29 && x >= 20 && x <= 72) || (y == 42 && x > 20 && x <= 72) ||
        (x == 72 && y > 29 && y < 42)) return 0x00ffff;
    if (x > 92 && x <= 132) {
        unsigned offset = (7*(x-92) + 19)/40;
        if (y == 45 + offset) return 0xffff00;
        if (y == 26 + offset) return 0xff00ff;
    }
    if ((x == 21 && y >= 49 && y <= 56) || (y == 56 && x > 21 && x <= 70)) return 0xffffff;
    return 0;
}

#if DIRECT3D_VERSION >= 0x0900
typedef IDirect3DSurface9 LineSurface;
#else
typedef IDirect3DSurface8 LineSurface;
#endif

static BOOL line_pixels(LineSurface *surface)
{
    RECT box = {16,16,144,80};
    D3DLOCKED_RECT r;
    TRY("Lock lines", surface->lpVtbl->LockRect(surface, &r, &box, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= 128 * (int)(bits/8);
    for (unsigned y = 0; ok && y < 64; ++y) {
        BYTE *row = (BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < 128; ++x) {
            DWORD rgb;
#if DIRECT3D_VERSION >= 0x0900
            if (smooth_line_test) rgb = smooth_line_rgb(x+16,y+16);
            else
#endif
                rgb = polygon_test ? polygon_rgb(x+16,y+16) : line_rgb(x+16,y+16);
            expected = bits == 16 ? ((rgb>>8)&0xf800) | ((rgb>>5)&0x7e0) | ((rgb>>3)&31) : rgb;
            actual = bits == 16 ? ((WORD *)row)[x] : ((DWORD *)row)[x] & 0xffffff;
            if (expected != actual) {
#if DIRECT3D_VERSION >= 0x0900
                bad_x = x+16;
                bad_y = y+16;
#endif
                ok = FALSE;
                break;
            }
        }
    }
    TRY("Unlock lines", surface->lpVtbl->UnlockRect(surface));
    if (!ok) {
        operation = polygon_test ? "Polygon coverage" : "Line coverage";
        hr = E_FAIL;
    }
    return ok;
}

static BOOL check_lines(void)
{
#if DIRECT3D_VERSION >= 0x0900
    D3DCAPS9 c;
#else
    D3DCAPS8 c;
#endif
    TRY("Line caps", dev->lpVtbl->GetDeviceCaps(dev, &c));
#if DIRECT3D_VERSION >= 0x0900
    if (smooth_line_test && !smooth_line_caps(&c)) return FALSE;
#endif
    if (!(c.LineCaps & D3DLINECAPS_ZTEST)) {
        expected = D3DLINECAPS_ZTEST;
        actual = c.LineCaps;
        hr = E_FAIL;
        return FALSE;
    }
    DWORD initial;
    TRY("Default LASTPIXEL", dev->lpVtbl->GetRenderState(dev, D3DRS_LASTPIXEL, &initial));
    if (!initial) {
        expected = TRUE;
        actual = initial;
        hr = E_FAIL;
        return FALSE;
    }
    TRY("Line clear", dev->lpVtbl->Clear(dev,0,NULL,D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,0xff000000,1,0));
    TRY("Line lighting", dev->lpVtbl->SetRenderState(dev, D3DRS_LIGHTING, FALSE));
    TRY("Line depth", dev->lpVtbl->SetRenderState(dev, D3DRS_ZENABLE, D3DZB_TRUE));
    TRY("Line Z compare", dev->lpVtbl->SetRenderState(dev, D3DRS_ZFUNC, D3DCMP_LESS));
    if (!line_fvf(D3DFVF_XYZRHW | D3DFVF_DIFFUSE)) return FALSE;
    TRY("Begin lines", dev->lpVtbl->BeginScene(dev));
    BOOL ok;
#if DIRECT3D_VERSION >= 0x0900
    if (smooth_line_test) ok = smooth_line_scene();
    else
#endif
        ok = polygon_test ? polygon_scene() : line_scene();
    HRESULT end = dev->lpVtbl->EndScene(dev);
    if (!ok) return FALSE;
    TRY("End lines", end);
    LineSurface *surface;
#if DIRECT3D_VERSION >= 0x0900
    TRY("Line back buffer", IDirect3DDevice9_GetBackBuffer(dev,0,0,D3DBACKBUFFER_TYPE_MONO,&surface));
#else
    TRY("Line back buffer", IDirect3DDevice8_GetBackBuffer(dev,0,D3DBACKBUFFER_TYPE_MONO,&surface));
#endif
    ok = line_pixels(surface);
    surface->lpVtbl->Release(surface);
    return ok;
}
