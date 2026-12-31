// Write every mip of a renderable texture and all six cube faces.
// Read only after the last write so that aliased handles cannot pass.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL rtmip_test;
static IDirect3DCubeTexture9 *rtmip_cube;
enum { RTM_COLS = 7, RTM_ROWS = 3, RTM_TILE = 80 };

static unsigned rtm_ink(unsigned col)
{
    static const DWORD inks[RTM_COLS] = {
        0xff0000, 0x00ff00, 0x0000ff, 0x00ffff, 0xff00ff, 0xffff00, 0
    };
    return inks[col % RTM_COLS];
}

static BOOL rtm_get(unsigned col, unsigned level)
{
    if (col) {
        TRY("Cube target", IDirect3DCubeTexture9_GetCubeMapSurface(rtmip_cube,
            (D3DCUBEMAP_FACES)(col-1), level, &target));
    } else {
        TRY("Texture target", IDirect3DTexture9_GetSurfaceLevel(rt_texture, level, &target));
    }
    return TRUE;
}

static BOOL rtm_write(unsigned col, unsigned level)
{
    unsigned n = 128 >> level;
    RECT box = {n/8,n/8,3*n/4,3*n/4};
    TRY("Fill level", IDirect3DDevice9_ColorFill(dev,target,NULL,0xff000000 | rtm_ink(col)));
    TRY("Stretch into level", IDirect3DDevice9_StretchRect(dev,back,NULL,target,&box,D3DTEXF_POINT));
    TRY("Attach level", IDirect3DDevice9_SetRenderTarget(dev,0,target));
    float x = n/2-.5f, y = n*(4+level)/8-.5f, end = n-.5f;
    DWORD c = 0xff000000 | rtm_ink(col+level+(software ? 4 : 1));
    const AAVertex patch[] = {
        {x,y,.5f,1,c}, {end,y,.5f,1,c}, {x,end,.5f,1,c}, {end,end,.5f,1,c}
    };
    TRY("Begin level", IDirect3DDevice9_BeginScene(dev));
    HRESULT draw = IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,patch,sizeof *patch);
    HRESULT finish = IDirect3DDevice9_EndScene(dev);
    TRY("Draw level", draw);
    TRY("End level", finish);
    TRY("Restore back", IDirect3DDevice9_SetRenderTarget(dev,0,back));
    return TRUE;
}

static unsigned rtm_pixel(unsigned col, unsigned level, unsigned x, unsigned y)
{
    // All edges are multiples of 1/8 and exactly representable at
    // 128, 64 and 32 pixels, and after POINT scaling to the 64px tile.
    if (x >= 32 && y >= 32+level*8) return rtm_ink(col+level+(software ? 4 : 1));
    if (x >= 8 && x < 48 && y >= 8 && y < 48) return 0xffffff;
    return rtm_ink(col);
}

static unsigned rtm_display(unsigned x, unsigned y)
{
    if (x < 64 && y < 64) return software ? 0x00ff00 : 0xff0000;
    if (x >= width-64 && y >= height-64) return software ? 0xffff00 : 0xff00ff;
    x -= (width - RTM_COLS*RTM_TILE)/2 + 8;
    y -= (height - RTM_ROWS*RTM_TILE)/2 + 8;
    if (x >= RTM_COLS*RTM_TILE || y >= RTM_ROWS*RTM_TILE ||
        x%RTM_TILE >= 64 || y%RTM_TILE >= 64) return 0;
    return rtm_pixel(x/RTM_TILE,y/RTM_TILE,x%RTM_TILE,y%RTM_TILE);
}

