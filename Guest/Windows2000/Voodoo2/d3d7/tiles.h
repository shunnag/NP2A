/* Direct3D 7, one opaque landscape of 81 tiles. Shared by the Windows
 * sample and the pixel-checking client. Uses only public DirectX APIs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
typedef struct {
    float x, y, z, w;
    DWORD color;
} TileVertex;
enum { DEMO_X = 640, DEMO_Y = 480, CUBES = 81, TRIS = 6 * CUBES };
static TileVertex shape[TRIS * 3];
static ULONG count;
static float wave(DWORD phase)
{
    LONG p = (LONG)(phase & 127) - 64;
    return p * (64 - (p > 0 ? p : -p)) * (1.f / 1024);
}
static TileVertex vert(int x, int y, DWORD color)
{
    TileVertex v = {(float)x, (float)y, 0.25f, 1.f, color};
    return v;
}
static void quad(TileVertex a, TileVertex b, TileVertex c, TileVertex d)
{
    shape[count++] = a;
    shape[count++] = b;
    shape[count++] = c;
    shape[count++] = a;
    shape[count++] = c;
    shape[count++] = d;
}
static unsigned blend(unsigned c, unsigned e, unsigned a)
{
    unsigned d = 0xff000000u;
    for (unsigned k = 0; k < 24; k += 8)
        d |= ((((c >> k) & 255) * (256 - a) + ((e >> k) & 255) * a) >> 8) << k;
    return d;
}
static void cubes(unsigned frame)
{
    count = 0;
    for (unsigned diag = 0; diag <= 16; diag++) {
        for (int i = 0; i < 9; i++) {
            int j = (int)diag - i;
            if (j < 0 || j > 8) continue;
            unsigned k = (i - 4) * (i - 4) + (j - 4) * (j - 4);
            unsigned z = 68 + (int)(wave((int)frame * 3 - (int)k * 5) * 50);
            int x = 320 + (i - j) * 33, y = 161 + diag * 17;
            unsigned a = blend(0x57f4dc, 0x7257fa, (k * 7 + diag * 6) % 256);
            if (z > 87) a = blend(a, 0xffbb45, (z - 87) * 8);
            DWORD l = blend(a, 0x061537, 65), r = blend(a, 0x071036, 150);
            int t = y - (int)z;
            quad(vert(x - 30, t, l), vert(x, t + 15, l), vert(x, y + 15, 0xff121b54),
                 vert(x - 30, y, 0xff141644));
            quad(vert(x, t + 15, r), vert(x + 30, t, r), vert(x + 30, y, 0xff070d26),
                 vert(x, y + 15, 0xff100d33));
            quad(vert(x - 30, t, a), vert(x, t - 15, blend(a, 0xeafff8, 118)), vert(x + 30, t, a),
                 vert(x, t + 15, blend(a, 0x603aeb, 32)));
        }
    }
}

#if RS_XPDM_TEXTURE
#include "sample.h"
#endif
static HRESULT CALLBACK z_format(DDPIXELFORMAT *format, void *result)
{
    if (format->dwFlags != DDPF_ZBUFFER || format->dwZBufferBitDepth != 16 || format->dwZBitMask != 0xffff)
        return D3DENUMRET_OK;
    *(DDPIXELFORMAT *)result = *format;
    return D3DENUMRET_CANCEL;
}
static WORD indices[TRIS * 3];

typedef struct {
    IDirectDraw7 *dd;
    IDirectDrawSurface7 *target, *zs, *image, *desktop;
    IDirect3D7 *d3;
    IDirect3DDevice7 *dev;
    IDirectDrawClipper *clipper;
    D3DDEVICEDESC7 caps;
    DWORD passes, width, height;
    HWND exclusive;
    BOOL modulated;
} Tiles;

#define TILE_DX(expr)                                                                                        \
    do {                                                                                                     \
        HRESULT result = (expr);                                                                             \
        if (FAILED(result)) return result;                                                                   \
    } while (0)

static HRESULT tiles_create(Tiles *g, BOOL depth, HWND exclusive, DWORD width)
{
    if (width != DEMO_X && (!exclusive || (width != 800 && width != 1024))) return DDERR_INVALIDMODE;
    g->width = width;
    g->height = width * 3 / 4;
    D3DVIEWPORT7 vp = {0, 0, g->width, g->height, 0, 1};
    DDSURFACEDESC2 d = {0};
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = g->width;
    d.dwHeight = g->height;
    d.ddsCaps.dwCaps = DDSCAPS_3DDEVICE | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
    TILE_DX(DirectDrawCreateEx(NULL, (void **)&g->dd, &IID_IDirectDraw7, NULL));
    TILE_DX(IDirectDraw7_SetCooperativeLevel(g->dd, exclusive,
                                             exclusive ? DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN : DDSCL_NORMAL));
    g->exclusive = exclusive;
    if (exclusive) TILE_DX(IDirectDraw7_SetDisplayMode(g->dd, g->width, g->height, 16, 0, 0));
    TILE_DX(IDirectDraw7_QueryInterface(g->dd, &IID_IDirect3D7, (void **)&g->d3));
    if (exclusive) {
        DDSURFACEDESC2 flip = {0};
        flip.dwSize = sizeof(flip);
        flip.dwFlags = DDSD_CAPS | DDSD_BACKBUFFERCOUNT;
        flip.dwBackBufferCount = 1;
        flip.ddsCaps.dwCaps =
            DDSCAPS_PRIMARYSURFACE | DDSCAPS_3DDEVICE | DDSCAPS_COMPLEX | DDSCAPS_FLIP | DDSCAPS_VIDEOMEMORY;
        TILE_DX(IDirectDraw7_CreateSurface(g->dd, &flip, &g->desktop, NULL));
        DDSCAPS2 back = {0};
        back.dwCaps = DDSCAPS_BACKBUFFER;
        TILE_DX(IDirectDrawSurface7_GetAttachedSurface(g->desktop, &back, &g->target));
    } else {
        TILE_DX(IDirectDraw7_CreateSurface(g->dd, &d, &g->target, NULL));
    }
    if (depth) {
        DDSURFACEDESC2 zd = d;
        zd.dwFlags |= DDSD_PIXELFORMAT;
        zd.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
        TILE_DX(IDirect3D7_EnumZBufferFormats(g->d3, &IID_IDirect3DHALDevice, z_format, &zd.ddpfPixelFormat));
        TILE_DX(zd.ddpfPixelFormat.dwSize ? DD_OK : DDERR_INVALIDPIXELFORMAT);
        TILE_DX(IDirectDraw7_CreateSurface(g->dd, &zd, &g->zs, NULL));
        TILE_DX(IDirectDrawSurface7_AddAttachedSurface(g->target, g->zs));
    }
    TILE_DX(IDirect3D7_CreateDevice(g->d3, &IID_IDirect3DHALDevice, g->target, &g->dev));
    TILE_DX(IDirect3DDevice7_GetCaps(g->dev, &g->caps));
    if (g->caps.deviceGUID.Data1 != IID_IDirect3DHALDevice.Data1 ||
        !(g->caps.dwDevCaps & D3DDEVCAPS_HWRASTERIZATION))
        return DDERR_NO3D;
    TILE_DX(IDirect3DDevice7_SetViewport(g->dev, &vp));
    TILE_DX(IDirect3DDevice7_SetRenderState(g->dev, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE));
    TILE_DX(IDirect3DDevice7_SetRenderState(g->dev, D3DRENDERSTATE_ZENABLE, depth));
    if (depth) {
        TILE_DX(IDirect3DDevice7_SetRenderState(g->dev, D3DRENDERSTATE_ZWRITEENABLE, TRUE));
        TILE_DX(IDirect3DDevice7_SetRenderState(g->dev, D3DRENDERSTATE_ZFUNC, D3DCMP_LESS));
    }
    TILE_DX(IDirect3DDevice7_SetRenderState(g->dev, D3DRENDERSTATE_LIGHTING, FALSE));
#if RS_XPDM_TEXTURE
    DDSURFACEDESC2 tex = {0};
    tex.dwSize = sizeof tex;
    tex.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    tex.dwWidth = tex.dwHeight = 256;
    tex.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    TILE_DX(IDirect3DDevice7_EnumTextureFormats(g->dev, sample_format, &tex.ddpfPixelFormat));
    TILE_DX(tex.ddpfPixelFormat.dwSize ? DD_OK : DDERR_INVALIDPIXELFORMAT);
    TILE_DX(IDirectDraw7_CreateSurface(g->dd, &tex, &g->image, NULL));
    TILE_DX(paint(g->image, 0));
    TILE_DX(IDirect3DDevice7_SetRenderState(g->dev, D3DRENDERSTATE_TEXTUREPERSPECTIVE, TRUE));
    TILE_DX(IDirect3DDevice7_SetTexture(g->dev, 0, g->image));
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
    // RGB565 has no alpha channel. Keep stage zero's alpha operation
    // defined even though the opaque surface does not blend it.
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE));
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1));
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_MINFILTER, D3DTFN_LINEAR));
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_MAGFILTER, D3DTFG_LINEAR));
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_MIPFILTER, D3DTFP_NONE));
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_ADDRESSU, D3DTADDRESS_WRAP));
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_ADDRESSV, D3DTADDRESS_WRAP));
    TILE_DX(IDirect3DDevice7_ValidateDevice(g->dev, &g->passes));
    TILE_DX(g->passes == 1 ? DD_OK : DDERR_UNSUPPORTED);
#endif
    return DD_OK;
}

#if RS_XPDM_TEXTURE
static inline HRESULT tiles_light(Tiles *g, BOOL on)
{
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE));
    TILE_DX(IDirect3DDevice7_SetTextureStageState(g->dev, 0, D3DTSS_COLOROP,
                                                  on ? D3DTOP_MODULATE : D3DTOP_SELECTARG1));
    TILE_DX(IDirect3DDevice7_ValidateDevice(g->dev, &g->passes));
    if (g->passes != 1) return DDERR_UNSUPPORTED;
    g->modulated = on;
    return DD_OK;
}

static HRESULT tiles_attach(Tiles *g, HWND w)
{
    DDSURFACEDESC2 screen = {0};
    screen.dwSize = sizeof(screen);
    screen.dwFlags = DDSD_CAPS;
    screen.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    TILE_DX(IDirectDraw7_CreateSurface(g->dd, &screen, &g->desktop, NULL));
    TILE_DX(IDirectDraw7_CreateClipper(g->dd, 0, &g->clipper, NULL));
    TILE_DX(IDirectDrawClipper_SetHWnd(g->clipper, 0, w));
    TILE_DX(IDirectDrawSurface7_SetClipper(g->desktop, g->clipper));
    return DD_OK;
}
static HRESULT tiles_present(Tiles *g, POINT origin)
{
    if (g->exclusive) return IDirectDrawSurface7_Flip(g->desktop, NULL, DDFLIP_WAIT);
    RECT present = {origin.x, origin.y, origin.x + DEMO_X, origin.y + DEMO_Y};
    return IDirectDrawSurface7_Blt(g->desktop, &present, g->target, NULL, DDBLT_WAIT, NULL);
}
#endif

static HRESULT tiles_draw(Tiles *g, unsigned f)
{
    HRESULT hr;
    BOOL depth = g->zs != NULL;
    cubes(f * 3);
    TILE_DX(IDirect3DDevice7_Clear(g->dev, 0, NULL, D3DCLEAR_TARGET | (depth ? D3DCLEAR_ZBUFFER : 0),
                                   0xff090e20, 1, 0));
    TILE_DX(IDirect3DDevice7_BeginScene(g->dev));
    if (depth) {
        // Reverse order to exercise depth testing.
        for (unsigned k = 0; k < TRIS; ++k)
            for (unsigned v = 0; v < 3; ++v) {
                shape[k * 3 + v].z = (TRIS - k) * (1.f / 512);
                indices[k * 3 + v] = (TRIS - 1 - k) * 3 + v;
            }
    }
#if RS_XPDM_TEXTURE
    map_scene(g->width);
    Sample *buffer = mapped;
    DWORD type = D3DFVF_TLVERTEX;
#else
    TileVertex *buffer = shape;
    DWORD type = D3DFVF_XYZRHW | D3DFVF_DIFFUSE;
#endif
    if (depth) {
        hr = IDirect3DDevice7_DrawIndexedPrimitive(g->dev, D3DPT_TRIANGLELIST, type, buffer, count, indices,
                                                   count, 0);
    } else {
        // A large submission can arrive as a process-memory pointer.
        // Small ones normally arrive inside a system-memory surface.
        unsigned step_size = (f & 1) ? 6 : count;
        for (unsigned i = 0; i < count; i += step_size) {
            hr = IDirect3DDevice7_DrawPrimitive(g->dev, D3DPT_TRIANGLELIST, type, buffer + i, step_size, 0);
            if (FAILED(hr)) break;
        }
    }
    HRESULT end = IDirect3DDevice7_EndScene(g->dev);
    TILE_DX(hr);
    TILE_DX(end);
    return DD_OK;
}

static void tiles_destroy(Tiles *g)
{
    if (g->clipper) IDirectDrawClipper_Release(g->clipper);
    if (g->dev && g->image) IDirect3DDevice7_SetTexture(g->dev, 0, NULL);
    if (g->image) IDirectDrawSurface7_Release(g->image);
    if (g->dev) IDirect3DDevice7_Release(g->dev);
    if (g->zs) IDirectDrawSurface7_Release(g->zs);
    if (g->target) IDirectDrawSurface7_Release(g->target);
    if (g->desktop) IDirectDrawSurface7_Release(g->desktop);
    if (g->d3) IDirect3D7_Release(g->d3);
    if (g->exclusive) {
        IDirectDraw7_RestoreDisplayMode(g->dd);
        IDirectDraw7_SetCooperativeLevel(g->dd, g->exclusive, DDSCL_NORMAL);
    }
    if (g->dd) IDirectDraw7_Release(g->dd);
    *g = (Tiles){0};
}
#undef TILE_DX
