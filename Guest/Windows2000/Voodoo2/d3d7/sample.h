/* Independent Direct3D 7 texture client. Use the public surface and
 * transformed-vertex interfaces only. No knowledge of RS3D IOCTLs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once

typedef struct {
    float x, y, z, rhw;
    DWORD diffuse, specular;
    float u, v;
} Sample;
_Static_assert(sizeof(Sample) == 32, "TL vertex");
static Sample mapped[TRIS * 3];

static HRESULT CALLBACK sample_format(DDPIXELFORMAT *p, void *result)
{
    if (p->dwFlags != DDPF_RGB || p->dwRGBBitCount != 16 || p->dwRBitMask != 0xf800 ||
        p->dwGBitMask != 0x7e0 || p->dwBBitMask != 31 || p->dwRGBAlphaBitMask)
        return D3DENUMRET_OK;
    *(DDPIXELFORMAT *)result = *p;
    return D3DENUMRET_CANCEL;
}

// Each column carries the left, right and top of one luminous tile.
// Vary the reciprocal W along the sides to exercise perspective setup.
static unsigned texel(int x, int y)
{
    static const unsigned hue[] = {0x42eaca, 0x46a4ff, 0xffbe45, 0xff6798};
    unsigned c = hue[x >> 6];
    int face = y >> 6, u = x & 63, v = y & 63;
    int a = u < 32 ? u : 63 - u, b = v < 32 ? v : 63 - v;
    int edge = a < b ? a : b;
    if (face == 2) {
        if (edge < 4)
            c = blend(c, 0xebffff, 197);
        else if (edge < 7)
            c = blend(c, 0x11194a, 55);
        else
            c = blend(c, 0xf0ffff, 8 + 2 * b);
        if (edge >= 18 && edge < 21) c = blend(c, 0xf2ffff, 145);
    } else {
        c = blend(c, 0x090f32, (face ? 97 : 60) + 2 * v);
        if (v % 12 < 2 || a < 2) c = blend(c, 0x070c30, 123);
        if (v % 12 == 3 && a > 5) c = blend(c, 0xd2fffa, 24);
    }
    return ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31);
}

static HRESULT paint(IDirectDrawSurface7 *texture, unsigned rotate)
{
    DDSURFACEDESC2 d = {0};
    d.dwSize = sizeof d;
    HRESULT hr = IDirectDrawSurface7_Lock(texture, NULL, &d, DDLOCK_WAIT | DDLOCK_WRITEONLY, NULL);
    if (FAILED(hr)) return hr;
    if (d.dwWidth != 256 || d.dwHeight != 256 || d.lPitch < 512 || !d.lpSurface) {
        IDirectDrawSurface7_Unlock(texture, NULL);
        return DDERR_INVALIDPIXELFORMAT;
    }
    for (unsigned y = 0; y < 256; y++) {
        WORD *line = (WORD *)((BYTE *)d.lpSurface + y * d.lPitch);
        for (unsigned x = 0; x < 256; x++) line[x] = (WORD)texel((x + 64 * rotate) & 255, y);
    }
    return IDirectDrawSurface7_Unlock(texture, NULL);
}

static void map_scene(DWORD width)
{
    // Reproject geometry rather than stretching the completed surface.
    // Derive the texture and depth in the same coordinates in every mode.
    float scale = (float)width / DEMO_X;
    static const int corners[] = {0, 1, 3, 0, 3, 2};
    for (unsigned i = 0; i < count; ++i) {
        unsigned face = (i / 6) % 3, corner = corners[i % 6], base = i / 18 * 18;
        float height = shape[base + 2].y - shape[base + 1].y;
        unsigned material = height > 92 ? 3 : height > 70 ? 2 : height > 43 ? 0 : 1;
        float u = (material * 64 + 1 + (corner & 1) * 61) * (.00390625f);
        float v = (face * 64 + 1 + (corner >> 1) * 61) * (.00390625f);
        float rw = face == 2 ? 1.f : (corner & 2 ? .75f : .625f);
        mapped[i] = (Sample){shape[i].x * scale, shape[i].y * scale, shape[i].z, rw, shape[i].color, 0, u, v};
    }
}
