/* Six managed texture formats, mip levels, indexed triangles and Z16.
 * Builds with LLVM-MinGW. Requires Direct3D 8 only when run.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <d3d8.h>

int _fltused;
typedef IDirect3D8 *(WINAPI *Create8)(UINT);
typedef struct {
    float x, y, z, rhw;
    DWORD color;
    float u, v;
} TL;
enum { IMAGES = 6 };
static const D3DFORMAT formats[] = {
    D3DFMT_R5G6B5, D3DFMT_X1R5G5B5, D3DFMT_A1R5G5B5,
    D3DFMT_A4R4G4B4, D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8
};
static const WORD indices[] = {0, 1, 2, 2, 1, 3};
static const DWORD colors[] = {0xf800, 0x07e0, 0x001f, 0xffe0, 0xf81f, 0x07ff};
static const char *operation;
static BOOL small;
static HWND window;
static IDirect3DDevice8 *dev;
static IDirect3DTexture8 *images[IMAGES];
static IDirect3DSurface8 *back;
static D3DPRESENT_PARAMETERS pp;
static unsigned tests, samples, expected, actual, width, height, bits;
static HRESULT hr;
#define TRY(name, expression) do { operation = name; hr = (expression); if (FAILED(hr)) return FALSE; } while (0)

static DWORD texel(unsigned image, unsigned level)
{
    unsigned rgb = colors[(image + level) % IMAGES];
    unsigned r = (rgb >> 11) & 1, g = (rgb >> 5) & 1, b = rgb & 1;
    switch (image) {
    case 0: return rgb;
    case 1:
    case 2: return 0x8000 | (0x7c00 * r) | (0x03e0 * g) | (31 * b);
    case 3: return 0xf000 | (0x0f00 * r) | (0x00f0 * g) | (15 * b);
    default: return 0xff000000 | (0xff0000 * r) | (0xff00 * g) | (255 * b);
    }
}

static BOOL textures(void)
{
    for (unsigned n = 0; n < IMAGES; n++) {
        TRY("CreateTexture", IDirect3DDevice8_CreateTexture(dev, 128, 128, 0, 0, formats[n],
                                                            D3DPOOL_MANAGED, images + n));
        for (unsigned level = 0, size = 128; size; level++, size >>= 1) {
            D3DLOCKED_RECT rect;
            TRY("Lock texture", IDirect3DTexture8_LockRect(images[n], level, &rect, NULL, 0));
            DWORD value = texel(n, level);
            for (unsigned y = 0; y < size; y++) {
                BYTE *row = (BYTE *)rect.pBits + y * rect.Pitch;
                if (n < 4) for (unsigned x = 0; x < size; x++) ((WORD *)row)[x] = (WORD)value;
                else for (unsigned x = 0; x < size; x++) ((DWORD *)row)[x] = value;
            }
            TRY("Unlock texture", IDirect3DTexture8_UnlockRect(images[n], level));
        }
    }
    return TRUE;
}

static unsigned left(unsigned n) { return width / 2 - 144 + n % 3 * 112; }
static unsigned top(unsigned n) { return height / 2 - 88 + n / 3 * 112; }

static BOOL tile(unsigned n, unsigned level, BOOL behind)
{
    TL v[4];
    for (unsigned j = 0; j < 4; j++) {
        TL *p = v + j;
        p->x = (int)(left(n) + (j & 1) * 64) - .5f;
        p->y = (int)(top(n) + (j >> 1) * 64) - .5f;
        p->z = behind ? .75f : .25f;
        p->rhw = 1;
        p->color = 0xffffffff;
        float scale = level == 0 ? .5f : level == 1 ? 1.f : 2.f;
        p->u = (j & 1) ? scale : 0;
        p->v = (j & 2) ? scale : 0;
    }
    TRY("SetTexture", IDirect3DDevice8_SetTexture(dev, 0, (IDirect3DBaseTexture8 *)images[(n + behind) % IMAGES]));
    TRY("Indexed draw", IDirect3DDevice8_DrawIndexedPrimitiveUP(dev, D3DPT_TRIANGLELIST, 0, 4, 2,
                                                               indices, D3DFMT_INDEX16, v, sizeof(TL)));
    return TRUE;
}

static BOOL pixels(unsigned level)
{
    D3DLOCKED_RECT rect;
    TRY("Lock back buffer", IDirect3DSurface8_LockRect(back, &rect, NULL, D3DLOCK_READONLY));
    for (unsigned n = 0; n < IMAGES; n++) {
        expected = colors[(n + level) % IMAGES];
        for (unsigned y = 0; y < 64; ++y) {
            const BYTE *row = (BYTE *)rect.pBits + (top(n) + y) * rect.Pitch;
            for (unsigned x = left(n); x < left(n) + 64; ++x) {
                if (bits == 16) actual = ((const WORD *)row)[x];
                else {
                    DWORD c = ((const DWORD *)row)[x];
                    actual = (c >> 8 & 0xf800) | (c >> 5 & 0x07e0) | (c >> 3 & 31);
                }
                if (actual != expected) {
                    IDirect3DSurface8_UnlockRect(back);
                    operation = "RGB565 comparison";
                    hr = E_FAIL;
                    return FALSE;
                }
                samples++;
            }
        }
    }
    TRY("Unlock back buffer", IDirect3DSurface8_UnlockRect(back));
    return TRUE;
}

static BOOL mode(IDirect3D8 *api)
{
    pp.BackBufferWidth = width;
    pp.BackBufferHeight = height;
    pp.BackBufferFormat = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
    pp.BackBufferCount = 1;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.hDeviceWindow = window;
    pp.Windowed = FALSE;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D16;
    pp.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
    TRY("CreateDevice", IDirect3D8_CreateDevice(api, 0, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING,
                                               &pp, &dev));
    if (!textures()) return FALSE;
    TRY("FVF", IDirect3DDevice8_SetVertexShader(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1));
    TRY("Lighting", IDirect3DDevice8_SetRenderState(dev, D3DRS_LIGHTING, FALSE));
    TRY("Cull", IDirect3DDevice8_SetRenderState(dev, D3DRS_CULLMODE, D3DCULL_NONE));
    TRY("Z test", IDirect3DDevice8_SetRenderState(dev, D3DRS_ZENABLE, TRUE));
    TRY("Mip selection", IDirect3DDevice8_SetTextureStageState(dev, 0, D3DTSS_MIPFILTER, D3DTEXF_POINT));
    for (unsigned level = 0; level < 3; level++) {
        TRY("Clear", IDirect3DDevice8_Clear(dev, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff182034, 1, 0));
        TRY("BeginScene", IDirect3DDevice8_BeginScene(dev));
        BOOL ok = TRUE;
        for (unsigned n = 0; n < IMAGES && ok; n++)
            ok = tile(n, level, FALSE) && tile(n, level, TRUE);
        HRESULT end = IDirect3DDevice8_EndScene(dev);
        if (!ok) return FALSE;
        TRY("EndScene", end);
        TRY("GetBackBuffer", IDirect3DDevice8_GetBackBuffer(dev, 0, D3DBACKBUFFER_TYPE_MONO, &back));
        if (!pixels(level)) return FALSE;
        IDirect3DSurface8_Release(back);
        back = NULL;
        TRY("Present", IDirect3DDevice8_Present(dev, NULL, NULL, NULL, NULL));
        tests++;
        Sleep(160);
    }
    return TRUE;
}

static void release(void)
{
    if (back) IDirect3DSurface8_Release(back);
    for (unsigned i = 0; i < IMAGES; i++) {
        if (images[i]) IDirect3DTexture8_Release(images[i]);
        images[i] = NULL;
    }
    if (dev) IDirect3DDevice8_Release(dev);
    dev = NULL;
}

static BOOL test(IDirect3D8 *api)
{
    static const unsigned modes[] = {640, 800, 1024};
    window = CreateWindowExA(0, "STATIC", "RS D3D8", WS_POPUP | WS_VISIBLE, 0, 0, 1024, 768,
                             NULL, NULL, NULL, NULL);
    if (!window) return FALSE;
    ShowWindow(window, SW_SHOWNORMAL);
    UpdateWindow(window);
    for (unsigned i = 0; i < (small ? 2u : 3u); ++i) {
        width = modes[i];
        height = width * 3 / 4;
        for (bits = 16; bits <= 32; bits += 16) {
            BOOL ok = mode(api);
            release();
            if (!ok) return FALSE;
        }
    }
    return TRUE;
}

void start(void)
{
    static char path[MAX_PATH + 16], info[256];
    UINT len = GetSystemDirectoryA(path, MAX_PATH);
    if (!len || len >= MAX_PATH) ExitProcess(2);
    lstrcatA(path, "\\d3d8.dll");
    HMODULE mod = LoadLibraryA(path);
    Create8 create = mod ? (Create8)(void *)GetProcAddress(mod, "Direct3DCreate8") : NULL;
    IDirect3D8 *api = create ? create(D3D_SDK_VERSION) : NULL;
    operation = api ? "Window" : "Direct3D 8 runtime";
    hr = E_FAIL;
    const char *args = GetCommandLineA();
    unsigned lenArgs = (unsigned)lstrlenA(args);
    small = lenArgs >= 5 && !lstrcmpiA(args + lenArgs - 5, " /800");
    BOOL ok = api && test(api);
    if (api) IDirect3D8_Release(api);
    if (window) DestroyWindow(window);
    if (mod) FreeLibrary(mod);
    if (ok) wsprintfA(info, "Direct3D 8 HAL - %u frames, %u matching pixels\r\n"
                      "640 x 480, 800 x 600%s / 16 and 32 bit\r\n"
                      "6 formats, 3 mip levels, D16", tests, samples, small ? "" : ", 1024 x 768");
    else wsprintfA(info, "%s failed (%08lx)\r\n%u x %u / %u bit, %u frames, %u pixels\r\n"
                   "Expected %04x, got %04x", operation, hr, width, height, bits, tests, samples, expected, actual);
    MessageBoxA(NULL, info, "NP2A-RS Direct3D 8", MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
    ExitProcess(ok ? 0 : 1);
}
