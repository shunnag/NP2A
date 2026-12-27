/* Full-screen checks shared by the Direct3D 8 and 9 HAL tools.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <initguid.h>
#include <ddraw.h>

static BOOL scanout;
static const DWORD intervals[] = {
    D3DPRESENT_INTERVAL_IMMEDIATE, D3DPRESENT_INTERVAL_DEFAULT, D3DPRESENT_INTERVAL_ONE,
    D3DPRESENT_INTERVAL_TWO, D3DPRESENT_INTERVAL_THREE, D3DPRESENT_INTERVAL_FOUR
};

static BOOL scan_failure(const char *step)
{
    operation = step;
    hr = E_FAIL;
    return FALSE;
}

static BOOL check_blank(IDirectDraw7 *dd)
{
    DDCAPS caps = {.dwSize = sizeof caps};
    TRY("DirectDraw cooperation", IDirectDraw7_SetCooperativeLevel(dd, window, DDSCL_NORMAL));
    TRY("DirectDraw caps", IDirectDraw7_GetCaps(dd, &caps, NULL));
    DWORD flips = DDCAPS2_FLIPNOVSYNC | DDCAPS2_FLIPINTERVAL;
    if (!(caps.dwCaps & DDCAPS_READSCANLINE) || (caps.dwCaps2 & flips) != flips)
        return scan_failure("DirectDraw scanout caps");

    // A scheduler interruption can separate two API calls. Sample both
    // phases repeatedly and include a second BEGIN while already blank.
    unsigned blank = 0, visible = 0, during = 0;
    DWORD start = GetTickCount();
    for (unsigned i = 0; i < 12; ++i) {
        DWORD line;
        BOOL vb;
        TRY("Begin blank", IDirectDraw7_WaitForVerticalBlank(dd, DDWAITVB_BLOCKBEGIN, NULL));
        TRY("Blank status", IDirectDraw7_GetVerticalBlankStatus(dd, &vb));
        blank += !!vb;
        hr = IDirectDraw7_GetScanLine(dd, &line);
        if (hr == DDERR_VERTICALBLANKINPROGRESS) ++during;
        else if (hr != DD_OK) return scan_failure("Scan line during blank");
        if (!(i & 1)) continue;
        TRY("End blank", IDirectDraw7_WaitForVerticalBlank(dd, DDWAITVB_BLOCKEND, NULL));
        TRY("Visible status", IDirectDraw7_GetVerticalBlankStatus(dd, &vb));
        hr = IDirectDraw7_GetScanLine(dd, &line);
        if (hr == DD_OK && !vb) ++visible;
        else if (hr != DD_OK && hr != DDERR_VERTICALBLANKINPROGRESS) return scan_failure("Visible line");
    }
    DWORD elapsed = GetTickCount() - start;
    return (blank && during && visible && elapsed >= 160 && elapsed <= 280) ||
           scan_failure("Vertical blank phase or period");
}

static BOOL directdraw_scan(void)
{
    typedef HRESULT (WINAPI *CreateDD)(GUID *, void **, REFIID, IUnknown *);
    char path[MAX_PATH + 16];
    UINT len = GetSystemDirectoryA(path, MAX_PATH);
    if (!len || len >= MAX_PATH) return scan_failure("DirectDraw system path");
    lstrcatA(path, "\\ddraw.dll");
    HMODULE mod = LoadLibraryA(path);
    if (!mod) return scan_failure("DirectDraw runtime");
    CreateDD create = (CreateDD)(void *)GetProcAddress(mod, "DirectDrawCreateEx");
    IDirectDraw7 *dd = NULL;
    operation = "DirectDraw 7";
    hr = create ? create(NULL, (void **)&dd, &IID_IDirectDraw7, NULL) : E_FAIL;
    BOOL ok = SUCCEEDED(hr) && dd && check_blank(dd);
    if (dd) IDirectDraw7_Release(dd);
    FreeLibrary(mod);
    return ok;
}

static unsigned scan_mode(void)
{
    return (width == 640 ? 0u : width == 800 ? 2u : 4u) + (bits == 32);
}

static BOOL check_scanout(void)
{
#if DIRECT3D_VERSION >= 0x0900
    D3DCAPS9 caps;
#else
    D3DCAPS8 caps;
#endif
    TRY("Device caps", dev->lpVtbl->GetDeviceCaps(dev, &caps));
    DWORD flags = D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_ONE |
                  D3DPRESENT_INTERVAL_TWO | D3DPRESENT_INTERVAL_THREE | D3DPRESENT_INTERVAL_FOUR;
    if (!(caps.Caps & D3DCAPS_READ_SCANLINE) || (caps.PresentationIntervals & flags) != flags)
        return scan_failure("Direct3D scanout caps");

    BOOL top = FALSE, bottom = FALSE, blank = FALSE;
    DWORD start = GetTickCount();
    for (unsigned i = 0; i < 100000 && !(top && bottom && blank); ++i) {
        D3DRASTER_STATUS status;
#if DIRECT3D_VERSION >= 0x0900
        TRY("GetRasterStatus", IDirect3DDevice9_GetRasterStatus(dev, 0, &status));
#else
        TRY("GetRasterStatus", IDirect3DDevice8_GetRasterStatus(dev, &status));
#endif
        if (status.InVBlank) blank = TRUE;
        else if (status.ScanLine >= height) return scan_failure("Visible scan line range");
        else if (status.ScanLine < height / 2) top = TRUE;
        else bottom = TRUE;
        if (!(i & 255) && GetTickCount() - start > 100) break;
    }
    if (!top || !bottom || !blank) return scan_failure("Raster progress");

    // Prime the flip chain, then time 12 complete intervals in guest
    // milliseconds. Clear only, so the triangle counters remain exact.
    for (unsigned i = 0; i <= 12; ++i) {
        TRY("Scanout clear", dev->lpVtbl->Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xff203040 + i, 1.f, 0));
        TRY("Scanout present", dev->lpVtbl->Present(dev, NULL, NULL, NULL, NULL));
        if (!i) start = GetTickCount();
    }
    DWORD elapsed = GetTickCount() - start;
    unsigned mode = scan_mode();
    DWORD want = (mode > 1 ? mode - 1 : mode) * 200;
    return (elapsed + 60 >= want && elapsed <= want + 80) || scan_failure("Presentation interval");
}
