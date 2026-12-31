// A two-pixel-wide triangle with fractional edges. Red is interpolated
// at the centre, green uses _centroid and blue uses implicit COLOR0.
// Compare resolved pixels using independent sixteenth-pixel arithmetic.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL centroid_test;
static IDirect3DVertexDeclaration9 *centroid_decl;
static IDirect3DVertexShader9 *centroid_vs[2];
static IDirect3DPixelShader9 *centroid_ps[2];

static void release_centroid(void)
{
    if (centroid_decl) IDirect3DVertexDeclaration9_Release(centroid_decl);
    for (unsigned j=0; j<2; ++j) {
        if (centroid_vs[j]) IDirect3DVertexShader9_Release(centroid_vs[j]);
        if (centroid_ps[j]) IDirect3DPixelShader9_Release(centroid_ps[j]);
    }
}

static BOOL centroid_inside(int x, int y)
{
    return x >= 0 && y >= 0 && x*32+y < 64*16;
}

static unsigned centroid_rgb(int x, int y, unsigned mask)
{
    static const int dx[] = {4,-4,-2,6,-6,2}, dy[] = {4,-4,-6,-2,2,6};
    x = (x-32)*16-1;
    y = (y-16)*16-1;
    unsigned k = aa_count == 2 ? 0 : 2, written = 0;
    int tap = x;
    for (unsigned i=0; i<aa_count; ++i) if (mask & (1u<<i)) {
        if (!centroid_inside(x+dx[k+i],y+dy[k+i])) continue;
        if (!written && (mask != ~0u || !centroid_inside(x,y))) tap += dx[k+i];
        ++written;
    }
    if (!written) return 0;
    unsigned center = x < 0 ? 0 : (unsigned)(255*x+16)/32;
    unsigned inner = (unsigned)(255*tap+16)/32;
    center = (written*center+aa_count/2)/aa_count;
    inner = (written*inner+aa_count/2)/aa_count;
    return (center<<16) | (inner*257);
}

