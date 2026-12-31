/* Windows 2000 Direct3D 7 transform and lighting -> RS3D.
 * Applications opt in at source level. DDRAW.DLL and the enumerated
 * Direct3D devices remain entirely under the control of Windows.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS3D_DX7_H
#define RS3D_DX7_H
#ifndef COBJMACROS
#define COBJMACROS
#endif
#define DIRECTDRAW_VERSION 0x0700
#define DIRECT3D_VERSION 0x0700
#include "client.h"
#include <ddraw.h>
#include <d3d.h>

typedef struct {
    float x,y,z, nx,ny,nz;
    DWORD color;
} RSObjectVertex;
typedef struct {
    float x,y,z,rhw;
    DWORD diffuse, specular;
} RSLitVertex;

typedef struct {
    IDirectDraw7 *dd;
    IDirectDrawSurface7 *target;
    IDirect3D7 *d3d;
    IDirect3DDevice7 *device;
    IDirect3DVertexBuffer7 *object, *lit;
    unsigned capacity;
} RSDirect3D;

static void rs_dx7_close(RSDirect3D *p)
{
    if (p->lit) IDirect3DVertexBuffer7_Release(p->lit);
    if (p->object) IDirect3DVertexBuffer7_Release(p->object);
    if (p->device) IDirect3DDevice7_Release(p->device);
    if (p->target) IDirectDrawSurface7_Release(p->target);
    if (p->d3d) IDirect3D7_Release(p->d3d);
    if (p->dd) IDirectDraw7_Release(p->dd);
    *p = (RSDirect3D){0};
}

// Direct3D needs a render target even though only its vertex pipeline is
// used. Keep it off the desktop and allocate buffers once, outside the loop.
static HRESULT rs_dx7_open(RSDirect3D *p, DWORD w, DWORD h, DWORD capacity)
{
    _Static_assert(sizeof(RSObjectVertex) == 28 && sizeof(RSLitVertex) == 24, "FVF stride");
    if (!w || !h || !capacity || capacity > 3*RS3D_MAX_TRIANGLES) return E_INVALIDARG;
    DDSURFACEDESC2 d = {0};
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = w;
    d.dwHeight = h;
    d.ddsCaps.dwCaps = DDSCAPS_3DDEVICE | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    D3DVIEWPORT7 vp = {0, 0, w, h, 0, 1};
    D3DVERTEXBUFFERDESC vb = {sizeof vb, D3DVBCAPS_SYSTEMMEMORY,
                              D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE, capacity};
    HRESULT hr;
#define RS_TRY(expr) do { hr = (expr); if (FAILED(hr)) goto fail; } while (0)
    RS_TRY(DirectDrawCreateEx(NULL, (void **)&p->dd, &IID_IDirectDraw7, NULL));
    RS_TRY(IDirectDraw7_SetCooperativeLevel(p->dd, NULL, DDSCL_NORMAL));
    RS_TRY(IDirectDraw7_QueryInterface(p->dd, &IID_IDirect3D7, (void **)&p->d3d));
    RS_TRY(IDirectDraw7_CreateSurface(p->dd, &d, &p->target, NULL));
    RS_TRY(IDirect3D7_CreateDevice(p->d3d, &IID_IDirect3DRGBDevice, p->target, &p->device));
    RS_TRY(IDirect3DDevice7_SetViewport(p->device, &vp));
    RS_TRY(IDirect3D7_CreateVertexBuffer(p->d3d, &vb, &p->object, 0));
    vb.dwFVF = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR;
    RS_TRY(IDirect3D7_CreateVertexBuffer(p->d3d, &vb, &p->lit, 0));
    p->capacity = capacity;
    return D3D_OK;
fail:
    rs_dx7_close(p);
    return hr;
#undef RS_TRY
}

// Callers supply triangles fully inside the view volume. Clipping, texture
// coordinates and specular blending are outside this small interface.
static HRESULT rs_dx7_transform(RSDirect3D *p, const RSObjectVertex *source, unsigned n,
                                const WORD *indices, unsigned triangles, RS3DScene *scene)
{
    if (!n || n > p->capacity || !triangles || triangles > RS3D_MAX_TRIANGLES)
        return E_INVALIDARG;
    for (unsigned i = 0; i < 3*triangles; ++i)
        if (indices[i] >= n) return E_INVALIDARG;
    RSObjectVertex *obj;
    RSLitVertex *lit;
    HRESULT hr = IDirect3DVertexBuffer7_Lock(p->object, DDLOCK_WAIT | DDLOCK_WRITEONLY,
                                             (void **)&obj, NULL);
    if (FAILED(hr)) return hr;
    for (unsigned i = 0; i < n; ++i) obj[i] = source[i];
    hr = IDirect3DVertexBuffer7_Unlock(p->object);
    if (FAILED(hr)) return hr;
    hr = IDirect3DVertexBuffer7_ProcessVertices(p->lit, D3DVOP_TRANSFORM | D3DVOP_LIGHT,
                                               0, n, p->object, 0, p->device, 0);
    if (FAILED(hr)) return hr;
    hr = IDirect3DVertexBuffer7_Lock(p->lit, DDLOCK_WAIT | DDLOCK_READONLY, (void **)&lit, NULL);
    if (FAILED(hr)) return hr;
    scene->triangles = triangles;
    for (unsigned i = 0; i < 3*triangles; ++i) {
        RSLitVertex v = lit[indices[i]];
        scene->v[i] = rs3d_vertex(v.x, v.y, v.z, v.diffuse);
    }
    return IDirect3DVertexBuffer7_Unlock(p->lit);
}
#endif
