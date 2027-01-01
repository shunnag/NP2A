// Keep the desktop and back buffer unchanged while a single-sample
// texture and Z surface extend past the display's 768-row reservation.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL square_test;

static BOOL square_size(IDirect3DSurface9 *s, unsigned w, unsigned h)
{
    D3DVIEWPORT9 v;
    TRY("Bind square or screen", IDirect3DDevice9_SetRenderTarget(dev, 0, s));
    TRY("Read viewport", IDirect3DDevice9_GetViewport(dev, &v));
    return (!v.X && !v.Y && v.Width == w && v.Height == h && v.MinZ == 0 && v.MaxZ == 1) ||
           fail("Target viewport");
}

static BOOL square_quad(unsigned x, unsigned y, unsigned w, unsigned h, float z, DWORD ink)
{
    float l = x-.5f, t = y-.5f, r = l+w, b = t+h;
    Screen v[] = {
        {l,t,z,1,ink,0,0}, {r,t,z,1,ink,1,0}, {l,b,z,1,ink,0,1}, {r,b,z,1,ink,1,1}
    };
    TRY("Begin square", IDirect3DDevice9_BeginScene(dev));
    HRESULT call = IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof *v);
    HRESULT done = IDirect3DDevice9_EndScene(dev);
    TRY("Draw square", call);
    TRY("End square", done);
    return TRUE;
}

// The small screen draw changes Z only in the first 64 rows of the
// shared depth surface. Its colour must never leak into the texture.
static unsigned square_rgb(unsigned x, unsigned y)
{
    if (!x || (x < 64 && y < 64)) return 0x0000ff;
    if (x >= 256 && y >= 256) {
        if (y < 767) return 0xffff00;
        return software ? 0x00ff00 : 0xff00ff;
    }
    return 0x00ffff;
}

static unsigned square_screen(unsigned x, unsigned y)
{
    if (y >= 16 && y < 24) return square_rgb((2*x+1)*512/width, y-16+764);
    unsigned l = (width-256)/2, t = (height-256)/2;
    if (x >= l && x < l+256 && y >= t && y < t+256)
        return square_rgb(4*(x-l)+2, 4*(y-t)+2);
    return 0;
}

