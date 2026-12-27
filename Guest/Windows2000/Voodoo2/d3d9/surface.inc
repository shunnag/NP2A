// Exercise the DDI 9 blits between system memory, offscreen targets
// and a lockable back buffer, including pitched, offset rectangles.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DSurface9 *plain, *target, *readback, *depth;
static IDirect3DTexture9 *rt_texture;

static void release_surfaces(void)
{
    if (plain) IDirect3DSurface9_Release(plain);
    if (target) IDirect3DSurface9_Release(target);
    if (readback) IDirect3DSurface9_Release(readback);
    if (depth) IDirect3DSurface9_Release(depth);
    if (rt_texture) IDirect3DTexture9_Release(rt_texture);
    rt_texture = NULL;
    plain = target = readback = depth = NULL;
}

static unsigned pack_pixel(unsigned rgb)
{
    return bits == 32 ? rgb : (rgb >> 8 & 0xf800) | (rgb >> 5 & 0x7e0) | (rgb >> 3 & 31);
}

static unsigned source_color(unsigned x, unsigned y)
{
    return ((x ^ y) & 4) ? 0x00ff00 : 0xffff00;
}

static unsigned target_color(unsigned x, unsigned y)
{
    if (x >= 10 && x < 51 && y >= 7 && y < 52) return source_color(x - 7, y - 5);
    if (x >= 4 && x < 56 && y >= 3 && y < 58) return 0xff0000;
    return 0x0000ff;
}

static unsigned stretched_color(unsigned x, unsigned y)
{
    if (x >= 8 || y >= 8) return target_color(x / 2, y / 2);
    // Linear stretch from two texels (blue, red) to eight pixels.
    static const BYTE red[] = {0, 0, 32, 96, 159, 223, 255, 255};
    return ((unsigned)red[x] << 16) | (255 - red[x]);
}

static BOOL render_blue(void)
{
    const Screen quad[] = {
        {-.5f, -.5f, .5f, 1, 0xff0000ff, 0, 0}, {63.5f, -.5f, .5f, 1, 0xff0000ff, 1, 0},
        {-.5f, 63.5f, .5f, 1, 0xff0000ff, 0, 1}, {63.5f, 63.5f, .5f, 1, 0xff0000ff, 1, 1}
    };
    TRY("Get stretch buffer", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back));
    TRY("Get depth", IDirect3DDevice9_GetDepthStencilSurface(dev, &depth));
    TRY("Detach depth", IDirect3DDevice9_SetDepthStencilSurface(dev, NULL));
    TRY("Set offscreen", IDirect3DDevice9_SetRenderTarget(dev, 0, target));
    TRY("Offscreen Z off", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZENABLE, D3DZB_FALSE));
    TRY("Offscreen FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1));
    TRY("Begin offscreen", IDirect3DDevice9_BeginScene(dev));
    HRESULT draw = IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(Screen));
    HRESULT end = IDirect3DDevice9_EndScene(dev);
    TRY("Draw offscreen", draw);
    TRY("End offscreen", end);
    TRY("Restore back", IDirect3DDevice9_SetRenderTarget(dev, 0, back));
    TRY("Restore depth", IDirect3DDevice9_SetDepthStencilSurface(dev, depth));
    TRY("Restore Z", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZENABLE, D3DZB_TRUE));
    return TRUE;
}

static BOOL surface_pass(D3DFORMAT format)
{
    TRY("Create source", IDirect3DDevice9_CreateOffscreenPlainSurface(dev, 47, 49, format,
                                                                     D3DPOOL_SYSTEMMEM, &plain, NULL));
    TRY("Create target", IDirect3DDevice9_CreateRenderTarget(dev, 64, 64, format, D3DMULTISAMPLE_NONE,
                                                            0, FALSE, &target, NULL));
    TRY("Create readback", IDirect3DDevice9_CreateOffscreenPlainSurface(dev, 64, 64, format,
                                                                       D3DPOOL_SYSTEMMEM, &readback, NULL));
    D3DLOCKED_RECT r;
    TRY("Lock source", IDirect3DSurface9_LockRect(plain, &r, NULL, 0));
    BOOL ok = r.pBits && r.Pitch >= (int)(47 * bits / 8) && r.Pitch <= 0x7fffffff / 49;
    if (ok) for (unsigned y = 0; y < 49; ++y) {
        BYTE *row = (BYTE *)r.pBits + y * r.Pitch;
        for (unsigned x = 0; x < 47; ++x) {
            unsigned pixel = pack_pixel(source_color(x, y));
            if (bits == 16) ((WORD *)row)[x] = (WORD)pixel;
            else ((DWORD *)row)[x] = pixel;
        }
    }
    TRY("Unlock source", IDirect3DSurface9_UnlockRect(plain));
    if (!ok) return fail("Source pitch");
    const RECT box = {4, 3, 56, 58}, src = {3, 2, 44, 47};
    const POINT dst = {10, 7};
    TRY("ColorFill", IDirect3DDevice9_ColorFill(dev, target, NULL, 0xffffffff));
    if (!render_blue()) return FALSE;
    TRY("Partial ColorFill", IDirect3DDevice9_ColorFill(dev, target, &box, 0xffff0000));
    TRY("UpdateSurface", IDirect3DDevice9_UpdateSurface(dev, plain, &src, target, &dst));
    TRY("GetRenderTargetData", IDirect3DDevice9_GetRenderTargetData(dev, target, readback));
    TRY("Lock readback", IDirect3DSurface9_LockRect(readback, &r, NULL, D3DLOCK_READONLY));
    ok = r.pBits && r.Pitch >= (int)(64 * bits / 8) && r.Pitch <= 0x7fffffff / 64;
    const char *error = "Readback pitch";
    for (unsigned y = 0; ok && y < 64; ++y) {
        BYTE *row = (BYTE *)r.pBits + y * r.Pitch;
        for (unsigned x = 0; x < 64; ++x) {
            expected = pack_pixel(target_color(x, y));
            actual = bits == 16 ? ((WORD *)row)[x] : ((DWORD *)row)[x] & 0xffffff;
            if (expected != actual) {
                bad_x = x;
                bad_y = y;
                ok = FALSE;
                error = "Readback pixel";
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock readback", IDirect3DSurface9_UnlockRect(readback));
    if (!ok) return fail(error);
    TRY("Clear buffer", IDirect3DDevice9_ColorFill(dev, back, NULL, 0xff203040));
    LONG x = (width - SIDE) / 2, y = (height - SIDE) / 2;
    const RECT out = {x, y, x + SIDE, y + SIDE};
    TRY("StretchRect", IDirect3DDevice9_StretchRect(dev, target, NULL, back, &out, D3DTEXF_POINT));
    const RECT pair = {3, 3, 5, 4}, strip = {x, y, x+8, y+8};
    TRY("Linear stretch", IDirect3DDevice9_StretchRect(dev, target, &pair, back, &strip, D3DTEXF_LINEAR));
    IDirect3DSurface9_Release(back);
    back = NULL;
    return TRUE;
}
