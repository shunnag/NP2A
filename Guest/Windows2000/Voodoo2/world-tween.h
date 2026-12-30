/* Fixed-function vertex tweening on the system Direct3D 8 and 9 HALs.
 * Read the back buffer before it is reused by the ordinary test.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
static BOOL tween_test;
enum { TWEEN_POS = 1, TWEEN_NORMAL = 2, TWEEN_SPLIT = 4 };

#if DIRECT3D_VERSION >= 0x0900
// Two separate key frames in managed VBs. Stream offset, first
// vertex and stride padding all contribute to the source address.
static BOOL tween_pair(const float *data)
{
    for (unsigned k = 0; k < 2; ++k) {
        unsigned stride = 28, offset = 8;
        IDirect3DVertexBuffer9 *vb;
        TRY("Create tween VB", IDirect3DDevice9_CreateVertexBuffer(dev, offset + 5*stride,
            D3DUSAGE_WRITEONLY, 0, D3DPOOL_MANAGED, &vb, NULL));
        BYTE *dst;
        hr = IDirect3DVertexBuffer9_Lock(vb, 0, 0, (void **)&dst, 0);
        operation = "Lock tween VB";
        if (SUCCEEDED(hr)) {
            for (unsigned i = 0; i < 4; ++i)
                __builtin_memcpy(dst + offset + (i+1)*stride, data + i*12 + k*6, 24);
            operation = "Unlock tween VB";
            hr = IDirect3DVertexBuffer9_Unlock(vb);
        }
        if (SUCCEEDED(hr)) {
            operation = "Bind tween VB";
            hr = IDirect3DDevice9_SetStreamSource(dev, k, vb, offset, stride);
        }
        IDirect3DVertexBuffer9_Release(vb);
        if (FAILED(hr)) return FALSE;
    }
    TRY("Split tween", IDirect3DDevice9_DrawPrimitive(dev, D3DPT_TRIANGLESTRIP, 1, 2));
    for (unsigned k = 0; k < 2; ++k)
        TRY("Unbind tween VB", IDirect3DDevice9_SetStreamSource(dev, k, NULL, 0, 0));
    return TRUE;
}
#endif

static BOOL tween_rows(unsigned fields, unsigned layout)
{
    static const float factors[] = {0,.25f,.75f,1};
    TRY("Begin tween", dev->lpVtbl->BeginScene(dev));
    // On D3D8, creating the declaration can submit a preceding clear
    // separately. Keep the clear and all four rows in the same scene.
    TRY("Clear tween", dev->lpVtbl->Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0, 1, 0));
    for (unsigned row = 0; row < 4; ++row) {
        float data[4*12];
        unsigned stride = layout == TWEEN_POS ? 7 : layout == TWEEN_NORMAL ? 9 : 12;
        for (unsigned i = 0; i < 4; ++i) {
            float x = 24 + (i & 1)*16 - .5f;
            float y = 18 + row*16 + (i & 2 ? 12 : 0) - .5f;
            float *v = data + i*stride;
            v[0] = x/64.f - 1;
            v[1] = 1 - y/64.f;
            v[2] = .5f;
            if (layout == TWEEN_POS) {
                const DWORD red = 0xffcc0000;
                __builtin_memcpy(v + 3, &red, 4);
                v[4] = v[0] + .5f;
                v[5] = v[1];
                v[6] = v[2];
                continue;
            }
            v[3] = v[4] = 0;
            v[5] = -1;
            if (layout & TWEEN_POS) {
                v[6] = v[0] + (fields & TWEEN_POS ? .5f : 0);
                v[7] = v[1];
                v[8] = v[2];
            }
            v[stride-3] = fields & TWEEN_NORMAL ? 1 : 0;
            v[stride-2] = 0;
            v[stride-1] = fields & TWEEN_NORMAL ? 0 : -1;
        }
        DWORD t;
        __builtin_memcpy(&t, &factors[row], 4);
        TRY("Tween factor", dev->lpVtbl->SetRenderState(dev, D3DRS_TWEENFACTOR, t));
#if DIRECT3D_VERSION >= 0x0900
        if (layout & TWEEN_SPLIT) {
            if (!tween_pair(data)) return FALSE;
            continue;
        }
#endif
        const WORD ix[] = {0,1,2,2,1,3};
        if (row & 1) {
            TRY("Indexed tween", dev->lpVtbl->DrawIndexedPrimitiveUP(dev, D3DPT_TRIANGLELIST,
                0, 4, 2, ix, D3DFMT_INDEX16, data, stride*4));
        } else {
            TRY("Tween strip", dev->lpVtbl->DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, data, stride*4));
        }
    }
    TRY("End tween", dev->lpVtbl->EndScene(dev));
    return TRUE;
}

static BOOL tween_read(ZSurface *target, unsigned fields)
{
    // Positions move by 32 pixels. With normalization disabled, the
    // two orthogonal lights give exact multiples of 51 per channel.
    const unsigned left[] = {24,32,48,56};
    const DWORD colors[] = {0xcc0000,0x993300,0x339900,0x00cc00};
    RECT area = {0,0,128,128}, bars[4];
    for (unsigned i = 0; i < 4; ++i) {
        unsigned x = left[fields & TWEEN_POS ? i : 0], y = 18+16*i;
        bars[i] = (RECT){x, y, x+16, y+12};
    }
    BOOL lit = (fields & TWEEN_NORMAL) != 0;
#if DIRECT3D_VERSION < 0x0900
    // The D3D8 software path retains the primary normal for lighting.
    if (software) lit = FALSE;
#endif
    D3DLOCKED_RECT lock;
    TRY("Lock tween", target->lpVtbl->LockRect(target, &lock, &area, D3DLOCK_READONLY));
    BOOL ok = lock.pBits && lock.Pitch >= (LONG)(128 * (bits / 8));
    for (int y = 0; ok && y < 128; ++y) {
        const BYTE *line = (const BYTE *)lock.pBits + y*lock.Pitch;
        int start = 0, end = 0;
        DWORD color = 0;
        for (unsigned i = 0; i < 4; ++i) if (y >= bars[i].top && y < bars[i].bottom) {
            start = bars[i].left;
            end = bars[i].right;
            color = colors[lit ? i : 0];
        }
        for (int x = 0; x < 128; ++x) {
            DWORD rgb = x >= start && x < end ? color : 0;
            if (bits == 16) {
                expected = ((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x7e0) | ((rgb >> 3) & 31);
                actual = ((const WORD *)line)[x];
            } else {
                expected = rgb;
                actual = ((const DWORD *)line)[x] & 0xffffff;
            }
            if (actual != expected) {
#if DIRECT3D_VERSION >= 0x0900
                bad_x = x;
                bad_y = y;
#endif
                ok = FALSE;
                break;
            }
        }
    }
    TRY("Unlock tween", target->lpVtbl->UnlockRect(target));
    if (!ok) {
        operation = fields == TWEEN_POS ? "Tween position" : fields == TWEEN_NORMAL ?
                    "Tween normal" : "Tween both";
        hr = E_FAIL;
    }
    return ok;
}

static BOOL tween_scene(unsigned fields, unsigned layout)
{
    TRY("Tween lighting", dev->lpVtbl->SetRenderState(dev, D3DRS_LIGHTING, layout != TWEEN_POS));
    ZSurface *target;
#if DIRECT3D_VERSION >= 0x0900
    D3DVERTEXELEMENT9 e[5] = {{0,0,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,0},
                              {0,12,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_NORMAL,0}};
    unsigned i = 2;
    if (layout == TWEEN_POS) e[1] = (D3DVERTEXELEMENT9){0,12,D3DDECLTYPE_D3DCOLOR,0,D3DDECLUSAGE_COLOR,0};
    if (layout & TWEEN_POS)
        e[i++] = (D3DVERTEXELEMENT9){0,layout == TWEEN_POS ? 16 : 24,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_POSITION,1};
    if (layout & TWEEN_NORMAL) {
        e[i] = (D3DVERTEXELEMENT9){0,12*i,D3DDECLTYPE_FLOAT3,0,D3DDECLUSAGE_NORMAL,1};
        ++i;
    }
    if (layout & TWEEN_SPLIT) {
        e[2].Stream = e[3].Stream = 1;
        e[2].Offset = 0;
        e[3].Offset = 12;
    }
    e[i] = (D3DVERTEXELEMENT9)D3DDECL_END();
    IDirect3DVertexDeclaration9 *decl;
    TRY("Create tween", IDirect3DDevice9_CreateVertexDeclaration(dev, e, &decl));
    HRESULT set = IDirect3DDevice9_SetVertexDeclaration(dev, decl);
    IDirect3DVertexDeclaration9_Release(decl);
    TRY("Bind tween", set);
    if (!tween_rows(fields, layout)) return FALSE;
    TRY("Tween target", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &target));
#else
    DWORD decl[6] = {D3DVSD_STREAM(0), D3DVSD_REG(D3DVSDE_POSITION, D3DVSDT_FLOAT3),
                     D3DVSD_REG(D3DVSDE_NORMAL, D3DVSDT_FLOAT3)};
    unsigned i = 3;
    if (layout == TWEEN_POS) decl[2] = D3DVSD_REG(D3DVSDE_DIFFUSE, D3DVSDT_D3DCOLOR);
    if (layout & TWEEN_POS) decl[i++] = D3DVSD_REG(D3DVSDE_POSITION2, D3DVSDT_FLOAT3);
    if (layout & TWEEN_NORMAL) decl[i++] = D3DVSD_REG(D3DVSDE_NORMAL2, D3DVSDT_FLOAT3);
    decl[i] = D3DVSD_END();
    DWORD shader;
    TRY("Create tween", IDirect3DDevice8_CreateVertexShader(dev, decl, NULL, &shader, 0));
    HRESULT set = IDirect3DDevice8_SetVertexShader(dev, shader);
    BOOL drawn = SUCCEEDED(set) && tween_rows(fields, layout);
    HRESULT deleted = IDirect3DDevice8_DeleteVertexShader(dev, shader);
    if (FAILED(set)) TRY("Bind tween", set);
    if (!drawn) return FALSE;
    TRY("Delete tween", deleted);
    TRY("Tween target", IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &target));
#endif
    BOOL ok = tween_read(target, fields);
    target->lpVtbl->Release(target);
    return ok;
}

static BOOL check_tween(void)
{
#if DIRECT3D_VERSION >= 0x0900
    D3DCAPS9 caps;
    D3DVIEWPORT9 saved, view = {0,0,128,128,0,1};
    D3DMATERIAL9 white = {0};
    D3DLIGHT9 light = {0};
#else
    D3DCAPS8 caps;
    D3DVIEWPORT8 saved, view = {0,0,128,128,0,1};
    D3DMATERIAL8 white = {0};
    D3DLIGHT8 light = {0};
#endif
    TRY("Tween caps", dev->lpVtbl->GetDeviceCaps(dev, &caps));
    if (!software && !(caps.VertexProcessingCaps & D3DVTXPCAPS_TWEENING)) {
        expected = D3DVTXPCAPS_TWEENING;
        actual = caps.VertexProcessingCaps;
        hr = D3DERR_NOTAVAILABLE;
        return FALSE;
    }
    TRY("Save tween viewport", dev->lpVtbl->GetViewport(dev, &saved));
    TRY("Tween viewport", dev->lpVtbl->SetViewport(dev, &view));
    TRY("Cull tween", dev->lpVtbl->SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("Unnormalized tween", dev->lpVtbl->SetRenderState(dev, D3DRS_NORMALIZENORMALS, FALSE));
    white.Diffuse.r = white.Diffuse.g = white.Diffuse.b = white.Diffuse.a = 1;
    TRY("White material", dev->lpVtbl->SetMaterial(dev, &white));
    light.Type = D3DLIGHT_DIRECTIONAL;
    light.Diffuse.r = .8f;
    light.Direction.z = 1;
    TRY("Red light", dev->lpVtbl->SetLight(dev, 0, &light));
    light.Direction.z = light.Diffuse.r = 0;
    light.Diffuse.g = .8f;
    light.Direction.x = -1;
    TRY("Green light", dev->lpVtbl->SetLight(dev, 1, &light));
    for (unsigned i = 0; i < 2; ++i) TRY("Enable tween lights", dev->lpVtbl->LightEnable(dev, i, TRUE));
    TRY("Enable tween", dev->lpVtbl->SetRenderState(dev, D3DRS_VERTEXBLEND, D3DVBF_TWEENING));
    for (unsigned fields = 1; fields <= 3; ++fields) {
        // NT5 software processing can use stale data for a missing
        // position or normal. Explicitly repeat the unchanged component.
        // Hardware tests both partial layouts and the full declaration.
        unsigned layout = software ? TWEEN_POS | TWEEN_NORMAL : fields;
#if DIRECT3D_VERSION >= 0x0900
        if (!software && fields == (TWEEN_POS | TWEEN_NORMAL) && caps.MaxStreams >= 2 &&
            (caps.DevCaps2 & D3DDEVCAPS2_STREAMOFFSET)) layout |= TWEEN_SPLIT;
#endif
        if (!tween_scene(fields, layout)) return FALSE;
    }
    TRY("Disable tween", dev->lpVtbl->SetRenderState(dev, D3DRS_VERTEXBLEND, D3DVBF_DISABLE));
    TRY("Reset tween", dev->lpVtbl->SetRenderState(dev, D3DRS_TWEENFACTOR, 0));
    for (unsigned i = 0; i < 2; ++i) TRY("Disable tween lights", dev->lpVtbl->LightEnable(dev, i, FALSE));
    TRY("Restore viewport", dev->lpVtbl->SetViewport(dev, &saved));
    return TRUE;
}
