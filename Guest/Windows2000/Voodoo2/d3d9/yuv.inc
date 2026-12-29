// Packed 4:2:2 video surfaces in the default pool. Check the converted
// RGB values independently of the host's fixed-point conversion code.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned yuv_rgb(unsigned x, unsigned y)
{
    static const unsigned rgb[4][2] = {
        {0x000000, 0xffffff}, {0xff0000, 0xff4a4a},
        {0x00ff01, 0x008600}, {0x0000ff, 0xc5c5ff}
    };
    return rgb[(x/2 + 3*y) & 3][x & 1];
}

static unsigned yuv_color(unsigned x, unsigned y)
{
    // Average four converted, saturated texels for the 2:1 reduction.
    static const unsigned small[] = {0x7171bf, 0xbf5252, 0x807413, 0x319380};
    if (x >= SIDE - 4 && y < 4) return small[(x + 2*y) & 3];
    static const BYTE grey[] = {0, 0, 32, 96, 159, 223, 255, 255};
    if (x < 8 && y < 8) return 0x010101u * grey[x];
    if (x >= SIDE - 8 && y >= SIDE - 8) {
        x -= SIDE - 8;
        y -= SIDE - 8;
    } else {
        x /= SIDE / 8;
        y /= SIDE / 8;
    }
    return yuv_rgb(x, y);
}

static void write_pair(BYTE *p, unsigned index, BOOL uyvy)
{
    static const BYTE yuy2[4][4] = {
        {16, 128, 235, 128}, {81, 90, 145, 240},
        {145, 54, 41, 34}, {41, 240, 210, 110}
    };
    for (unsigned i = 0; i < 4; ++i) p[i] = yuy2[index][i ^ (unsigned)uyvy];
}

static BOOL yuv_argb(const RECT *crop)
{
    TRY("Create YUV target", IDirect3DDevice9_CreateRenderTarget(dev, 64, 64,
        D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, NULL));
    TRY("Create YUV readback", IDirect3DDevice9_CreateOffscreenPlainSurface(dev, 64, 64,
        D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &readback, NULL));
    TRY("Clear YUV target", IDirect3DDevice9_ColorFill(dev, target, NULL, 0x00345678));
    TRY("YUV to ARGB", IDirect3DDevice9_StretchRect(dev, plain, crop, target, NULL, D3DTEXF_POINT));
    TRY("Read YUV target", IDirect3DDevice9_GetRenderTargetData(dev, target, readback));
    D3DLOCKED_RECT r;
    TRY("Lock YUV target", IDirect3DSurface9_LockRect(readback, &r, NULL, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= 256 && !(r.Pitch & 3) && r.Pitch <= 0x7fffffff / 64;
    for (unsigned y = 0; y < 64 && ok; ++y) {
        const DWORD *row = (const DWORD *)((const BYTE *)r.pBits + y*r.Pitch);
        for (unsigned x = 0; x < 64; ++x) {
            expected = 0xff000000 | yuv_rgb(x/8, y/8);
            actual = row[x];
            if (expected != actual) {
                bad_x = x;
                bad_y = y;
                ok = FALSE;
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock YUV target", IDirect3DSurface9_UnlockRect(readback));
    return ok || fail("YUV alpha readback");
}

static BOOL yuv_pass(BOOL uyvy)
{
    TRY("Create YUV", IDirect3DDevice9_CreateOffscreenPlainSurface(dev, 14, 11,
        uyvy ? D3DFMT_UYVY : D3DFMT_YUY2, D3DPOOL_DEFAULT, &plain, NULL));
    D3DLOCKED_RECT r;
    TRY("Lock YUV", IDirect3DSurface9_LockRect(plain, &r, NULL, 0));
    BOOL ok = r.pBits && r.Pitch >= 28 && r.Pitch <= 0x7fffffff / 11;
    if (ok) for (unsigned y = 0; y < 11; ++y) {
        BYTE *row = (BYTE *)r.pBits + y * r.Pitch;
        for (unsigned i = 0; i < 7; ++i)
            write_pair(row + 4*i, (i == 1 && y == 1) ? 2 : (i + 3*y) & 3, uyvy);
    }
    TRY("Unlock YUV", IDirect3DSurface9_UnlockRect(plain));
    if (!ok) return fail("YUV pitch");

    // Repair one black/white pair with a nonzero origin in both axes.
    const RECT pair = {2, 1, 4, 2};
    TRY("Lock YUV pair", IDirect3DSurface9_LockRect(plain, &r, &pair, 0));
    ok = r.pBits && r.Pitch >= 28;
    if (ok) write_pair(r.pBits, 0, uyvy);
    TRY("Unlock YUV pair", IDirect3DSurface9_UnlockRect(plain));
    if (!ok) return fail("YUV pair pitch");

    TRY("Get YUV buffer", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back));
    TRY("Clear YUV buffer", IDirect3DDevice9_ColorFill(dev, back, NULL, 0xff203040));
    LONG x = (width - SIDE) / 2, y = (height - SIDE) / 2;
    const RECT crop = {2, 1, 10, 9}, out = {x, y, x + SIDE, y + SIDE}, strip = {x, y, x+8, y+8};
    const RECT copy = {out.right-8, out.bottom-8, out.right, out.bottom};
    const RECT small = {out.right-4, out.top, out.right, out.top+4};
    TRY("Point YUV", IDirect3DDevice9_StretchRect(dev, plain, &crop, back, &out, D3DTEXF_POINT));
    TRY("Linear YUV", IDirect3DDevice9_StretchRect(dev, plain, &pair, back, &strip, D3DTEXF_LINEAR));
    TRY("Unscaled YUV", IDirect3DDevice9_StretchRect(dev, plain, &crop, back, &copy, D3DTEXF_NONE));
    TRY("Reduce YUV", IDirect3DDevice9_StretchRect(dev, plain, &crop, back, &small, D3DTEXF_LINEAR));
    IDirect3DSurface9_Release(back);
    back = NULL;
    return bits != 32 || yuv_argb(&crop);
}
