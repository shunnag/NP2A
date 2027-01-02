/* Compare transformed texture interpolation on the system Direct3D 7 RGB
 * device and a HAL device. All inputs and test surfaces are local.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#define DIRECTDRAW_VERSION 0x0700
#define DIRECT3D_VERSION 0x0700
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>
int _fltused;

typedef struct {
    float x, y, z, rw;
    DWORD color;
    float u, v;
} Point;
static IDirectDraw7 *dd;
static IDirect3D7 *d3;
static IDirectDrawSurface7 *target, *tex;
static IDirect3DDevice7 *dev;
static DWORD reference[4096];
static unsigned mismatch, other, coverage;
static unsigned phase;
static char report[1200];

#define OK(k, fn)                                                                                          \
    do {                                                                                                   \
        phase = (k);                                                                                       \
        HRESULT status = (fn);                                                                             \
        if (FAILED(status)) return status;                                                                 \
    } while (0)
static HRESULT open_context(BOOL hal)
{
    DWORD pool = hal ? DDSCAPS_VIDEOMEMORY : DDSCAPS_SYSTEMMEMORY;
    OK(1, DirectDrawCreateEx(NULL, (void **)&dd, &IID_IDirectDraw7, NULL));
    OK(2, IDirectDraw7_SetCooperativeLevel(dd, NULL, DDSCL_NORMAL));
    OK(3, IDirectDraw7_QueryInterface(dd, &IID_IDirect3D7, (void **)&d3));
    DDSURFACEDESC2 d = {0};
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    d.dwWidth = d.dwHeight = 64;
    d.ddsCaps.dwCaps = DDSCAPS_3DDEVICE | DDSCAPS_OFFSCREENPLAIN | pool;
    OK(4, IDirectDraw7_CreateSurface(dd, &d, &target, NULL));
    OK(5,
       IDirect3D7_CreateDevice(d3, hal ? &IID_IDirect3DHALDevice : &IID_IDirect3DRGBDevice, target, &dev));
    D3DVIEWPORT7 vp = {0, 0, 64, 64, 0, 1};
    OK(6, IDirect3DDevice7_SetViewport(dev, &vp));
    d = (DDSURFACEDESC2){0};
    d.dwSize = sizeof d;
    d.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    d.dwWidth = d.dwHeight = 8;
    d.ddsCaps.dwCaps = DDSCAPS_TEXTURE | pool;
    d.ddpfPixelFormat.dwSize = sizeof(DDPIXELFORMAT);
    d.ddpfPixelFormat.dwFlags = DDPF_RGB;
    d.ddpfPixelFormat.dwRGBBitCount = 16;
    d.ddpfPixelFormat.dwRBitMask = 0xf800;
    d.ddpfPixelFormat.dwGBitMask = 0x07e0;
    d.ddpfPixelFormat.dwBBitMask = 0x001f;
    OK(7, IDirectDraw7_CreateSurface(dd, &d, &tex, NULL));
    DDSURFACEDESC2 m = {0};
    m.dwSize = sizeof m;
    OK(8, IDirectDrawSurface7_Lock(tex, NULL, &m, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL));
    if (!m.lpSurface || m.lPitch < 16 || m.dwWidth != 8 || m.dwHeight != 8 ||
        m.ddpfPixelFormat.dwRGBBitCount != 16 || m.ddpfPixelFormat.dwRBitMask != 0xf800 ||
        m.ddpfPixelFormat.dwGBitMask != 0x07e0 || m.ddpfPixelFormat.dwBBitMask != 0x001f) {
        IDirectDrawSurface7_Unlock(tex, NULL);
        return E_UNEXPECTED;
    }
    for (unsigned y = 0; y < 8; y++) {
        WORD *row = (WORD *)((BYTE *)m.lpSurface + y * m.lPitch);
        for (unsigned x = 0; x < 8; x++)
            row[x] = (WORD)(0x001f | x << 13 | y << 8);
    }
    OK(9, IDirectDrawSurface7_Unlock(tex, NULL));
    OK(10, IDirect3DDevice7_SetTexture(dev, 0, tex));
    OK(11, IDirect3DDevice7_SetRenderState(dev, D3DRENDERSTATE_ZENABLE, 0));
    OK(12, IDirect3DDevice7_SetRenderState(dev, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE));
    OK(13, IDirect3DDevice7_SetRenderState(dev, D3DRENDERSTATE_LIGHTING, FALSE));
    OK(14, IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1));
    OK(15, IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE));
    OK(16, IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_MINFILTER, D3DTFN_POINT));
    OK(17, IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_MAGFILTER, D3DTFG_POINT));
    OK(18, IDirect3DDevice7_SetTextureStageState(dev, 0, D3DTSS_ADDRESS, D3DTADDRESS_CLAMP));
    return DD_OK;
}

// Red encodes U, green encodes V. A blue component distinguishes
// every texel from the red background. Compare within a device so
// different 565-to-888 expansion rules cannot affect the result.
static HRESULT measure(unsigned varying_w, unsigned mask, unsigned corners)
{
    Point pts[] = {{0, 0, .5f, 1, 0xffffffffu, .25f, .375f},
                   {64, 0, .5f, varying_w ? .25f : 1, 0xffffffffu, 1, .375f},
                   {0, 64, .5f, varying_w ? .5f : 1, 0xffffffffu, .25f, 1}};
    for (unsigned j = 0; j < 3; j++) {
        if (corners && !(corners & (1u << j))) continue;
        float value = corners ? __builtin_nanf("") : 0;
        if (mask & 1) pts[j].u = value;
        if (mask & 2) pts[j].v = value;
    }
    WORD ix[] = {0, 1, 2};
    OK(22, IDirect3DDevice7_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xffcc0000, 1, 0));
    OK(23, IDirect3DDevice7_BeginScene(dev));
    HRESULT hr = IDirect3DDevice7_DrawIndexedPrimitive(
        dev, D3DPT_TRIANGLELIST, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1, pts, 3, ix, 3, 0);
    HRESULT e = IDirect3DDevice7_EndScene(dev);
    OK(24, hr);
    OK(25, e);
    DDSURFACEDESC2 m = {0};
    m.dwSize = sizeof m;
    OK(26, IDirectDrawSurface7_Lock(target, NULL, &m, DDLOCK_WAIT | DDLOCK_READONLY, NULL));
    if (!m.lpSurface || m.lPitch < 256 || m.ddpfPixelFormat.dwRGBBitCount != 32 || m.dwWidth != 64 ||
        m.dwHeight != 64 || m.ddpfPixelFormat.dwRBitMask != 0xff0000 ||
        m.ddpfPixelFormat.dwGBitMask != 0x00ff00 || m.ddpfPixelFormat.dwBBitMask != 0x0000ff) {
        IDirectDrawSurface7_Unlock(target, NULL);
        return E_UNEXPECTED;
    }
    unsigned area = 0;
    DWORD pattern = 0, common = 0xffffff;
    DWORD lanes = ((mask & 1) ? 0xff0000 : 0) | ((mask & 2) ? 0xff00 : 0);
    for (unsigned y = 0; y < 64; y++) {
        const DWORD *row = (const DWORD *)((const BYTE *)m.lpSurface + y * m.lPitch);
        for (unsigned x = 0; x < 64; x++) {
            unsigned k = y * 64 + x;
            DWORD col = row[x] & 0xffffff;
            if (!corners) reference[k] = col;
            if (col != 0xcc0000) {
                area++;
                pattern |= col;
                common &= col;
            }
            DWORD delta = col ^ reference[k];
            if ((reference[k] == 0xcc0000) != (col == 0xcc0000))
                coverage++;
            else {
                mismatch += !!(delta & lanes);
                other += !!(delta & ~lanes);
            }
        }
    }
    OK(27, IDirectDrawSurface7_Unlock(target, NULL));
    // A missing control, a blank texture or a uniform zero fallback
    // cannot pass just because the two readbacks happen to agree.
    phase = 28;
    // The NT5 RGB rasterizer zero-fills low bits (31 -> 248).
    // A HAL may instead replicate high bits (31 -> 255). Require
    // one consistent expansion across every pixel of the face.
    unsigned blue = pattern & 255;
    if (area != 2080 || (common & 255) != blue || (blue != 248 && blue != 255)) return E_FAIL;
    if (!corners && ((pattern & lanes) || (mask != 3 && !((pattern ^ common) & 0xffff00)))) return E_FAIL;
    return DD_OK;
}

static void release_case(void)
{
    if (dev) IDirect3DDevice7_Release(dev);
    if (tex) IDirectDrawSurface7_Release(tex);
    if (target) IDirectDrawSurface7_Release(target);
    if (d3) IDirect3D7_Release(d3);
    if (dd) IDirectDraw7_Release(dd);
    dev = NULL;
    tex = target = NULL;
    d3 = NULL;
    dd = NULL;
}

void start(void)
{
    char *p = report;
    BOOL failed = FALSE;
    static const unsigned corners[] = {0, 1, 2, 4, 7};
    p += wsprintfA(p, "64 x 64, RGB565. Differences in coverage / selected axis / other channels\n");
    for (unsigned hal = 0; hal < 2; hal++) {
        HRESULT hr = open_context(hal);
        for (unsigned w = 0; w < 2 && SUCCEEDED(hr); w++) {
            for (unsigned mask = 1; mask <= 3 && SUCCEEDED(hr); mask++) {
                coverage = mismatch = other = 0;
                for (unsigned i = 0; i < 5 && SUCCEEDED(hr); i++)
                    hr = measure(w, mask, corners[i]);
                if (FAILED(hr)) break;
                p += wsprintfA(p, "%s  %s  %s       %u / %u / %u\n", hal ? "HAL" : "RGB",
                               w ? "perspective" : "affine",
                               mask == 1   ? "U"
                               : mask == 2 ? "V"
                                           : "UV",
                               coverage, mismatch, other);
                failed |= !!(coverage || mismatch);
            }
        }
        release_case();
        if (FAILED(hr)) {
            p += wsprintfA(p, "%s  step %u, %08lX\n", hal ? "HAL" : "RGB", phase, (DWORD)hr);
            failed = TRUE;
        }
    }
    // The unaffected axis is reported separately. The RGB device can
    // differ by a texel at a point-sampling boundary on that axis.
    MessageBoxA(NULL, report, failed ? "UV7: check failed" : "UV7: coverage and selected axes OK", MB_OK);
    ExitProcess(failed ? 1 : 0);
}
