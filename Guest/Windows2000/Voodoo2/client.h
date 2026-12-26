/* Minimal Win32 client for RS3D. No vendor DLLs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RS3D_CLIENT_H
#define RS3D_CLIENT_H
#include <windows.h>
#include <setupapi.h>
#include <winioctl.h>
#include "rs3d.h"

typedef struct {
    HANDLE board[2];
    unsigned count;
} RS3D;

static BOOL rs3d_call(HANDLE h, DWORD code, const void *p, DWORD in, void *result, DWORD out)
{
    DWORD bytes = 0;
    return DeviceIoControl(h, code, (void *)p, in, result, out, &bytes, NULL) && bytes == out;
}

static void rs3d_close(RS3D *d)
{
    // Release the secondary first to disconnect snooping.
    for (int i = 1; i >= 0; --i) if (d->board[i]) {
        rs3d_call(d->board[i], RS3D_LEAVE, NULL, 0, NULL, 0);
        CloseHandle(d->board[i]);
        d->board[i] = NULL;
    }
    d->count = 0;
}

static BOOL rs3d_open(RS3D *d)
{
    HDEVINFO set = SetupDiGetClassDevsA(&rs3dInterface, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) return FALSE;
    BOOL ok = FALSE;
    SP_DEVICE_INTERFACE_DATA info;
    info.cbSize = sizeof info;
    for (unsigned j = 0; j < 2; ++j) {
        DWORD buffer[256];
        PSP_DEVICE_INTERFACE_DETAIL_DATA_A detail = (void *)buffer;
        detail->cbSize = sizeof *detail;
        if (!SetupDiEnumDeviceInterfaces(set, NULL, &rs3dInterface, j, &info) ||
            !SetupDiGetDeviceInterfaceDetailA(set, &info, detail, sizeof buffer, NULL, NULL)) break;
        HANDLE h = CreateFileA(detail->DevicePath, GENERIC_READ | GENERIC_WRITE, 0,
                               NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) break;
        RS3DInfo slot;
        if (!rs3d_call(h, RS3D_INFO, NULL, 0, &slot, sizeof slot) ||
            slot.count > 2 || slot.role >= slot.count || d->board[slot.role] ||
            (j && d->count != slot.count)) {
            CloseHandle(h);
            break;
        }
        d->board[slot.role] = h;
        d->count = slot.count;
        if (j + 1 == d->count) { ok = TRUE; break; }
    }
    SetupDiDestroyDeviceInfoList(set);
    if (!ok) rs3d_close(d);
    return ok;
}

static BOOL rs3d_mode(RS3D *d, ULONG width, ULONG height)
{
    RS3DMode m = {width, height};
    for (unsigned i = 0; i < d->count; ++i)
        if (!rs3d_call(d->board[i], RS3D_MODE, &m, sizeof m, NULL, 0)) return FALSE;
    return d->count != 0;
}

static BOOL rs3d_wait(RS3D *d)
{
    DWORD start = GetTickCount();
    do {
        DWORD done;
        if (!rs3d_call(d->board[0], RS3D_READY, NULL, 0, &done, sizeof done)) return FALSE;
        if (done) return TRUE;
        Sleep(1);
    } while (GetTickCount() - start < 2000);
    return FALSE;
}

static inline BOOL rs3d_draw(RS3D *d, const RS3DScene *scene)
{
    return scene->triangles <= RS3D_MAX_TRIANGLES &&
        rs3d_call(d->board[0], RS3D_DRAW, scene, RS3D_BYTES(scene->triangles), NULL, 0) && rs3d_wait(d);
}

static inline BOOL rs3d_texture(RS3D *d, const RS3DTexture *image)
{
    return rs3d_call(d->board[0], RS3D_TEXTURE, image, sizeof *image, NULL, 0);
}

static inline BOOL rs3d_texdraw(RS3D *d, const RS3DTexScene *scene)
{
    return scene->triangles <= RS3D_MAX_TRIANGLES &&
        rs3d_call(d->board[0], RS3D_TEXDRAW, scene, RS3D_TEX_BYTES(scene->triangles), NULL, 0) && rs3d_wait(d);
}

static inline RS3DTexVertex rs3d_texvertex(float x, float y, float z, float rw, float u, float v)
{
    union { float f; ULONG bits; } a = {x}, b = {y}, c = {z * 65535.f},
        d = {rw}, e = {u * rw}, f = {v * rw};
    return (RS3DTexVertex){a.bits, b.bits, c.bits, d.bits, e.bits, f.bits};
}

static inline BOOL rs3d_pixel(RS3D *d, unsigned x, unsigned y, ULONG *pixel)
{
    RS3DPoint p = {x, y};
    return rs3d_call(d->board[0], RS3D_PIXEL, &p, sizeof p, pixel, sizeof *pixel);
}

// Pack transformed screen-space vertices, including the normalised depth
// and diffuse ARGB fields used by Direct3D 7 D3DTLVERTEX.
static inline RS3DVertex rs3d_vertex(float x, float y, float z, DWORD argb)
{
    union { float f; ULONG bits; } a = {x}, b = {y}, c = {z * 65535.f};
    return (RS3DVertex){a.bits, b.bits, argb, c.bits};
}

#endif
