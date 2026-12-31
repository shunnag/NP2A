// Check StretchRect from texture-only allocations, including cube face
// handles, partial mip chains and dynamic uploads. No sampler is bound.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL texcopy_test;
enum { TC_SIDES = 8, TC_LEVELS = 3, TC_TILE = 144 };

static unsigned tc_color(unsigned panel, unsigned level, unsigned x, unsigned y)
{
    static const DWORD inks[TC_SIDES] = {
        0xff0000, 0x00ff00, 0xffff00, 0x00ffff, 0xffffff, 0xff00ff, 0, 0x0000ff
    };
    if (y == 1 && (x == 1 || x == 2)) return x == 1 ? 0xff : 0xff0000;
    unsigned index = (panel + 3*level) % TC_SIDES;
    return inks[((x ^ y) & 4) ? index ^ 1 : index];
}

static BOOL tc_write(IDirect3DSurface9 *s, unsigned panel, unsigned level)
{
    D3DLOCKED_RECT lock;
    unsigned side = 64 >> level;
    TRY("Lock source", IDirect3DSurface9_LockRect(s, &lock, NULL,
        panel == 1 && !level ? D3DLOCK_DISCARD : 0));
    BOOL ok = lock.pBits && lock.Pitch >= (int)(side*bits/8) && (unsigned)lock.Pitch < 0x7fffffffu/side;
    for (unsigned y = 0; ok && y < side; ++y) {
        BYTE *row = (BYTE *)lock.pBits + y*lock.Pitch;
        for (unsigned x = 0; x < side; ++x) {
            unsigned rgb = tc_color(panel, level, x, y);
            if (bits == 16) ((WORD *)row)[x] = (WORD)pack_pixel(rgb);
            else ((DWORD *)row)[x] = rgb;
        }
    }
    TRY("Unlock source", IDirect3DSurface9_UnlockRect(s));
    return ok || fail("Bad texture pitch");
}

static BOOL tc_source(IDirect3DTexture9 *tex, IDirect3DCubeTexture9 *cube, unsigned panel,
                      unsigned level, IDirect3DSurface9 **out)
{
    if (panel < 2) {
        TRY("Texture level", IDirect3DTexture9_GetSurfaceLevel(tex, level, out));
    } else {
        TRY("Cube face level", IDirect3DCubeTexture9_GetCubeMapSurface(cube,
            (D3DCUBEMAP_FACES)(panel-2), level, out));
    }
    return TRUE;
}

static BOOL tc_blits(IDirect3DSurface9 *s, unsigned panel)
{
    unsigned left = width/2-2*TC_TILE + panel%4*TC_TILE;
    unsigned top = height/2-TC_TILE + panel/4*TC_TILE;
    RECT box = {left,top,left+128,top+128};
    RECT crop = {3,2,14,11}, exact = {left+3,top+130,left+14,top+139};
    RECT pair = {1,1,3,2}, ramp = {left+23,top+130,left+31,top+138};
    TRY("Scale level", IDirect3DDevice9_StretchRect(dev,s,NULL,back,&box,D3DTEXF_POINT));
    TRY("Copy crop", IDirect3DDevice9_StretchRect(dev,s,&crop,back,&exact,D3DTEXF_NONE));
    TRY("Linear pair", IDirect3DDevice9_StretchRect(dev,s,&pair,back,&ramp,D3DTEXF_LINEAR));
    return TRUE;
}

