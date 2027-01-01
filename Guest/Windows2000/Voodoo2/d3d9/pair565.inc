// D3D9 shadow allocation with colour and depth textures of different
// bit depths. The desktop, back buffer and shadow pair have independent
// formats. Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
static BOOL pair565_test;

static BOOL pair565_check(IDirect3DSurface9 *s)
{
    BOOL display = s == back;
    unsigned w = display ? width : 2048, h = display ? height : 2048;
    unsigned bytes = display && bits == 32 ? 4 : 2;
    D3DLOCKED_RECT r;
    TRY("Lock shadow pair", IDirect3DSurface9_LockRect(s,&r,NULL,D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(w*bytes) && (unsigned)r.Pitch <= 0x7fffffffu/h;
    const DWORD rgb[] = {0x0000ff, 0xff0000, 0xffff00, 0x00ff00};
    const WORD raw[] = {0x001f, 0xf800, 0xffe0, 0x07e0};
    for (unsigned y = 0; ok && y < h; ++y) {
        const BYTE *row = (const BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < w; ++x) {
            unsigned i = (x >= w/2) + 2*(y >= h/2);
            expected = bytes == 4 ? rgb[i] : raw[i];
            actual = bytes == 4 ? ((const DWORD *)row)[x] & 0xffffff : ((const WORD *)row)[x];
            if (actual != expected) {
                bad_x = x;
                bad_y = y;
                ok = FALSE;
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock shadow pair", IDirect3DSurface9_UnlockRect(s));
    return ok || fail(display ? "Shadow colour on screen" : "R5G6B5 readback");
}

static BOOL pair565_mode(void)
{
    if (!pump(FALSE)) return fail("Cancelled");
    TRY("Shadow pair back", IDirect3DDevice9_GetBackBuffer(dev,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    TRY("Shadow pair FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1));
    TRY("Shadow pair depth texture", IDirect3DDevice9_CreateTexture(dev,2048,2048,1,D3DUSAGE_DEPTHSTENCIL,
        D3DFMT_D24X8,D3DPOOL_DEFAULT,&shadow_map[0],NULL));
    TRY("Shadow pair colour texture", IDirect3DDevice9_CreateTexture(dev,2048,2048,1,D3DUSAGE_RENDERTARGET,
        D3DFMT_R5G6B5,D3DPOOL_DEFAULT,&rt_texture,NULL));
    TRY("Get D24X8", IDirect3DTexture9_GetSurfaceLevel(shadow_map[0],0,&depth));
    TRY("Get R5G6B5", IDirect3DTexture9_GetSurfaceLevel(rt_texture,0,&target));
    TRY("Attach D24X8", IDirect3DDevice9_SetDepthStencilSurface(dev,depth));
    if (!square_size(target,2048,2048)) return FALSE;
    TRY("Clear shadow pair", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,0xff0000ff,1,0));
#define PAIR_STATE(k,v) TRY("Shadow pair " #k, IDirect3DDevice9_SetRenderState(dev,D3DRS_##k,v))
    PAIR_STATE(CULLMODE,D3DCULL_NONE);
    PAIR_STATE(LIGHTING,FALSE);
    PAIR_STATE(ZENABLE,D3DZB_TRUE);
    PAIR_STATE(ZWRITEENABLE,TRUE);
    PAIR_STATE(ZFUNC,D3DCMP_LESS);
    // Write only Z at the top left. Keep blue there when the larger red
    // quad fails Z. The next nearer quad writes only green over red.
    PAIR_STATE(COLORWRITEENABLE,0);
    if (!square_quad(0,0,1024,1024,.25f,0xffffffff)) return FALSE;
    PAIR_STATE(COLORWRITEENABLE,15);
    if (!square_quad(0,0,2048,2048,.5f,0xffff0000)) return FALSE;
    PAIR_STATE(COLORWRITEENABLE,D3DCOLORWRITEENABLE_GREEN);
    if (!square_quad(0,1024,2048,1024,.375f,0xffffffff)) return FALSE;
    PAIR_STATE(COLORWRITEENABLE,15);
    if (!square_quad(1024,1024,1024,1024,.125f,0xff00ff00)) return FALSE;
    PAIR_STATE(ZENABLE,D3DZB_FALSE);
#undef PAIR_STATE
    TRY("Unbind D24X8", IDirect3DDevice9_SetDepthStencilSurface(dev,NULL));
    if (!square_size(back,width,height)) return FALSE;
    TRY("Shadow pair staging", IDirect3DDevice9_CreateOffscreenPlainSurface(dev,2048,2048,
        D3DFMT_R5G6B5,D3DPOOL_SYSTEMMEM,&readback,NULL));
    TRY("Copy shadow pair", IDirect3DDevice9_GetRenderTargetData(dev,target,readback));
    if (!pair565_check(readback)) return FALSE;
    TRY("R5G6B5 source", IDirect3DDevice9_SetTexture(dev,0,(IDirect3DBaseTexture9 *)rt_texture));
    TRY("Shadow pair sampler", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MINFILTER,D3DTEXF_POINT));
    if (!square_quad(0,0,width,height,.5f,0xffffffff)) return FALSE;
    TRY("Unbind R5G6B5", IDirect3DDevice9_SetTexture(dev,0,NULL));
    if (!pair565_check(back)) return FALSE;
    TRY("Present shadow pair", IDirect3DDevice9_Present(dev,NULL,NULL,NULL,NULL));
    ++frames;
    release_surfaces();
    shadow_release();
    IDirect3DSurface9_Release(back);
    back = NULL;
    return TRUE;
}
