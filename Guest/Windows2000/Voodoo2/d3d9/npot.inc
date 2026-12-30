// Arbitrary-size managed images. Keep the odd mip chain across Reset.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DTexture9 *odd_texture, *even_texture;

static unsigned odd_texel(unsigned level, unsigned x, unsigned y)
{
    return (16*x << 16) | (32*y << 8) | (32 + 64*level);
}

static BOOL upload_chain(IDirect3DTexture9 **dst, unsigned w, unsigned h)
{
    TRY("Create managed chain", IDirect3DDevice9_CreateTexture(dev, w, h, 0, 0, D3DFMT_A8R8G8B8,
                                                               D3DPOOL_MANAGED, dst, NULL));
    if (IDirect3DTexture9_GetLevelCount(*dst) != 4) return fail("Managed mip count");
    for (unsigned level = 0; level < 4; ++level) {
        D3DSURFACE_DESC desc;
        TRY("Mip size", IDirect3DTexture9_GetLevelDesc(*dst, level, &desc));
        if (desc.Width != (w >> level) || desc.Height != (level == 3 ? 1 : h >> level))
            return fail("Managed mip size");
        D3DLOCKED_RECT r;
        TRY("Lock mip", IDirect3DTexture9_LockRect(*dst, level, &r, NULL, 0));
        BOOL ok = r.pBits && !(r.Pitch & 3) && r.Pitch >= (int)desc.Width * 4 && r.Pitch <= 0x100000;
        if (ok) for (unsigned y = 0; y < desc.Height; ++y) {
            DWORD *p = (DWORD *)((BYTE *)r.pBits + y * r.Pitch);
            for (unsigned x = 0; x < desc.Width; ++x) p[x] = 0xff000000 | odd_texel(level, x, y);
        }
        TRY("Unlock mip", IDirect3DTexture9_UnlockRect(*dst, level));
        if (!ok) return fail("Managed pitch");
    }
    return TRUE;
}

static unsigned odd_color(unsigned pass, unsigned x, unsigned y)
{
    unsigned half = y >= SIDE/2;
    y %= SIDE/2;
    if (pass == ODD_LOD || pass == EVEN_MIP) {
        if (half) return odd_texel(3, 0, 0);
        if (pass == EVEN_MIP) return odd_texel(1, x % 4, 1);
        return odd_texel(1, (2*x+1)*5/(2*SIDE), (2*y+1)*3/SIDE);
    }
    if (pass == ODD_MIP) {
        // The four corners meet at (0,0). Otherwise du/dx = 24/128
        // selects the 5x3 level. Evaluate positions at pixel centres.
        if (half) return 0x506020;
        return odd_texel(1, ((2*x+1)*24*5/(2*SIDE)) % 5, ((2*y+1)*4*3/SIDE) % 3);
    }
    unsigned u = (2*x+1)*4*11/(2*SIDE), v = (2*y+1)*2*7/SIDE;
    if (half) return odd_texel(0, u < 11 ? 0 : u >= 22 ? 10 : u-11, v < 7 ? 0 : v-7);
    return odd_texel(0, u % 11, v % 7);
}

static BOOL draw_odd(unsigned pass)
{
    if (!odd_texture && !upload_chain(&odd_texture, 11, 7)) return FALSE;
    if (pass == EVEN_MIP && !even_texture && !upload_chain(&even_texture, 8, 4)) return FALSE;
    IDirect3DTexture9 *image = pass == EVEN_MIP ? even_texture : odd_texture;
    unsigned lod = pass == ODD_LOD;
    IDirect3DTexture9_SetLOD(image, lod);
    if (IDirect3DTexture9_GetLOD(image) != lod) return fail("Managed LOD");
    TRY("Set chain", IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)image));
    for (unsigned half = 0; half < 2; ++half) {
        BOOL seam = pass == ODD_MIP && half;
        unsigned filter = seam ? D3DTEXF_LINEAR : D3DTEXF_POINT;
        unsigned addr = pass == ODD && half ? D3DTADDRESS_CLAMP : D3DTADDRESS_WRAP;
        TRY("Odd U", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_ADDRESSU, addr));
        TRY("Odd V", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_ADDRESSV, addr));
        TRY("Odd min", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, filter));
        TRY("Odd mag", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, filter));
        TRY("Odd mip", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER,
                                                        pass == ODD || seam ? D3DTEXF_NONE : D3DTEXF_POINT));
        Screen v[4];
        for (unsigned j = 0; j < 4; ++j) {
            float x = j & 1, y = j >> 1;
            float u = x, t = y;
            if (pass == ODD) { u = 4*x-1; t = 2*y-1; }
            else if (pass == ODD_MIP) { u = seam ? 0 : 24*x-8; t = seam ? 0 : 4*y-2; }
            else if (half) u = 128*x;
            else if (pass == EVEN_MIP) { u = 32*x-8; t = .75f; }
            v[j] = (Screen){(width-SIDE)/2.f + x*SIDE - .5f, (height-SIDE)/2.f + (half+y)*(SIDE/2) - .5f,
                            .5f, 1, 0xffffffff, u, t};
        }
        TRY("Draw mip chain", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof(Screen)));
    }
    TRY("Disable mips", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MIPFILTER, D3DTEXF_NONE));
    TRY("Odd point min", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT));
    TRY("Odd point mag", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT));
    TRY("Odd wrap U", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP));
    TRY("Odd wrap V", IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP));
    TRY("Release chain", IDirect3DDevice9_SetTexture(dev, 0, NULL));
    return TRUE;
}
