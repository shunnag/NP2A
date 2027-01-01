// Check all four X8/A8 pairs, including the alpha channel of an A8
// destination. The two middle columns and rows of a 2x linear stretch
// mix the quadrants at exactly 1/4 and 3/4. X8 padding has no meaning.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL xrgb_test;
enum { XRGB_READS = (4 + 2) * 3 };

static unsigned xrgb_weight(unsigned x, D3DTEXTUREFILTERTYPE filter)
{
    if (filter == D3DTEXF_LINEAR && (x == 7 || x == 8)) return x == 7 ? 1 : 3;
    return x < (filter == D3DTEXF_NONE ? 4u : 8u) ? 0 : 4;
}

static DWORD xrgb_color(unsigned u, unsigned v)
{
    return D3DCOLOR_ARGB(32 + 32*u + 16*v, 32 + 32*u, 48 + 32*v, 32 + 16*u + 32*v);
}

// A very wide or tall dynamic texture uses the separate texture limits.
static BOOL xrgb_texture(D3DFORMAT from, IDirect3DTexture9 **tex, IDirect3DSurface9 **level, RECT *crop)
{
    unsigned w = from == D3DFMT_X8R8G8B8 ? 4096 : 16;
    unsigned h = from == D3DFMT_X8R8G8B8 ? 16 : 4096;
    TRY("RGB texture", IDirect3DDevice9_CreateTexture(dev, w, h, 1, D3DUSAGE_DYNAMIC, from,
        D3DPOOL_DEFAULT, tex, NULL));
    D3DLOCKED_RECT lock;
    TRY("Write RGB", IDirect3DTexture9_LockRect(*tex, 0, &lock, NULL, D3DLOCK_DISCARD));
    BOOL ok = lock.pBits && lock.Pitch >= (int)(4*w) && (unsigned)lock.Pitch <= 0x7fffffffu/h &&
              !(lock.Pitch & 3);
    for (unsigned y = 0; ok && y < h; ++y) {
        DWORD *row = (DWORD *)((BYTE *)lock.pBits + y*lock.Pitch);
        for (unsigned x = 0; x < w; ++x) {
            unsigned u = x - (w-9), v = y - (h-9);
            row[x] = u < 8 && v < 8 ? xrgb_color(u & 4, v & 4) : 0x11ff00ff;
        }
    }
    TRY("Finish RGB", IDirect3DTexture9_UnlockRect(*tex, 0));
    if (!ok) return fail("RGB texture pitch");
    TRY("RGB surface", IDirect3DTexture9_GetSurfaceLevel(*tex, 0, level));
    *crop = (RECT){(LONG)w-9, (LONG)h-9, (LONG)w-1, (LONG)h-1};
    return TRUE;
}

static BOOL xrgb_pair(IDirect3D9 *api, D3DFORMAT from, D3DFORMAT to,
                      IDirect3DSurface9 *s[4], IDirect3DTexture9 **tex)
{
    TRY("Check conversion", IDirect3D9_CheckDeviceFormatConversion(api, 0, D3DDEVTYPE_HAL, from, to));
    TRY("Source RGB", IDirect3DDevice9_CreateRenderTarget(dev, 64, 64, from,
        D3DMULTISAMPLE_NONE, 0, FALSE, &s[0], NULL));
    TRY("Destination RGB", IDirect3DDevice9_CreateRenderTarget(dev, 64, 64, to,
        D3DMULTISAMPLE_NONE, 0, FALSE, &s[1], NULL));
    TRY("Staging RGB", IDirect3DDevice9_CreateOffscreenPlainSurface(dev, 64, 64, to,
        D3DPOOL_SYSTEMMEM, &s[2], NULL));
    IDirect3DSurface9 *src = s[0], *dst = s[1], *ram = s[2];
    RECT crop = {5, 7, 13, 15};
    TRY("Fill source border", IDirect3DDevice9_ColorFill(dev, src, NULL, 0x11ff00ff));
    for (LONG j = 0; j < 2; ++j) for (LONG i = 0; i < 2; ++i) {
        RECT part = {5 + i*4, 7 + j*4, 9 + i*4, 11 + j*4};
        TRY("Fill source tile", IDirect3DDevice9_ColorFill(dev, src, &part, xrgb_color(i*4, j*4)));
    }
    for (unsigned pass = 0; pass < (from == to ? 3u : 6u); ++pass) {
        if (pass == 3) {
            if (!xrgb_texture(from, tex, &s[3], &crop)) return FALSE;
            src = s[3];
        }
        unsigned mode = pass % 3;
        D3DTEXTUREFILTERTYPE filter = mode == 0 ? D3DTEXF_NONE : mode == 1 ? D3DTEXF_POINT : D3DTEXF_LINEAR;
        unsigned side = mode ? 16 : 8;
        RECT area = {13, 11, 13 + (LONG)side, 11 + (LONG)side};
        TRY("Fill destination", IDirect3DDevice9_ColorFill(dev, dst, NULL, 0x50607080));
        TRY("Stretch RGB", IDirect3DDevice9_StretchRect(dev, src, &crop, dst, &area, filter));
        TRY("Read RGB", IDirect3DDevice9_GetRenderTargetData(dev, dst, ram));
        D3DLOCKED_RECT lock;
        TRY("Lock RGB", IDirect3DSurface9_LockRect(ram, &lock, NULL, D3DLOCK_READONLY));
        BOOL ok = lock.pBits && lock.Pitch >= 256 && lock.Pitch <= 0x7fffffff / 64 && !(lock.Pitch & 3);
        DWORD mask = to == D3DFMT_A8R8G8B8 ? 0xffffffff : 0xffffff;
        for (unsigned y = 0; ok && y < 64; ++y) {
            const DWORD *row = (const DWORD *)((BYTE *)lock.pBits + y * lock.Pitch);
            for (unsigned x = 0; x < 64; ++x) {
                expected = 0x50607080;
                if (x - 13 < side && y - 11 < side) {
                    expected = xrgb_color(xrgb_weight(x - 13, filter), xrgb_weight(y - 11, filter));
                    if (from == D3DFMT_X8R8G8B8) expected |= 0xff000000;
                }
                expected &= mask;
                actual = row[x] & mask;
                if (actual != expected) {
                    bad_x = x;
                    bad_y = y;
                    ok = FALSE;
                    break;
                }
                ++samples;
            }
        }
        TRY("Unlock RGB", IDirect3DSurface9_UnlockRect(ram));
        if (!ok) return fail("Stretch RGB pixels");
    }
    return TRUE;
}

static BOOL xrgb_mode(IDirect3D9 *api)
{
    const D3DFORMAT fmt[] = {D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8};
    unsigned before = samples;
    for (unsigned i = 0; i < 2; ++i) for (unsigned j = 0; j < 2; ++j) {
        IDirect3DSurface9 *s[4] = {NULL};
        IDirect3DTexture9 *tex = NULL;
        BOOL ok = xrgb_pair(api, fmt[i], fmt[j], s, &tex);
        for (unsigned k = 0; k < 4; ++k) if (s[k]) IDirect3DSurface9_Release(s[k]);
        if (tex) IDirect3DTexture9_Release(tex);
        if (!ok) return FALSE;
    }
    return samples - before == XRGB_READS * 64 * 64 || fail("Incomplete RGB copies");
}