static BOOL square_check(IDirect3DSurface9 *s)
{
    BOOL display = s == back;
    unsigned w = display ? width : 1024, h = display ? height : 1024;
    D3DLOCKED_RECT r;
    TRY("Lock square", IDirect3DSurface9_LockRect(s, &r, NULL, D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(w * bits / 8) && (unsigned)r.Pitch <= 0x7fffffffu/h;
    for (unsigned y = 0; ok && y < h; ++y) {
        const BYTE *row = (const BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < w; ++x) {
            expected = pack_pixel(display ? square_screen(x,y) : square_rgb(x,y));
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
    TRY("Unlock square", IDirect3DSurface9_UnlockRect(s));
    return ok || fail(display ? "Square on screen" : "Square texture");
}

static BOOL square_mode(void)
{
    if (!pump(FALSE)) return fail("Cancelled");
    BOOL packed = bits == 32;
    D3DFORMAT format = packed ? D3DFMT_X8R8G8B8 : D3DFMT_R5G6B5;
    TRY("Square FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1));
    TRY("Square culling", IDirect3DDevice9_SetRenderState(dev,D3DRS_CULLMODE,D3DCULL_NONE));
    TRY("Square lighting", IDirect3DDevice9_SetRenderState(dev,D3DRS_LIGHTING,FALSE));
    TRY("Square back", IDirect3DDevice9_GetBackBuffer(dev,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    TRY("Square texture", IDirect3DDevice9_CreateTexture(dev,1024,1024,1,D3DUSAGE_RENDERTARGET,
        format,D3DPOOL_DEFAULT,&rt_texture,NULL));
    TRY("Square surface", IDirect3DTexture9_GetSurfaceLevel(rt_texture,0,&target));
    TRY("Square depth", IDirect3DDevice9_CreateDepthStencilSurface(dev,1024,1024,
        packed ? D3DFMT_D24S8 : D3DFMT_D16,D3DMULTISAMPLE_NONE,0,FALSE,&depth,NULL));
    TRY("Attach large Z", IDirect3DDevice9_SetDepthStencilSurface(dev,depth));
    if (!square_size(target,1024,1024)) return FALSE;
    TRY("Clear square", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER |
        (packed ? D3DCLEAR_STENCIL : 0),0xff0000ff,1,0));
    TRY("Square FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1));
    TRY("Square Z", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,D3DZB_TRUE));
    TRY("Square writes", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZWRITEENABLE,TRUE));
    TRY("Square comparison", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZFUNC,D3DCMP_LESS));
    if (packed) {
        TRY("Square stencil", IDirect3DDevice9_SetRenderState(dev,D3DRS_STENCILENABLE,TRUE));
        TRY("Square ref", IDirect3DDevice9_SetRenderState(dev,D3DRS_STENCILREF,0x63));
        TRY("Square replace", IDirect3DDevice9_SetRenderState(dev,D3DRS_STENCILPASS,D3DSTENCILOP_REPLACE));
    }
    if (!square_quad(256,256,768,768,.25f,0xffffff00)) return FALSE;
    if (packed) TRY("Preserve stencil", IDirect3DDevice9_SetRenderState(dev,D3DRS_STENCILENABLE,FALSE));
    if (!square_size(back,width,height) || !square_quad(0,0,64,64,.125f,0xffff0000)) return FALSE;
    if (!square_size(target,1024,1024) || !square_quad(1,0,1023,1024,.5f,0xff00ffff)) return FALSE;
    if (packed) {
        TRY("Square equal", IDirect3DDevice9_SetRenderState(dev,D3DRS_STENCILFUNC,D3DCMP_EQUAL));
        TRY("Square keep", IDirect3DDevice9_SetRenderState(dev,D3DRS_STENCILPASS,D3DSTENCILOP_KEEP));
        TRY("Read stencil", IDirect3DDevice9_SetRenderState(dev,D3DRS_STENCILENABLE,TRUE));
    }
    if (!square_quad(packed ? 0 : 256,767,packed ? 1024 : 768,257,.125f,
                     software ? 0xff00ff00 : 0xffff00ff)) return FALSE;
    if (packed) TRY("Stencil off", IDirect3DDevice9_SetRenderState(dev,D3DRS_STENCILENABLE,FALSE));
    if (!square_size(back,width,height)) return FALSE;
    TRY("Disable Z", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,D3DZB_FALSE));
    TRY("Detach large Z", IDirect3DDevice9_SetDepthStencilSurface(dev,NULL));
    TRY("Square readback", IDirect3DDevice9_CreateOffscreenPlainSurface(dev,1024,1024,format,
        D3DPOOL_SYSTEMMEM,&readback,NULL));
    TRY("Read square", IDirect3DDevice9_GetRenderTargetData(dev,target,readback));
    if (!square_check(readback)) return FALSE;

    // Copy three rows above and five below the old boundary. Then
    // use the same image as a texture with point sampling.
    TRY("Clear screen", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff000000,1,0));
    RECT src = {0,764,1024,772}, dst = {0,16,width,24};
    TRY("Boundary copy", IDirect3DDevice9_StretchRect(dev,target,&src,back,&dst,D3DTEXF_POINT));
    TRY("Square source", IDirect3DDevice9_SetTexture(dev,0,(IDirect3DBaseTexture9 *)rt_texture));
    TRY("Point min", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MINFILTER,D3DTEXF_POINT));
    if (!square_quad((width-256)/2,(height-256)/2,256,256,.5f,0xffffffff)) return FALSE;
    TRY("Release source", IDirect3DDevice9_SetTexture(dev,0,NULL));
    if (!square_check(back)) return FALSE;
    IDirect3DSurface9_Release(back);
    back = NULL;
    release_surfaces();
    TRY("Present square", IDirect3DDevice9_Present(dev,NULL,NULL,NULL,NULL));
    ++frames;
    Sleep(80);
    return TRUE;
}
