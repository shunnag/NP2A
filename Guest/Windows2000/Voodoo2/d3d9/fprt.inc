// Render signed, out-of-range values to the actual HAL texture, read
// back every channel, then sample the same texture in the next passes.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DTexture9 *fp_rendered[6];
static IDirect3DPixelShader9 *fp_writer;

static void release_fp_targets(void)
{
    for (unsigned i = 0; i < 6; ++i) if (fp_rendered[i]) {
        IDirect3DTexture9_Release(fp_rendered[i]);
        fp_rendered[i] = NULL;
    }
    if (fp_writer) IDirect3DPixelShader9_Release(fp_writer);
    fp_writer = NULL;
}

static BOOL check_fp_target(D3DFORMAT format, unsigned index)
{
    static const WORD half[2][4] = {{0xb800,0x3e00,0x3400,0x3a00},{0x3e00,0xb800,0x3a00,0xb400}};
    static const DWORD full[2][4] = {{0xbf000000,0x3fc00000,0x3e800000,0x3f400000},
                                     {0x3fc00000,0xbf000000,0x3f400000,0xbe800000}};
    unsigned channels = 1u << (index % 3), size = index < 3 ? 2 : 4;
    TRY("FP staging", IDirect3DDevice9_CreateOffscreenPlainSurface(dev,64,64,format,
                                                                   D3DPOOL_SYSTEMMEM,&readback,NULL));
    TRY("Read FP target", IDirect3DDevice9_GetRenderTargetData(dev,target,readback));
    D3DLOCKED_RECT r;
    TRY("Lock FP target", IDirect3DSurface9_LockRect(readback,&r,NULL,D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(64*channels*size) && !(r.Pitch & 3) && r.Pitch <= 0x7fffffff/64;
    for (unsigned y = 0; y < 64 && ok; ++y) {
        const BYTE *row = (const BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < 64 && ok; ++x) {
            for (unsigned k = 0; k < channels; ++k) {
                unsigned n = x*channels + k;
                expected = y < 32 ? 0 : size == 2 ? half[x/32][k] : full[x/32][k];
                actual = size == 2 ? ((const WORD *)row)[n] : ((const DWORD *)row)[n];
                if (actual != expected) {
                    bad_x = index*64 + x;
                    bad_y = k*64 + y;
                    ok = FALSE;
                    break;
                }
            }
        }
    }
    TRY("Unlock FP target", IDirect3DSurface9_UnlockRect(readback));
    if (!ok) return fail("FP target bits");
    samples += 64*64;
    return TRUE;
}

// Make one draw per strip and output as in /fprt. For /fpmrt the
// first pass writes all slots, and each later pass must preserve the
// earlier ones even though the shader supplies the opposite colour.
static BOOL fp_group(const unsigned *order, unsigned count)
{
    static const D3DRENDERSTATETYPE masks[] = {
        D3DRS_COLORWRITEENABLE, D3DRS_COLORWRITEENABLE1, D3DRS_COLORWRITEENABLE2, D3DRS_COLORWRITEENABLE3
    };
    static const float values[2][4] = {{-.5f,1.5f,.25f,.75f},{1.5f,-.5f,.75f,-.25f}};
    DWORD code[14] = {D3DPS_VERSION(2,0)};
    unsigned n = 1;
    for (unsigned k = 0; k < count; ++k) {
        TRY("FP surface", IDirect3DTexture9_GetSurfaceLevel(fp_rendered[order[k]],0,&target));
        TRY("Bind FP target", IDirect3DDevice9_SetRenderTarget(dev,k,target));
        release_surfaces();
        code[n++] = 0x02000001; // mov oCk, ck
        code[n++] = 0x800f0800 + k;
        code[n++] = 0xa0e40000 + k;
    }
    code[n] = D3DPS_END();
    TRY("FP writer", IDirect3DDevice9_CreatePixelShader(dev,code,&fp_writer));
    TRY("Clear FP", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,0,1,0));
    TRY("Set FP writer", IDirect3DDevice9_SetPixelShader(dev,fp_writer));
    TRY("Begin FP", IDirect3DDevice9_BeginScene(dev));
    for (unsigned pass = 0; pass < count; ++pass) {
        if (pass) TRY("Mask FP", IDirect3DDevice9_SetRenderState(dev,masks[pass-1],0));
        for (unsigned j = 0; j < 2; ++j) {
            typedef struct { float x,y,z,w; DWORD diffuse; } Vertex;
            // The device uses D3DCMP_LESS with depth writes. Later
            // passes must reach the colour masks at the same pixels.
            float z = .5f - pass*.0625f;
            Vertex v[4];
            for (unsigned k = 0; k < 4; ++k)
                v[k] = (Vertex){32*(j+(k&1))-.5f,32*(1+(k>>1))-.5f,z,1,~0u};
            for (unsigned k = 0; k < count; ++k)
                TRY("FP output", IDirect3DDevice9_SetPixelShaderConstantF(dev,k,values[k == pass ? j : 1-j],1));
            TRY("Draw FP", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,v,sizeof *v));
        }
    }
    TRY("End FP", IDirect3DDevice9_EndScene(dev));
    TRY("Clear FP writer", IDirect3DDevice9_SetPixelShader(dev,NULL));
    IDirect3DPixelShader9_Release(fp_writer);
    fp_writer = NULL;
    for (unsigned k = 1; k < count; ++k) {
        TRY("Restore FP mask", IDirect3DDevice9_SetRenderState(dev,masks[k-1],15));
        TRY("Unbind FP", IDirect3DDevice9_SetRenderTarget(dev,k,NULL));
    }
    TRY("Restore FP back", IDirect3DDevice9_SetRenderTarget(dev,0,back));
    for (unsigned k = 0; k < count; ++k) {
        unsigned i = order[k];
        TRY("FP result", IDirect3DTexture9_GetSurfaceLevel(fp_rendered[i],0,&target));
        if (unorm_rt ? !check_unorm_target(i) : !check_fp_target(D3DFMT_R16F+i,i)) return FALSE;
        release_surfaces();
    }
    return TRUE;
}

static BOOL fp_targets_pass(void)
{
    // R16F / RG16F / RGBA16F / RGBA32F (16,32,64,128 bits), then RG32F / R32F.
    static const unsigned order[] = {0,1,2,5,4,3};
    TRY("FP back", IDirect3DDevice9_GetBackBuffer(dev,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    TRY("FP layout", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW | D3DFVF_DIFFUSE));
    for (unsigned i = 0; i < (unorm_rt ? 4u : 6u); ++i) {
        D3DFORMAT f = unorm_rt ? unorm_formats[i] : D3DFMT_R16F+i;
        TRY("RT texture", IDirect3DDevice9_CreateTexture(dev,64,64,1,D3DUSAGE_RENDERTARGET,
                                                        f,D3DPOOL_DEFAULT,fp_rendered+i,NULL));
    }
    if (unorm_rt) {
        static const unsigned targets[] = {0,1,2,3};
        if (!fp_group(targets,4)) return FALSE;
    } else if (fpmrt) {
        if (!fp_group(order,4) || !fp_group(order+4,2)) return FALSE;
    } else {
        for (unsigned i = 0; i < 6; ++i) if (!fp_group(&i,1)) return FALSE;
    }
    IDirect3DSurface9_Release(back);
    back = NULL;
    return TRUE;
}