// Neither source fits in a render target. Use all 4096 columns or
// rows and check both the first and last stripes of each scaled copy.
static BOOL tc_large(D3DFORMAT fmt, BOOL vertical)
{
    unsigned w = vertical ? 4 : 4096, h = vertical ? 4096 : 4;
    IDirect3DTexture9 *image;
    TRY("Large texture", IDirect3DDevice9_CreateTexture(dev, w, h, 1, D3DUSAGE_DYNAMIC, fmt,
        D3DPOOL_DEFAULT, &image, NULL));
    D3DLOCKED_RECT r;
    TRY("Large lock", IDirect3DTexture9_LockRect(image, 0, &r, NULL, D3DLOCK_DISCARD));
    BOOL ok = r.pBits && r.Pitch >= (int)(w*bits/8) && (unsigned)r.Pitch < 0x7fffffffu/h;
    for (unsigned y = 0; ok && y < h; ++y) {
        BYTE *row = (BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < w; ++x) {
            unsigned stripe = vertical ? (y >> 8) ^ x : (x >> 8) ^ y;
            unsigned rgb = stripe & 1 ? 0xff00ff : 0x00ffff;
            if (bits == 16) ((WORD *)row)[x] = (WORD)pack_pixel(rgb);
            else ((DWORD *)row)[x] = rgb;
        }
    }
    TRY("Large unlock", IDirect3DTexture9_UnlockRect(image, 0));
    if (!ok) return fail("Large texture pitch");
    IDirect3DSurface9 *src;
    TRY("Large surface", IDirect3DTexture9_GetSurfaceLevel(image, 0, &src));
    RECT box = vertical ? (RECT){8, height/2-128, 24, height/2+128}
                        : (RECT){width/2-128, 32, width/2+128, 48};
    HRESULT result = IDirect3DDevice9_StretchRect(dev, src, NULL, back, &box, D3DTEXF_POINT);
    IDirect3DSurface9_Release(src);
    IDirect3DTexture9_Release(image);
    TRY("Large stretch", result);
    return TRUE;
}

static unsigned tc_rgb(unsigned level, unsigned x, unsigned y)
{
    if (x < 64 && y < 64) return software ? 0x00ff00 : 0xff0000;
    if (x >= width-64 && y >= height-64) return software ? 0xffff00 : 0xff00ff;
    unsigned u = x + 128 - width/2, v = y + 128 - height/2;
    if (u < 256 && y >= 32 && y < 48) return ((u>>4) ^ (y>>2)) & 1 ? 0xff00ff : 0x00ffff;
    if (v < 256 && x >= 8 && x < 24) return ((v>>4) ^ (x>>2)) & 1 ? 0xff00ff : 0x00ffff;
    x -= width/2-2*TC_TILE;
    y -= height/2-TC_TILE;
    if (x >= 4*TC_TILE || y >= 2*TC_TILE) return 0xff;
    unsigned panel = 4*(y/TC_TILE) + x/TC_TILE;
    x %= TC_TILE;
    y %= TC_TILE;
    if (x < 128 && y < 128) return tc_color(panel, level, x>>(level+1), y>>(level+1));
    if (x >= 3 && x < 14 && y >= 130 && y < 139) return tc_color(panel, level, x, y-128);
    if (x >= 23 && x < 31 && y >= 130 && y < 138) return stretched_color(x-23, y-130);
    return 0xff;
}

