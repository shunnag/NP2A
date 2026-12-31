/* Relief. Interactive Direct3D 9.0c parallax and shadow test.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

static const char demo_name[] = "Relief";
static const char *const labels[] = {"","Shadow","Relief","Offset","Normal"};
enum { step = 512, needs_vertex_texture = 0 };
#include "viewer.inc"
#include "lacquer.inc"

static IDirect3DTexture9 *ink, *field;
static IDirect3DVertexDeclaration9 *layout;
static ID3DXEffect *fx;
static BOOL lost;
#define FX(method, ...) TRY(#method, fx->lpVtbl->method(fx __VA_OPT__(,) __VA_ARGS__))

static BOOL texture(IDirect3DTexture9 **out, BOOL profile)
{
    D3DLOCKED_RECT r;
    SET(CreateTexture,side,side,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,out,NULL);
    TRY("Lock",IDirect3DTexture9_LockRect(*out,0,&r,NULL,0));
    for (int y=0; y<side; ++y) {
        DWORD *line = (DWORD *)((BYTE *)r.pBits + y*r.Pitch);
        for (int x=0; x<side; ++x)
            line[x] = profile ? profile_texel(x,y) : pigment[y][x];
    }
    TRY("Unlock",IDirect3DTexture9_UnlockRect(*out,0));
    return TRUE;
}

static BOOL setup_scene(HMODULE d3dx)
{
    static const char source[] = {
#embed "relief.fx"
    };
    static const D3DVERTEXELEMENT9 elements[] = {
        {0,0,D3DDECLTYPE_FLOAT2,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
        D3DDECL_END()
    };
    __typeof__(&D3DXCreateEffect) create =
        (__typeof__(&D3DXCreateEffect))(void *)GetProcAddress(d3dx,"D3DXCreateEffect");
    if (!create) TRY("D3DXCreateEffect",D3DERR_NOTAVAILABLE);
    ID3DXBuffer *errors = NULL;
    HRESULT compiled = create(dev,source,sizeof(source),NULL,NULL,D3DXSHADER_NO_PRESHADER,
                              NULL,&fx,&errors);
    if (errors) {
        if (FAILED(compiled))
            MessageBoxA(window,ID3DXBuffer_GetBufferPointer(errors),"Relief",MB_ICONERROR);
        ID3DXBuffer_Release(errors);
    }
    TRY("Compile effect",compiled);
    SET(CreateVertexDeclaration,elements,&layout);
    make_badge();
    if (!texture(&ink,FALSE) || !texture(&field,TRUE)) return FALSE;
    FX(SetTexture,"enamel",(IDirect3DBaseTexture9 *)ink);
    FX(SetTexture,"profile",(IDirect3DBaseTexture9 *)field);
    return TRUE;
}

static BOOL reset_device(void)
{
    if (!lost) {
        FX(OnLostDevice);
        lost = TRUE;
    }
    SET(Reset,presentation());
    FX(OnResetDevice);
    lost = FALSE;
    return TRUE;
}

// One smooth sweep every 8192 ms. Stepping back restores the exact constants.
static float swing(unsigned time)
{
    int x = (int)(time & 8191) - 4096;
    float a = (x < 0 ? -x : x) * (1.f/2048) - 1;
    return a * (1.5f - .5f*a*a);
}

static BOOL paint(void)
{
    static const float quad[][2] = {{-1,1},{1,1},{-1,-1},{1,-1}};
    static const char *const techniques[] = {"","Cast","Relief","Offset","Normal"};
    D3DXVECTOR4 eye = { .83f*swing(ticks+768), .38f*swing(ticks-1176), 1, 0 };
    D3DXVECTOR4 lamp = { -.94f*swing(ticks-512), -.72f, .65f, 0 };
    SET(SetVertexDeclaration,layout);
    SET(SetRenderState,D3DRS_ZENABLE,D3DZB_FALSE);
    SET(SetRenderState,D3DRS_CULLMODE,D3DCULL_NONE);
    SET(Clear,0,NULL,D3DCLEAR_TARGET,0xff111722,1,0);
    FX(SetTechnique,techniques[mode]);
    FX(SetVector,"eye",&eye);
    FX(SetVector,"lamp",&lamp);
    UINT count = 0;
    FX(Begin,&count,0);
    HRESULT pass = count == 1 ? fx->lpVtbl->BeginPass(fx,0) : E_FAIL;
    HRESULT draw = S_OK, end = S_OK;
    if (SUCCEEDED(pass)) {
        draw = IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,quad,sizeof(quad[0]));
        end = fx->lpVtbl->EndPass(fx);
    }
    HRESULT finish = fx->lpVtbl->End(fx);
    TRY("Begin pass",pass);
    TRY("Draw",draw);
    TRY("End pass",end);
    TRY("Finish",finish);
    return TRUE;
}

static void release_scene(void)
{
    if (fx) fx->lpVtbl->Release(fx);
    if (ink) IDirect3DTexture9_Release(ink);
    if (field) IDirect3DTexture9_Release(field);
    if (layout) IDirect3DVertexDeclaration9_Release(layout);
}
