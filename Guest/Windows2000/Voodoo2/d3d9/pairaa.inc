// Check 565 samples independently of the display. Always resolve to a
// second surface before readback. Copyright (c) 2027 shunnag. MIT licence.
static BOOL pairaa_test;

static BOOL pairaa_check(IDirect3DSurface9 *s, unsigned n, BOOL second)
{
    const BOOL screen = s == back;
    unsigned w = screen ? width : SIDE, h = screen ? height : SIDE;
    unsigned bytes = screen && bits == 32 ? 4 : 2;
    // First pass leaves one white sample over blue. Its stored Z must
    // keep it white when all other samples are painted red after rebind.
    unsigned g = (63 + n/2)/n, rb = (31 + n/2)/n;
    WORD mix = (WORD)(((second ? 31 : rb) << 11) | (g << 5) | (second ? rb : 31));
    const WORD raw[] = {mix, 0xffe0, second ? 0x07e0 : 0x001f, 0x001f};
    D3DLOCKED_RECT r;
    TRY("Lock packed samples", IDirect3DSurface9_LockRect(s,&r,NULL,D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(w*bytes) && (unsigned)r.Pitch <= 0x7fffffffu/h;
    for (unsigned y = 0; ok && y < h; ++y) {
        const BYTE *row = (const BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < w; ++x) {
            unsigned v = raw[(x >= w/2) + 2*(y >= h/2)];
            unsigned a = v >> 11, b = (v >> 5) & 63, c = v & 31;
            expected = bytes == 2 ? v : ((a*8+a/4) << 16) | ((b*4+b/16) << 8) | (c*8+c/4);
            actual = bytes == 2 ? ((const WORD *)row)[x] : ((const DWORD *)row)[x] & 0xffffff;
            if (actual != expected) {
                bad_x = x;
                bad_y = y;
                ok = FALSE;
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock packed samples", IDirect3DSurface9_UnlockRect(s));
    return ok || fail(screen ? "Packed MSAA screen" : second ? "Packed MSAA rebind" : "Packed MSAA mask");
}

static BOOL pairaa_resolve(unsigned n, BOOL second)
{
    TRY("Unbind sample depth", IDirect3DDevice9_SetDepthStencilSurface(dev,NULL));
    if (!square_size(back,width,height)) return FALSE;
    TRY("Resolve R5G6B5", IDirect3DDevice9_StretchRect(dev,target,NULL,plain,NULL,D3DTEXF_NONE));
    TRY("Read R5G6B5", IDirect3DDevice9_GetRenderTargetData(dev,plain,readback));
    return pairaa_check(readback,n,second);
}

static BOOL pairaa_pass(IDirect3D9 *api, D3DFORMAT z, D3DMULTISAMPLE_TYPE type, DWORD quality, BOOL display)
{
    if (!pump(FALSE)) return fail("Cancelled");
    DWORD rgbq = 0, zq = 0;
    TRY("Check 565 samples", IDirect3D9_CheckDeviceMultiSampleType(api,0,D3DDEVTYPE_HAL,
        D3DFMT_R5G6B5,FALSE,type,&rgbq));
    TRY("Check depth samples", IDirect3D9_CheckDeviceMultiSampleType(api,0,D3DDEVTYPE_HAL,z,FALSE,type,&zq));
    if (quality >= rgbq || quality >= zq) return fail("Packed MSAA quality");
    TRY("Packed MSAA colour", IDirect3DDevice9_CreateRenderTarget(dev,SIDE,SIDE,
        D3DFMT_R5G6B5,type,quality,FALSE,&target,NULL));
    TRY("Packed MSAA depth", IDirect3DDevice9_CreateDepthStencilSurface(dev,SIDE,SIDE,
        z,type,quality,FALSE,&depth,NULL));
    TRY("Resolve texture", IDirect3DDevice9_CreateTexture(dev,SIDE,SIDE,1,D3DUSAGE_RENDERTARGET,
        D3DFMT_R5G6B5,D3DPOOL_DEFAULT,&rt_texture,NULL));
    TRY("Resolve surface", IDirect3DTexture9_GetSurfaceLevel(rt_texture,0,&plain));
    TRY("Resolve staging", IDirect3DDevice9_CreateOffscreenPlainSurface(dev,SIDE,SIDE,
        D3DFMT_R5G6B5,D3DPOOL_SYSTEMMEM,&readback,NULL));
    if (!square_size(target,SIDE,SIDE)) return FALSE;
    TRY("Attach packed Z", IDirect3DDevice9_SetDepthStencilSurface(dev,depth));
    DWORD clear = D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | (z == D3DFMT_D24S8 ? D3DCLEAR_STENCIL : 0);
    TRY("Clear packed samples", IDirect3DDevice9_Clear(dev,0,NULL,clear,0xff0000ff,1,0));
#define MS565(k,v) TRY("Packed MSAA " #k, IDirect3DDevice9_SetRenderState(dev,D3DRS_##k,v))
    MS565(ZENABLE,D3DZB_TRUE);
    MS565(ZWRITEENABLE,TRUE);
    MS565(ZFUNC,D3DCMP_LESS);
    unsigned n = (unsigned)type; // NONMASKABLE paints every sample, irrespective of its quality.
    MS565(MULTISAMPLEMASK,n == 1 ? ~0u : 1u << (n-1));
    if (!square_quad(0,0,64,64,.25f,0xffffffff)) return FALSE;
    MS565(MULTISAMPLEMASK,~0u);
    if (!square_quad(64,0,64,64,.375f,0xffffff00) || !pairaa_resolve(n,FALSE)) return FALSE;
    RECT fill = {0,64,64,128};
    TRY("Fill all packed samples", IDirect3DDevice9_ColorFill(dev,target,&fill,0xff00ff00));
    if (!square_size(target,SIDE,SIDE)) return FALSE;
    TRY("Restore packed Z", IDirect3DDevice9_SetDepthStencilSurface(dev,depth));
    if (!square_quad(0,0,128,64,.5f,0xffff0000) || !pairaa_resolve(n,TRUE)) return FALSE;
    if (display) {
        MS565(ZENABLE,D3DZB_FALSE);
        TRY("Packed MSAA source", IDirect3DDevice9_SetTexture(dev,0,(IDirect3DBaseTexture9 *)rt_texture));
        TRY("Packed MSAA filter", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAGFILTER,D3DTEXF_POINT));
        if (!square_quad(0,0,width,height,.5f,0xffffffff)) return FALSE;
        TRY("Release packed sampler", IDirect3DDevice9_SetTexture(dev,0,NULL));
        if (!pairaa_check(back,n,TRUE)) return FALSE;
        TRY("Present packed MSAA", IDirect3DDevice9_Present(dev,NULL,NULL,NULL,NULL));
        ++frames;
    }
#undef MS565
    release_surfaces();
    return TRUE;
}

static BOOL pairaa_mode(IDirect3D9 *api)
{
    static const D3DFORMAT formats[] = {D3DFMT_D16,D3DFMT_D24S8,D3DFMT_D24X8};
    static const D3DMULTISAMPLE_TYPE types[] = {D3DMULTISAMPLE_NONMASKABLE,D3DMULTISAMPLE_NONMASKABLE,
        D3DMULTISAMPLE_2_SAMPLES,D3DMULTISAMPLE_4_SAMPLES,D3DMULTISAMPLE_9_SAMPLES};
    TRY("Packed MSAA back", IDirect3DDevice9_GetBackBuffer(dev,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    TRY("Detach auto depth", IDirect3DDevice9_SetDepthStencilSurface(dev,NULL));
    TRY("Packed MSAA FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    TRY("No culling", IDirect3DDevice9_SetRenderState(dev,D3DRS_CULLMODE,D3DCULL_NONE));
    TRY("No lighting", IDirect3DDevice9_SetRenderState(dev,D3DRS_LIGHTING,FALSE));
    TRY("No dither", IDirect3DDevice9_SetRenderState(dev,D3DRS_DITHERENABLE,FALSE));
    for (unsigned z = 0; z < 3; ++z)
        for (unsigned i = 0; i < 5; ++i)
            if (!pairaa_pass(api,formats[z],types[i],i == 1,z == 2 && i == 4)) return FALSE;
    IDirect3DSurface9_Release(back);
    back = NULL;
    return TRUE;
}