static BOOL rtm_check(IDirect3DSurface9 *s, unsigned col, unsigned level)
{
    BOOL screen = s == back;
    unsigned w = screen ? width : 128 >> level, h = screen ? height : w;
    D3DLOCKED_RECT r;
    TRY("Lock level", IDirect3DSurface9_LockRect(s,&r,NULL,D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(w*bits/8) && (unsigned)r.Pitch < 0x7fffffffu/h;
    for (unsigned y = 0; ok && y < h; ++y) {
        const BYTE *row = (const BYTE *)r.pBits+y*r.Pitch;
        for (unsigned x = 0; x < w; ++x) {
            unsigned rgb = screen ? rtm_display(x,y) : rtm_pixel(col,level,x*64/w,y*64/h);
            expected = pack_pixel(rgb);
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
    TRY("Unlock level", IDirect3DSurface9_UnlockRect(s));
    return ok || fail(screen ? "Mip display" : col ? "Cube mip" : "Texture mip");
}

static BOOL rtm_read(D3DFORMAT fmt, unsigned col, unsigned level)
{
    unsigned n = 128 >> level;
    TRY("Readback surface", IDirect3DDevice9_CreateOffscreenPlainSurface(dev,n,n,fmt,
        D3DPOOL_SYSTEMMEM,&readback,NULL));
    TRY("Read level", IDirect3DDevice9_GetRenderTargetData(dev,target,readback));
    if (!rtm_check(readback,col,level)) return FALSE;
    IDirect3DSurface9_Release(readback);
    readback = NULL;
    unsigned x = (width - RTM_COLS*RTM_TILE)/2 + col*RTM_TILE + 8;
    unsigned y = (height - RTM_ROWS*RTM_TILE)/2 + level*RTM_TILE + 8;
    RECT box = {x,y,x+64,y+64};
    TRY("Display level", IDirect3DDevice9_StretchRect(dev,target,NULL,back,&box,D3DTEXF_POINT));
    return TRUE;
}

static BOOL rtmip_mode(void)
{
    if (!pump(FALSE)) return fail("Cancelled");
    D3DFORMAT fmt = bits == 16 ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
    TRY("Texture levels", IDirect3DDevice9_CreateTexture(dev,128,128,RTM_ROWS,D3DUSAGE_RENDERTARGET,
        fmt,D3DPOOL_DEFAULT,&rt_texture,NULL));
    TRY("Cube levels", IDirect3DDevice9_CreateCubeTexture(dev,128,RTM_ROWS,D3DUSAGE_RENDERTARGET,
        fmt,D3DPOOL_DEFAULT,&rtmip_cube,NULL));
    TRY("Mip back", IDirect3DDevice9_GetBackBuffer(dev,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    TRY("Detach Z", IDirect3DDevice9_SetDepthStencilSurface(dev,NULL));
    TRY("Mip Z off", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,D3DZB_FALSE));
    TRY("Mip FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    TRY("White source", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xffffffff,1,0));
    for (unsigned col = 0; col < RTM_COLS; ++col) for (unsigned i = 0; i < RTM_ROWS; ++i) {
        if (!rtm_get(col,i) || !rtm_write(col,i)) return FALSE;
        IDirect3DSurface9_Release(target);
        target = NULL;
    }
    TRY("Clear back", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff000000,1,0));
    TRY("Begin marker", IDirect3DDevice9_BeginScene(dev));
    BOOL ok = aa_draw(0,0,.25f,software ? 0xff00ff00 : 0xffff0000,FALSE);
    TRY("End marker", IDirect3DDevice9_EndScene(dev));
    if (!ok) return FALSE;
    for (unsigned i = 0; i < RTM_ROWS; ++i) for (unsigned col = 0; col < RTM_COLS; ++col) {
        if (!rtm_get(col,i) || !rtm_read(fmt,col,i)) return FALSE;
        IDirect3DSurface9_Release(target);
        target = NULL;
    }
    TRY("Begin overlay", IDirect3DDevice9_BeginScene(dev));
    ok = aa_draw(width-64,height-64,.25f,software ? 0xffffff00 : 0xffff00ff,FALSE);
    TRY("End overlay", IDirect3DDevice9_EndScene(dev));
    if (!ok || !rtm_check(back,0,0)) return FALSE;
    IDirect3DSurface9_Release(back);
    back = NULL;
    IDirect3DCubeTexture9_Release(rtmip_cube);
    rtmip_cube = NULL;
    release_surfaces();
    TRY("Present levels", IDirect3DDevice9_Present(dev,NULL,NULL,NULL,NULL));
    ++frames;
    Sleep(80);
    return TRUE;
}
