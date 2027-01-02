// Exercise D3DRS_SRGBWRITEENABLE across the four simultaneous colour
// slots. Keep the clear above the quad and the shader result below it.
// Copyright (c) 2027 shunnag. MIT licence (see LICENSE).
static BOOL mrt_gamma;
enum { GAMMA_READS = 2 * 4 * 4 };

static BOOL gamma_readback(D3DFORMAT format, unsigned slot, BOOL encode)
{
    TRY("Gamma staging", IDirect3DDevice9_CreateOffscreenPlainSurface(dev,64,64,format,
                                                                     D3DPOOL_SYSTEMMEM,&readback,NULL));
    TRY("Gamma read", IDirect3DDevice9_GetRenderTargetData(dev,target,readback));
    D3DLOCKED_RECT r;
    TRY("Gamma lock", IDirect3DSurface9_LockRect(readback,&r,NULL,D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= 256 && !(r.Pitch & 3) && r.Pitch <= 0x7fffffff/64;
    for (unsigned y=0; ok && y<64; ++y) {
        const DWORD *row = (const DWORD *)((const BYTE *)r.pBits + y*r.Pitch);
        if (format == D3DFMT_R32F) {
            // Linear red, including the unconverted Clear byte 32/255.
            expected = y < 32 ? 0x3e008081u : 0x3e800000u;
        } else if (y < 32) {
            expected = encode ? 0x596389bc : 0x59204080;
        } else {
            expected = encode ? 0x8089bce1 : 0x804080bf;
        }
        DWORD mask = format == D3DFMT_X8R8G8B8 ? 0xffffffu : ~0u;
        expected &= mask;
        for (unsigned x=0; x<64; ++x) {
            actual = row[x] & mask;
            if (actual != expected) {
                bad_x = 64*slot + x;
                bad_y = 64*encode + y;
                ok = FALSE;
                break;
            }
        }
    }
    TRY("Gamma unlock", IDirect3DSurface9_UnlockRect(readback));
    if (!ok) return fail("Mixed sRGB and R32F");
    samples += 64*64;
    return TRUE;
}

static BOOL gamma_targets(IDirect3D9 *api, D3DFORMAT display)
{
    const D3DFORMAT formats[] = {D3DFMT_X8R8G8B8, D3DFMT_A8R8G8B8, D3DFMT_R32F, D3DFMT_R32F};
    const float color[] = {.25f,.5f,.75f,.5f};
    typedef struct {float x,y,z,w; DWORD diffuse;} Vertex;
    const Vertex v[] = {{-.5f,31.5f,.5f,1,~0u}, {63.5f,31.5f,.5f,1,~0u},
                        {-.5f,63.5f,.5f,1,~0u}, {63.5f,63.5f,.5f,1,~0u}};
    DWORD code[14] = {D3DPS_VERSION(2,0)};
    unsigned n = 1;
    for (unsigned i=0; i<4; ++i) {
        DWORD usage = D3DUSAGE_RENDERTARGET | (i < 2 ? D3DUSAGE_QUERY_SRGBWRITE : 0);
        TRY("Gamma format", IDirect3D9_CheckDeviceFormat(api,0,D3DDEVTYPE_HAL,display,
                                                          usage,D3DRTYPE_TEXTURE,formats[i]));
        TRY("Gamma texture", IDirect3DDevice9_CreateTexture(dev,64,64,1,D3DUSAGE_RENDERTARGET,
                                                           formats[i],D3DPOOL_DEFAULT,fp_rendered+i,NULL));
        code[n++] = 0x02000001; // mov oCi, c0
        code[n++] = 0x800f0800 + i;
        code[n++] = 0xa0e40000;
    }
    code[n] = D3DPS_END();
    TRY("Gamma back", IDirect3DDevice9_GetBackBuffer(dev,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    TRY("Gamma layout", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    TRY("Gamma shader", IDirect3DDevice9_CreatePixelShader(dev,code,&fp_writer));
    TRY("Gamma writer", IDirect3DDevice9_SetPixelShader(dev,fp_writer));
    TRY("Gamma value", IDirect3DDevice9_SetPixelShaderConstantF(dev,0,color,1));
    for (unsigned first=0; first<4; ++first) for (unsigned encode=0; encode<2; ++encode) {
        for (unsigned k=0; k<4; ++k) {
            TRY("Gamma level", IDirect3DTexture9_GetSurfaceLevel(fp_rendered[(first+k)&3],0,&target));
            TRY("Gamma bind", IDirect3DDevice9_SetRenderTarget(dev,k,target));
            release_surfaces();
        }
        TRY("Gamma switch", IDirect3DDevice9_SetRenderState(dev,D3DRS_SRGBWRITEENABLE,encode));
        TRY("Gamma clear", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,
                                                  0x59204080,1,0));
        TRY("Gamma begin", IDirect3DDevice9_BeginScene(dev));
        TRY("Gamma quad", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,v,sizeof *v));
        TRY("Gamma end", IDirect3DDevice9_EndScene(dev));
        for (unsigned k=1; k<4; ++k)
            TRY("Gamma unbind", IDirect3DDevice9_SetRenderTarget(dev,k,NULL));
        TRY("Gamma restore", IDirect3DDevice9_SetRenderTarget(dev,0,back));
        for (unsigned k=0; k<4; ++k) {
            unsigned i = (first+k)&3;
            TRY("Gamma result", IDirect3DTexture9_GetSurfaceLevel(fp_rendered[i],0,&target));
            if (!gamma_readback(formats[i],k,encode)) return FALSE;
            release_surfaces();
        }
    }
    TRY("Gamma linear", IDirect3DDevice9_SetRenderState(dev,D3DRS_SRGBWRITEENABLE,FALSE));
    TRY("Gamma detach", IDirect3DDevice9_SetPixelShader(dev,NULL));
    release_fp_targets();
    IDirect3DSurface9_Release(back);
    back = NULL;
    return TRUE;
}