static BOOL centroid_pass(unsigned sm3, unsigned mask)
{
    static const D3DVERTEXELEMENT9 input[] = {
        {0,0,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
        {0,16,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_TEXCOORD,0},
        D3DDECL_END()
    };
    static const DWORD v2[] = {
        D3DVS_VERSION(2,0),
        0x0200001f,0x80000000,0x900f0000, 0x0200001f,0x80000005,0x900f0001,
        0x02000001,0xc00f0000,0x90e40000, 0x02000001,0xd00f0000,0x90e40001,
        0x02000001,0xe00f0000,0x90e40001, 0x02000001,0xe00f0001,0x90e40001, D3DVS_END()
    };
    static const DWORD p2[] = {
        D3DPS_VERSION(2,0),
        0x0200001f,0x80000000,0xb00f0000, 0x0200001f,0x80000000,0xb04f0001,
        0x0200001f,0x80000000,0x900f0000,
        0x02000001,0x800f0000,0xb0e40000, 0x02000001,0x80020000,0xb0e40001,
        0x02000001,0x80040000,0x90e40000, 0x02000001,0x800f0800,0x80e40000, D3DPS_END()
    };
    static const DWORD v3[] = {
        D3DVS_VERSION(3,0),
        0x0200001f,0x80000000,0x900f0000, 0x0200001f,0x80000005,0x900f0001,
        0x0200001f,0x80000000,0xe00f0000, 0x0200001f,0x8000000a,0xe00f0001,
        0x0200001f,0x80000005,0xe00f0002, 0x0200001f,0x80010005,0xe00f0003,
        0x02000001,0xe00f0000,0x90e40000, 0x02000001,0xe00f0001,0x90e40001,
        0x02000001,0xe00f0002,0x90e40001, 0x02000001,0xe00f0003,0x90e40001, D3DVS_END()
    };
    static const DWORD p3[] = {
        D3DPS_VERSION(3,0),
        0x0200001f,0x80000005,0x900f0004, 0x0200001f,0x80010005,0x904f0009,
        0x0200001f,0x8000000a,0x900f0006,
        0x02000001,0x800f0000,0x90e40004, 0x02000001,0x80020000,0x90e40009,
        0x02000001,0x80040000,0x90e40006, 0x02000001,0x800f0800,0x80e40000, D3DPS_END()
    };
    if (!centroid_decl)
        TRY("Centroid declaration", IDirect3DDevice9_CreateVertexDeclaration(dev,input,&centroid_decl));
    if (!centroid_vs[sm3])
        TRY("Centroid VS", IDirect3DDevice9_CreateVertexShader(dev,sm3 ? v3 : v2,&centroid_vs[sm3]));
    if (!centroid_ps[sm3])
        TRY("Centroid PS", IDirect3DDevice9_CreatePixelShader(dev,sm3 ? p3 : p2,&centroid_ps[sm3]));
    D3DFORMAT format = D3DFMT_X8R8G8B8;
    TRY("Centroid target", IDirect3DDevice9_CreateRenderTarget(dev,SIDE,SIDE,format,aa_count,0,FALSE,&target,NULL));
    TRY("Centroid resolve", IDirect3DDevice9_CreateRenderTarget(dev,SIDE,SIDE,format,0,0,FALSE,&plain,NULL));
    TRY("Centroid copy", IDirect3DDevice9_CreateOffscreenPlainSurface(dev,SIDE,SIDE,format,D3DPOOL_SYSTEMMEM,&readback,NULL));
    TRY("Centroid bind", IDirect3DDevice9_SetRenderTarget(dev,0,target));
    TRY("Centroid clear", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET,0,1.f,0));
    TRY("Centroid mask", IDirect3DDevice9_SetRenderState(dev,D3DRS_MULTISAMPLEMASK,mask));
    TRY("Centroid layout", IDirect3DDevice9_SetVertexDeclaration(dev,centroid_decl));
    TRY("Set centroid VS", IDirect3DDevice9_SetVertexShader(dev,centroid_vs[sm3]));
    TRY("Set centroid PS", IDirect3DDevice9_SetPixelShader(dev,centroid_ps[sm3]));
    const float x = 32.0625f/64.f-1, y = 1-16.0625f/64.f;
    const float v[3][8] = {
        {x,y,.25f,1, 0,0,0,1}, {x+2/64.f,y,.25f,1, 1,1,1,1}, {x,y-1,.25f,1, 0,0,0,1}
    };
    TRY("Centroid begin", IDirect3DDevice9_BeginScene(dev));
    TRY("Centroid triangle", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLELIST,1,v,sizeof v[0]));
    TRY("Centroid finish", IDirect3DDevice9_EndScene(dev));
    TRY("Centroid unbind", IDirect3DDevice9_SetRenderTarget(dev,0,back));
    TRY("Centroid stretch", IDirect3DDevice9_StretchRect(dev,target,NULL,plain,NULL,D3DTEXF_NONE));
    TRY("Read centroid", IDirect3DDevice9_GetRenderTargetData(dev,plain,readback));
    D3DLOCKED_RECT r;
    TRY("Lock centroid", IDirect3DSurface9_LockRect(readback,&r,NULL,D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= SIDE*4 && !(r.Pitch & 3) && r.Pitch <= 0x7fffffff/SIDE;
    for (aa_y=0; ok && aa_y<SIDE; ++aa_y) {
        const DWORD *row = (const DWORD *)((const BYTE *)r.pBits + aa_y*r.Pitch);
        for (aa_x=0; aa_x<SIDE; ++aa_x) {
            expected = centroid_rgb(aa_x,aa_y,mask);
            actual = row[aa_x]&0xffffff;
            if (expected != actual) {
                IDirect3DSurface9_UnlockRect(readback);
                return aa_error(sm3 ? "Centroid ps_3_0" : "Centroid ps_2_0");
            }
            ++samples;
        }
    }
    TRY("Unlock centroid", IDirect3DSurface9_UnlockRect(readback));
    if (!ok) return aa_error("Centroid pitch");
    ++aa_frames;
    release_surfaces();
    return TRUE;
}
