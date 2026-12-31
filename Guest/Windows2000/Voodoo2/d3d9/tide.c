/* Tide: interactive Direct3D 9.0c test for the Windows 2000 HAL.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

static const char demo_name[] = "Tide";
static const char *const labels[] = {"","Sea","Height","Normals","Wire"};
enum { step = 64, needs_vertex_texture = 1 };
#include "viewer.inc"
#include "coast.inc"

static IDirect3DVertexDeclaration9 *layout;
static IDirect3DVertexBuffer9 *grid;
static IDirect3DIndexBuffer9 *faces;
static IDirect3DTexture9 *wave, *slope, *coastline;
static IDirect3DVertexShader9 *vertex[2];
static IDirect3DPixelShader9 *pixel[5];
static __typeof__(&D3DXCompileShader) compile;

static BOOL shader(const char *entry, unsigned slot, BOOL vs)
{
    static const char source[] = {
#embed "tide.hlsl"
    };
    ID3DXBuffer *code = NULL, *errors = NULL;
    stage = entry;
    hr = compile(source, sizeof(source), NULL, NULL, entry, vs ? "vs_3_0" : "ps_3_0",
                 0, &code, &errors, NULL);
    if (errors) {
        if (FAILED(hr)) MessageBoxA(window, ID3DXBuffer_GetBufferPointer(errors), entry, MB_ICONERROR);
        ID3DXBuffer_Release(errors);
    }
    if (SUCCEEDED(hr) && code) {
        const DWORD *tokens = ID3DXBuffer_GetBufferPointer(code);
        hr = vs ? IDirect3DDevice9_CreateVertexShader(dev, tokens, vertex + slot) :
                  IDirect3DDevice9_CreatePixelShader(dev, tokens, pixel + slot);
    } else if (SUCCEEDED(hr)) hr = E_FAIL;
    if (code) ID3DXBuffer_Release(code);
    return SUCCEEDED(hr);
}

static BOOL texture(IDirect3DTexture9 **out, int w, int h, D3DPOOL pool)
{
    D3DLOCKED_RECT lock;
    SET(CreateTexture, w,h,1,0,D3DFMT_A8R8G8B8,pool,out,NULL);
    TRY("Lock texture", IDirect3DTexture9_LockRect(*out,0,&lock,NULL,0));
    for (int y=0; y<h; ++y) {
        DWORD *line = (DWORD *)((BYTE *)lock.pBits + y*lock.Pitch);
        for (int x=0; x<w; ++x)
            line[x] = w == TILE ? texel(x,y) : coast(x,y);
    }
    TRY("Unlock texture", IDirect3DTexture9_UnlockRect(*out,0));
    return TRUE;
}

enum { NX = 48, NY = 36, COUNT = (NX+1)*(NY+1), TRIS = NX*NY*2 };
typedef struct { float x, z; } Point;
static BOOL mesh(void)
{
    static const D3DVERTEXELEMENT9 elements[] = {
        {0,0,D3DDECLTYPE_FLOAT2,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
        D3DDECL_END()
    };
    DWORD usage = D3DUSAGE_WRITEONLY | (software ? D3DUSAGE_SOFTWAREPROCESSING : 0);
    SET(CreateVertexDeclaration, elements, &layout);
    SET(CreateVertexBuffer, COUNT*sizeof(Point),usage,0,D3DPOOL_MANAGED,&grid,NULL);
    SET(CreateIndexBuffer, TRIS*3*sizeof(WORD),usage,D3DFMT_INDEX16,D3DPOOL_MANAGED,&faces,NULL);
    Point *p;
    TRY("Lock grid", IDirect3DVertexBuffer9_Lock(grid,0,0,(void **)&p,0));
    for (int y=0; y<=NY; ++y) {
        // Equal steps in reciprocal depth keep the foreground well sampled.
        float z = 1.0f / (1.14f - y*(1.13f/NY));
        for (int x=0; x<=NX; ++x)
            *p++ = (Point){(x*(2.04f/NX)-1.02f)*z,z};
    }
    TRY("Unlock grid", IDirect3DVertexBuffer9_Unlock(grid));
    WORD *i;
    TRY("Lock indices", IDirect3DIndexBuffer9_Lock(faces,0,0,(void **)&i,0));
    for (int y=0; y<NY; ++y)
        for (int x=0; x<NX; ++x) {
            unsigned k = y*(NX+1) + x;
            *i++ = k; *i++ = k+NX+1; *i++ = k+1;
            *i++ = k+1; *i++ = k+NX+1; *i++ = k+NX+2;
        }
    TRY("Unlock indices", IDirect3DIndexBuffer9_Unlock(faces));
    return TRUE;
}

static BOOL setup_scene(HMODULE d3dx)
{
    compile = (__typeof__(compile))(void *)GetProcAddress(d3dx,"D3DXCompileShader");
    if (!compile) TRY("System d3dx9_42.dll", D3DERR_NOTAVAILABLE);
    make_field();
    return shader("skyVS",0,TRUE) && shader("seaVS",1,TRUE) && shader("skyPS",0,FALSE) &&
           shader("seaPS",1,FALSE) && shader("heightPS",2,FALSE) &&
           shader("normalPS",3,FALSE) && shader("meshPS",4,FALSE) &&
           texture(&wave,TILE,TILE,software ? D3DPOOL_SCRATCH : D3DPOOL_MANAGED) &&
           texture(&slope,TILE,TILE,D3DPOOL_MANAGED) &&
           texture(&coastline,SKY_W,SKY_H,D3DPOOL_MANAGED) && mesh();
}

static BOOL bind(DWORD unit, IDirect3DTexture9 *image, DWORD filter, DWORD address)
{
    SET(SetTexture,unit,(IDirect3DBaseTexture9 *)image);
    SET(SetSamplerState,unit,D3DSAMP_MINFILTER,filter);
    SET(SetSamplerState,unit,D3DSAMP_MAGFILTER,filter);
    SET(SetSamplerState,unit,D3DSAMP_ADDRESSU,address);
    SET(SetSamplerState,unit,D3DSAMP_ADDRESSV,address);
    return TRUE;
}

static BOOL paint(void)
{
    static const Point quad[] = {{-1,1},{1,1},{-1,-1},{1,-1}};
    float t = (ticks & 65535) * (1.0f/65536);
    const float phase[] = {t, 3*t, -2*t, 5*t};
    SET(SetRenderState,D3DRS_CULLMODE,D3DCULL_NONE);
    SET(SetRenderState,D3DRS_FILLMODE,D3DFILL_SOLID);
    SET(SetRenderState,D3DRS_ZENABLE,D3DZB_TRUE);
    SET(SetRenderState,D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    SET(SetVertexDeclaration,layout);
    if (!bind(1,coastline,D3DTEXF_LINEAR,D3DTADDRESS_CLAMP) ||
        !bind(0,slope,D3DTEXF_LINEAR,D3DTADDRESS_WRAP) ||
        !bind(D3DVERTEXTEXTURESAMPLER0,wave,D3DTEXF_LINEAR,D3DTADDRESS_WRAP)) return FALSE;
    SET(Clear,0,NULL,D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,0xff132637,1,0);
    SET(SetVertexShader,vertex[0]);
    SET(SetPixelShader,pixel[0]);
    SET(DrawPrimitiveUP,D3DPT_TRIANGLESTRIP,2,quad,sizeof(Point));
    // DrawPrimitiveUP clears stream 0 on return.
    SET(SetStreamSource,0,grid,0,sizeof(Point));
    SET(SetIndices,faces);
    SET(SetVertexShader,vertex[1]);
    SET(SetVertexShaderConstantF,0,phase,1);
    SET(SetPixelShader,pixel[mode]);
    if (mode == 4) SET(SetRenderState,D3DRS_FILLMODE,D3DFILL_WIREFRAME);
    SET(DrawIndexedPrimitive,D3DPT_TRIANGLELIST,0,0,COUNT,0,TRIS);
    return TRUE;
}

static BOOL reset_device(void)
{
    SET(Reset,presentation());
    return TRUE;
}

static void release_scene(void)
{
    if (faces) IDirect3DIndexBuffer9_Release(faces);
    if (grid) IDirect3DVertexBuffer9_Release(grid);
    if (layout) IDirect3DVertexDeclaration9_Release(layout);
    if (wave) IDirect3DTexture9_Release(wave);
    if (slope) IDirect3DTexture9_Release(slope);
    if (coastline) IDirect3DTexture9_Release(coastline);
    for (unsigned i=0; i<5; ++i) if (pixel[i]) IDirect3DPixelShader9_Release(pixel[i]);
    for (unsigned i=0; i<2; ++i) if (vertex[i]) IDirect3DVertexShader9_Release(vertex[i]);
}