static BOOL tc_check(unsigned level)
{
    D3DLOCKED_RECT lock;
    TRY("Read texture copies", IDirect3DSurface9_LockRect(back, &lock, NULL, D3DLOCK_READONLY));
    BOOL ok = lock.pBits && lock.Pitch >= (int)(width*bits/8) && (unsigned)lock.Pitch < 0x7fffffffu/height;
    for (unsigned y = 0; ok && y < height; ++y) {
        const BYTE *row = (const BYTE *)lock.pBits + y*lock.Pitch;
        for (unsigned x = 0; x < width; ++x) {
            expected = pack_pixel(tc_rgb(level, x, y));
            actual = bits == 16 ? ((const WORD *)row)[x] : ((const DWORD *)row)[x] & 0xffffff;
            if (actual != expected) {
                bad_x = x;
                bad_y = y;
                ok = FALSE;
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock texture copies", IDirect3DSurface9_UnlockRect(back));
    return ok || fail("Texture copies");
}

static BOOL texcopy_mode(void)
{
    D3DCAPS9 c;
    TRY("Caps", IDirect3DDevice9_GetDeviceCaps(dev, &c));
    if (!(c.DevCaps2 & D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES)) return fail("No texture stretch cap");
    D3DFORMAT fmt = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
    IDirect3DTexture9 *tex[2], *sys;
    IDirect3DCubeTexture9 *cube, *faces;
    for (unsigned i = 0; i < 2; ++i) {
        TRY("Video texture", IDirect3DDevice9_CreateTexture(dev, 64, 64, TC_LEVELS,
            i ? D3DUSAGE_DYNAMIC : 0, fmt, D3DPOOL_DEFAULT, &tex[i], NULL));
    }
    TRY("Staging texture", IDirect3DDevice9_CreateTexture(dev, 64, 64, TC_LEVELS, 0, fmt,
        D3DPOOL_SYSTEMMEM, &sys, NULL));
    TRY("Video cube", IDirect3DDevice9_CreateCubeTexture(dev, 64, TC_LEVELS, 0, fmt,
        D3DPOOL_DEFAULT, &cube, NULL));
    TRY("Staging cube", IDirect3DDevice9_CreateCubeTexture(dev, 64, TC_LEVELS, 0, fmt,
        D3DPOOL_SYSTEMMEM, &faces, NULL));
    for (unsigned p = 0; p < TC_SIDES; ++p) for (unsigned i = 0; i < TC_LEVELS; ++i) {
        IDirect3DSurface9 *src;
        if (!tc_source(p == 1 ? tex[1] : sys, faces, p, i, &src)) return FALSE;
        BOOL ok = tc_write(src, p, i);
        IDirect3DSurface9_Release(src);
        if (!ok) return FALSE;
    }
    TRY("Upload texture", IDirect3DDevice9_UpdateTexture(dev, (IDirect3DBaseTexture9 *)sys,
        (IDirect3DBaseTexture9 *)tex[0]));
    TRY("Upload cube", IDirect3DDevice9_UpdateTexture(dev, (IDirect3DBaseTexture9 *)faces,
        (IDirect3DBaseTexture9 *)cube));
    IDirect3DTexture9_Release(sys);
    IDirect3DCubeTexture9_Release(faces);
    TRY("Copy Z off", IDirect3DDevice9_SetRenderState(dev, D3DRS_ZENABLE, D3DZB_FALSE));
    TRY("Copy FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    for (unsigned i = 0; i < TC_LEVELS; ++i) {
        if (!pump(FALSE)) return fail("Cancelled");
        TRY("Copy back", IDirect3DDevice9_GetBackBuffer(dev, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back));
        TRY("Clear", IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xff0000ff, 1, 0));
        TRY("Begin marker", IDirect3DDevice9_BeginScene(dev));
        BOOL ok = aa_draw(0,0,.25f,software ? 0xff00ff00 : 0xffff0000,FALSE);
        TRY("End marker", IDirect3DDevice9_EndScene(dev));
        if (!ok) return FALSE;
        for (unsigned p = 0; p < TC_SIDES; ++p) {
            IDirect3DSurface9 *src;
            if (!tc_source(tex[p == 1], cube, p, i, &src)) return FALSE;
            ok = tc_blits(src, p);
            IDirect3DSurface9_Release(src);
            if (!ok) return FALSE;
        }
        if (!tc_large(fmt,FALSE) || !tc_large(fmt,TRUE)) return FALSE;
        TRY("Begin overlay", IDirect3DDevice9_BeginScene(dev));
        ok = aa_draw(width-64, height-64, .25f, software ? 0xffffff00 : 0xffff00ff, FALSE);
        TRY("End overlay", IDirect3DDevice9_EndScene(dev));
        if (!ok || !tc_check(i)) return FALSE;
        IDirect3DSurface9_Release(back);
        back = NULL;
        TRY("Present", IDirect3DDevice9_Present(dev, NULL, NULL, NULL, NULL));
        ++frames;
        Sleep(80);
    }
    IDirect3DTexture9_Release(tex[0]);
    IDirect3DTexture9_Release(tex[1]);
    IDirect3DCubeTexture9_Release(cube);
    return TRUE;
}
