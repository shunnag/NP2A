/* Indexed fixed-function vertex blending. Same scene on the Direct3D 8
 * and 9 HALs, with the runtime's software T&L as a separate reference.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
static BOOL palette_test;
static const DWORD palette_colors[4] = {0xffff0000,0xff00ff00,0xff0000ff,0xffffff00};
static const unsigned palette_ids[4] = {255,3,0,79};
static const float palette_dx[4] = {16,-8,4,-16};

enum { PAL_BYTES = 0, PAL_COLOR = 1, PAL_DECL = 2 };
static BOOL palette_layout(unsigned n, unsigned layout)
{
    DWORD fvf = (D3DFVF_XYZB1 + 2*n) | D3DFVF_DIFFUSE;
#if DIRECT3D_VERSION >= 0x0900
    BOOL color = (layout & PAL_COLOR) != 0;
    if (layout & PAL_DECL) {
        D3DVERTEXELEMENT9 v[5];
        unsigned i = 0;
        v[i++] = (D3DVERTEXELEMENT9){0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0};
        if (n) v[i++] = (D3DVERTEXELEMENT9){0,12,D3DDECLTYPE_FLOAT1+n-1,0,D3DDECLUSAGE_BLENDWEIGHT,0};
        v[i++] = (D3DVERTEXELEMENT9){0,12+4*n,color ? D3DDECLTYPE_D3DCOLOR : D3DDECLTYPE_UBYTE4,
                                    0,D3DDECLUSAGE_BLENDINDICES,0};
        v[i++] = (D3DVERTEXELEMENT9){0,16+4*n,D3DDECLTYPE_D3DCOLOR,0,D3DDECLUSAGE_COLOR,0};
        v[i] = (D3DVERTEXELEMENT9)D3DDECL_END();
        IDirect3DVertexDeclaration9 *decl;
        TRY("Create palette declaration", IDirect3DDevice9_CreateVertexDeclaration(dev, v, &decl));
        HRESULT bound = IDirect3DDevice9_SetVertexDeclaration(dev, decl);
        IDirect3DVertexDeclaration9_Release(decl);
        TRY("Bind palette declaration", bound);
    } else {
        fvf |= color ? D3DFVF_LASTBETA_D3DCOLOR : D3DFVF_LASTBETA_UBYTE4;
        TRY("Matrix palette FVF", IDirect3DDevice9_SetFVF(dev, fvf));
    }
#else
    if (layout != PAL_BYTES) return FALSE;
    TRY("Matrix palette FVF", IDirect3DDevice8_SetVertexShader(dev, fvf | D3DFVF_LASTBETA_UBYTE4));
#endif
    return TRUE;
}

static BOOL palette_strip(unsigned n, unsigned layout)
{
    if (!palette_layout(n, layout)) return FALSE;
    // For zero weights, select matrix 255 at all four corners so
    // falling back to world 0 shifts the entire red bar by 12 pixels.
    // The remaining rows permute the matrix order at each corner.
    float data[4*8];
    for (unsigned i = 0; i < 4; ++i) {
        float *v = data + i*(5+n);
        DWORD packed = 0;
        float offset = 0, remaining = 1;
        for (unsigned j = 0; j <= n; ++j) {
            unsigned k = n ? (i+j) & 3 : 0;
            float weight = j == n ? remaining : (j+1)/8.f;
            if (j < n) v[3+j] = weight;
            remaining -= weight;
            packed |= palette_ids[k] << (j*8);
            offset += weight * palette_dx[k];
        }
        float x = 36 + (i&1)*24 - .5f;
        float y = 18 + n*16 + (i&2 ? 12 : 0) - .5f;
        v[0] = (x-offset) / 64.f - 1;
        v[1] = 1 - y / 64.f;
        v[2] = .5f;
        __builtin_memcpy(v+3+n, &packed, 4);
        __builtin_memcpy(v+4+n, palette_colors+n, 4);
    }
    TRY("Palette weights", dev->lpVtbl->SetRenderState(dev, D3DRS_VERTEXBLEND, n ? n : D3DVBF_0WEIGHTS));
    const WORD ix[] = {0,1,2,2,1,3};
    if (n & 1) {
        TRY("Palette indexed", dev->lpVtbl->DrawIndexedPrimitiveUP(dev, D3DPT_TRIANGLELIST,
            0, 4, 2, ix, D3DFMT_INDEX16, data, (5+n)*4));
    } else {
        TRY("Palette strip", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, data, (5+n)*4));
    }
    return TRUE;
}

static BOOL palette_read(ZSurface *target, unsigned layout)
{
    RECT area = {16,16,80,80};
    D3DLOCKED_RECT lock;
    TRY("Palette lock", target->lpVtbl->LockRect(target, &lock, &area, D3DLOCK_READONLY));
    BOOL ok = lock.pBits && lock.Pitch >= (LONG)(64 * (bits / 8));
    for (unsigned y = 0; ok && y < 64; ++y) {
        const BYTE *row = (const BYTE *)lock.pBits + y*lock.Pitch;
        for (unsigned x = 0; x < 64; ++x) {
            unsigned band = y / 16, left = 20;
#if DIRECT3D_VERSION >= 0x0900
            // NT5 D3D9 SWVP uses world 0 with D3DVBF_0WEIGHTS.
            // Check this known reference separately. It must never
            // make the hardware path accept the wrong transform.
            if (software && !band) left = 8;
#endif
            BOOL inside = y%16 >= 2 && y%16 < 14 && x >= left && x < left+24;
            DWORD rgb = inside ? palette_colors[band] & 0xffffff : 0;
            if (bits == 16) {
                expected = ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31);
                actual = ((const WORD *)row)[x];
            } else {
                expected = rgb;
                actual = ((const DWORD *)row)[x] & 0xffffff;
            }
            if (expected != actual) {
#if DIRECT3D_VERSION >= 0x0900
                bad_x = 16+x;
                bad_y = 16+y;
#endif
                ok = FALSE;
                break;
            }
        }
    }
    TRY("Unlock palette result", target->lpVtbl->UnlockRect(target));
    if (!ok) {
        static const char * const name[] = {"FVF UBYTE4", "FVF D3DCOLOR", "Decl UBYTE4", "Decl D3DCOLOR"};
        operation = name[layout];
        hr = E_FAIL;
    }
    return ok;
}

static BOOL palette_scene(unsigned layout)
{
#if DIRECT3D_VERSION >= 0x0900
    D3DCAPS9 caps;
    D3DVIEWPORT9 saved, small_view = {0,0,128,128,0,1};
#else
    D3DCAPS8 caps;
    D3DVIEWPORT8 saved, small_view = {0,0,128,128,0,1};
#endif
    TRY("Indexed blending caps", dev->lpVtbl->GetDeviceCaps(dev, &caps));
    if (!software && (caps.MaxVertexBlendMatrixIndex < 255 || caps.MaxVertexBlendMatrices < 4)) {
        expected = 255;
        actual = caps.MaxVertexBlendMatrixIndex;
        hr = D3DERR_NOTAVAILABLE;
        return FALSE;
    }
    TRY("Save viewport", dev->lpVtbl->GetViewport(dev, &saved));
    TRY("Palette viewport", dev->lpVtbl->SetViewport(dev, &small_view));
    TRY("Palette clear", dev->lpVtbl->Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0));
    TRY("Palette lighting", dev->lpVtbl->SetRenderState(dev, D3DRS_LIGHTING, FALSE));
    TRY("Palette cull", dev->lpVtbl->SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("Palette indices", dev->lpVtbl->SetRenderState(dev, D3DRS_INDEXEDVERTEXBLENDENABLE, TRUE));
    D3DMATRIX matrix = {.m={{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}}};
    for (unsigned i = 0; i < 4; ++i) {
        matrix.m[3][0] = palette_dx[i] / 64.f;
        TRY("Palette transform", dev->lpVtbl->SetTransform(dev, D3DTS_WORLDMATRIX(palette_ids[i]), &matrix));
    }
    TRY("Begin palette", dev->lpVtbl->BeginScene(dev));
    BOOL drawn = TRUE;
    for (unsigned i = 0; i < 4 && drawn; ++i) drawn = palette_strip(i, layout);
    HRESULT end = dev->lpVtbl->EndScene(dev);
    if (!drawn) return FALSE;
    TRY("End palette", end);
    TRY("Disable blending", dev->lpVtbl->SetRenderState(dev, D3DRS_VERTEXBLEND, D3DVBF_DISABLE));
    TRY("Disable indices", dev->lpVtbl->SetRenderState(dev, D3DRS_INDEXEDVERTEXBLENDENABLE, FALSE));
    matrix.m[3][0] = 0;
    for (unsigned i = 0; i < 4; ++i)
        TRY("Restore transform", dev->lpVtbl->SetTransform(dev, D3DTS_WORLDMATRIX(palette_ids[i]), &matrix));
    TRY("Restore viewport", dev->lpVtbl->SetViewport(dev, &saved));
    ZSurface *target;
#if DIRECT3D_VERSION >= 0x0900
    TRY("Palette target", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &target));
#else
    TRY("Palette target", IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &target));
#endif
    BOOL ok = palette_read(target, layout);
    target->lpVtbl->Release(target);
    return ok;
}

static BOOL check_palette(void)
{
#if DIRECT3D_VERSION >= 0x0900
    if (!palette_scene(PAL_COLOR) || !palette_scene(PAL_DECL | PAL_BYTES) ||
        !palette_scene(PAL_DECL | PAL_COLOR)) return FALSE;
#endif
    return palette_scene(PAL_BYTES);
}
