/* DirectX 7 guest test. Run through Windows' own DDRAW.DLL, including the
 * enumerator for non-display devices. Never infer acceleration from a PCI ID.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS_V2_DIRECTX_H
#define RS_V2_DIRECTX_H
#define COBJMACROS
#define DIRECTDRAW_VERSION 0x0700
#define DIRECT3D_VERSION 0x0700
#include <ddraw.h>
#include <d3d.h>

enum { DX_LIMIT = 16, DX_WIDTH = 128, DX_HEIGHT = 96 };
typedef struct {
    GUID id;
    unsigned flags;
} DXEntry;
typedef struct {
    unsigned n;
    DXEntry entries[DX_LIMIT];
} DXList;

static BOOL CALLBACK dx_adapter(GUID *id, char *description, char *name, void *user, HMONITOR monitor)
{
    (void)name; (void)description;
    DXList *list = user;
    if (list->n == DX_LIMIT) return DDENUMRET_CANCEL;
    DXEntry *e = list->entries + list->n++;
    if (id) e->id = *id;
    e->flags = (id ? 1 : 0) + (monitor ? 2 : 0);
    return DDENUMRET_OK;
}

static HRESULT CALLBACK dx_device(char *description, char *name, D3DDEVICEDESC7 *desc, void *user)
{
    (void)description; (void)name;
    DXList *list = user;
    if (list->n == DX_LIMIT) return D3DENUMRET_CANCEL;
    DXEntry *e = list->entries + list->n++;
    e->id = desc->deviceGUID;
    e->flags = desc->dwDevCaps;
    return D3DENUMRET_OK;
}

static DWORD dx_pixel(DDSURFACEDESC2 *d, int x, int y)
{
    unsigned bytes = d->ddpfPixelFormat.dwRGBBitCount / 8;
    const BYTE *p = (const BYTE *)d->lpSurface + y * d->lPitch + x * bytes;
    if (bytes < 2 || bytes > 4) return 0;
    DWORD value = p[0] | ((DWORD)p[1] << 8);
    if (bytes > 2) value |= (DWORD)p[2] << 16;
    if (bytes > 3) value |= (DWORD)p[3] << 24;
    return value & (d->ddpfPixelFormat.dwRBitMask | d->ddpfPixelFormat.dwGBitMask |
                    d->ddpfPixelFormat.dwBBitMask);
}

typedef struct { float x, y, z, w; DWORD color; } DXVertex;
static DXVertex dx_vertices[] = {
    {8, 88, 0.5f, 1, 0xffff0000}, {64, 8, 0.5f, 1, 0xffff0000},
    {120, 88, 0.5f, 1, 0xffff0000}
};

static HRESULT dx_draw(IDirectDraw7 *dd, IDirect3D7 *d3d, DXEntry *e)
{
    /* Constant red triangle on blue. Probe the centre and a corner well
       away from all edges, across 555/565/888 primary pixel formats. */
    IDirectDrawSurface7 *surface = NULL;
    IDirect3DDevice7 *device = NULL;
    DDSURFACEDESC2 d = {0};
    D3DVIEWPORT7 vp = {0, 0, DX_WIDTH, DX_HEIGHT, 0, 1};
    DDBLTFX fill = {0};
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = DX_WIDTH;
    d.dwHeight = DX_HEIGHT;
    d.ddsCaps.dwCaps = DDSCAPS_3DDEVICE | DDSCAPS_OFFSCREENPLAIN |
        ((e->flags & D3DDEVCAPS_HWRASTERIZATION) ? DDSCAPS_VIDEOMEMORY : DDSCAPS_SYSTEMMEMORY);
    HRESULT hr;
    unsigned step = 0;
#define DX_TRY(expr) do { ++step; hr = (expr); if (FAILED(hr)) goto out; } while (0)
    DX_TRY(IDirectDraw7_CreateSurface(dd, &d, &surface, NULL));
    DX_TRY(IDirectDrawSurface7_GetSurfaceDesc(surface, &d));
    fill.dwSize = sizeof fill;
    fill.dwFillColor = d.ddpfPixelFormat.dwGBitMask;
    DX_TRY(IDirectDrawSurface7_Blt(surface, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fill));
    DX_TRY(IDirectDrawSurface7_Lock(surface, NULL, &d, DDLOCK_READONLY | DDLOCK_WAIT, NULL));
    BOOL green = d.ddpfPixelFormat.dwGBitMask && dx_pixel(&d, 2, 2) == fill.dwFillColor;
    DX_TRY(IDirectDrawSurface7_Unlock(surface, NULL));
    report(60, green);
    DX_TRY(IDirect3D7_CreateDevice(d3d, &e->id, surface, &device));
    DX_TRY(IDirect3DDevice7_SetViewport(device, &vp));
    DX_TRY(IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE));
    DX_TRY(IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, FALSE));
    DX_TRY(IDirect3DDevice7_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xff0000ff, 1, 0));
    DX_TRY(IDirect3DDevice7_BeginScene(device));
    hr = IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLELIST, D3DFVF_XYZRHW | D3DFVF_DIFFUSE,
                                        dx_vertices, 3, 0);
    HRESULT end = IDirect3DDevice7_EndScene(device);
    DX_TRY(hr);
    DX_TRY(end);
    DX_TRY(IDirectDrawSurface7_Lock(surface, NULL, &d, DDLOCK_READONLY | DDLOCK_WAIT, NULL));
    DWORD centre = dx_pixel(&d, 64, 48), corner = dx_pixel(&d, 2, 2);
    DX_TRY(IDirectDrawSurface7_Unlock(surface, NULL));
    report(61, centre);
    report(62, corner);
    report(63, centre && corner && centre != corner && centre == d.ddpfPixelFormat.dwRBitMask &&
               corner == d.ddpfPixelFormat.dwBBitMask);
out:
    if (device) IDirect3DDevice7_Release(device);
    if (surface) IDirectDrawSurface7_Release(surface);
    if (FAILED(hr)) report(64, step);
    return hr;
#undef DX_TRY
}

static void dx_probe(DXEntry *adapter)
{
    IDirectDraw7 *dd = NULL;
    IDirect3D7 *d3d = NULL;
    DDDEVICEIDENTIFIER2 id;
    DDCAPS caps = {0};
    DXList devices;
    devices.n = 0;
    caps.dwSize = sizeof caps;
    report(51, adapter->flags);
    HRESULT hr = DirectDrawCreateEx((adapter->flags & 1) ? &adapter->id : NULL,
                                    (void **)&dd, &IID_IDirectDraw7, NULL);
    if (FAILED(hr)) goto out;
    if (SUCCEEDED(IDirectDraw7_GetDeviceIdentifier(dd, &id, 0)))
        report(52, (id.dwVendorId << 16) | (id.dwDeviceId & 65535));
    if (SUCCEEDED(IDirectDraw7_GetCaps(dd, &caps, NULL))) report(53, caps.dwCaps);
    hr = IDirectDraw7_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL);
    if (FAILED(hr)) goto out;
    hr = IDirectDraw7_QueryInterface(dd, &IID_IDirect3D7, (void **)&d3d);
    if (FAILED(hr)) goto out;
    hr = IDirect3D7_EnumDevices(d3d, dx_device, &devices);
    for (unsigned i = 0; i < devices.n; ++i) {
        DXEntry *e = devices.entries + i;
        report(54, e->id.Data1);
        report(55, e->flags);
        report(56, dx_draw(dd, d3d, e));
    }
out:
    if (d3d) IDirect3D7_Release(d3d);
    if (dd) IDirectDraw7_Release(dd);
    report(57, hr);
}

static void rs_directx(void)
{
    DXList adapters;
    adapters.n = 0;
    report(50, DirectDrawEnumerateExA(dx_adapter, &adapters, DDENUM_ATTACHEDSECONDARYDEVICES |
                                     DDENUM_DETACHEDSECONDARYDEVICES | DDENUM_NONDISPLAYDEVICES));
    for (unsigned i = 0; i < adapters.n; ++i) dx_probe(adapters.entries + i);
    report(58, adapters.n);
}
#endif
