// Retain two directional shadow maps and six point-light faces at once.
// Read after the last write, then sample them into a 4 by 2 contact sheet.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL shadow_test, pcf_vs_test;
static IDirect3DVertexDeclaration9 *pcf_decl;
static IDirect3DVertexShader9 *pcf_vs;
static IDirect3DTexture9 *shadow_map[2];
static IDirect3DCubeTexture9 *shadow_cube;
static IDirect3DSurface9 *shadow_cube_z;
static IDirect3DPixelShader9 *shadow_write, *shadow_read[2], *pcf_reader[4];

static void shadow_release(void)
{
    for (unsigned i = 0; i < 2; ++i) {
        if (shadow_map[i]) IDirect3DTexture9_Release(shadow_map[i]);
        if (shadow_read[i]) IDirect3DPixelShader9_Release(shadow_read[i]);
        shadow_map[i] = NULL;
        shadow_read[i] = NULL;
    }
    for (unsigned i = 1; i < 4; ++i) {
        if (pcf_reader[i]) IDirect3DPixelShader9_Release(pcf_reader[i]);
        pcf_reader[i] = NULL;
    }
    if (pcf_vs) IDirect3DVertexShader9_Release(pcf_vs);
    if (pcf_decl) IDirect3DVertexDeclaration9_Release(pcf_decl);
    pcf_vs = NULL;
    pcf_decl = NULL;
    if (shadow_cube_z) IDirect3DSurface9_Release(shadow_cube_z);
    shadow_cube_z = NULL;
    if (shadow_cube) IDirect3DCubeTexture9_Release(shadow_cube);
    if (shadow_write) IDirect3DPixelShader9_Release(shadow_write);
    shadow_cube = NULL;
    shadow_write = NULL;
}

static BOOL shadow_surface(unsigned face)
{
    if (face < 2) {
        TRY("Shadow map", IDirect3DTexture9_GetSurfaceLevel(shadow_map[face],0,&target));
    } else {
        TRY("Shadow cube face", IDirect3DCubeTexture9_GetCubeMapSurface(shadow_cube,
            (D3DCUBEMAP_FACES)(face-2),0,&target));
    }
    return TRUE;
}

// Alternate the pattern on Reset. The two visible depths on each face
// have distinct, exactly representable intensities from 1/16 to 16/16.
static unsigned shadow_level(unsigned face, unsigned quadrant)
{
    return 1 + 2*((face + frames + (software ? 4 : 0)) & 7) + quadrant;
}

static BOOL shadow_draw(unsigned face, IDirect3DSurface9 *z)
{
    unsigned n = face < 2 ? 2048 : 512;
    if (!shadow_surface(face) || !square_size(target,n,n)) return FALSE;
    TRY("Shadow depth", IDirect3DDevice9_SetDepthStencilSurface(dev,z));
    TRY("Clear shadow", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,0,1,0));
    for (unsigned i = 0; i < 3; ++i) {
        // Draw the background, a nearer quadrant and a farther black
        // rectangle which must be rejected everywhere by the depth test.
        unsigned start = i == 1 ? n/2 : 0;
        float color[4] = {i < 2 ? shadow_level(face,i) / 16.f : 0};
        float zvalue = i == 0 ? .5f : i == 1 ? .25f : .75f;
        TRY("Shadow color", IDirect3DDevice9_SetPixelShaderConstantF(dev,0,color,1));
        if (!square_quad(start,start,n-start,n-start,zvalue,0xffffffff)) return FALSE;
    }
    TRY("Unbind shadow depth", IDirect3DDevice9_SetDepthStencilSurface(dev,NULL));
    IDirect3DSurface9_Release(target);
    target = NULL;
    return TRUE;
}

static BOOL shadow_check(IDirect3DSurface9 *s, unsigned face)
{
    BOOL screen = s == back;
    unsigned w = screen ? width : face < 2 ? 2048 : 512;
    unsigned h = screen ? height : w;
    unsigned bytes = screen ? bits/8 : 4;
    D3DLOCKED_RECT r;
    TRY("Lock shadow", IDirect3DSurface9_LockRect(s,&r,NULL,D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(bytes*w) && (unsigned)r.Pitch <= 0x7fffffffu/h;
    for (unsigned y = 0; ok && y < h; ++y) {
        const BYTE *row = (const BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < w; ++x) {
            if (screen) {
                unsigned index = 4*(y/(h/2)) + x/(w/4);
                unsigned level = shadow_level(index, x%(w/4) >= w/8 && y%(h/2) >= h/4);
                expected = pack_pixel(((255*level+8)/16)*0x010101);
                actual = bytes == 2 ? ((const WORD *)row)[x] : ((const DWORD *)row)[x] & 0xffffff;
            } else {
                union { float f; DWORD u; } color = {shadow_level(face,x >= w/2 && y >= h/2) / 16.f};
                expected = color.u;
                actual = ((const DWORD *)row)[x];
            }
            if (actual != expected) {
                bad_x = x;
                bad_y = y;
                ok = FALSE;
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock shadow", IDirect3DSurface9_UnlockRect(s));
    return ok || fail(screen ? "Shadow sampling" : face < 2 ? "Shadow texture" : "Shadow cube");
}

static BOOL shadow_fetch(unsigned face)
{
    unsigned n = face < 2 ? 2048 : 512;
    if (!shadow_surface(face)) return FALSE;
    TRY("Shadow readback", IDirect3DDevice9_CreateOffscreenPlainSurface(dev,n,n,D3DFMT_R32F,
        D3DPOOL_SYSTEMMEM,&readback,NULL));
    TRY("Copy shadow", IDirect3DDevice9_GetRenderTargetData(dev,target,readback));
    if (!shadow_check(readback,face)) return FALSE;
    IDirect3DSurface9_Release(readback);
    IDirect3DSurface9_Release(target);
    readback = target = NULL;
    return TRUE;
}

static BOOL shadow_display(void)
{
    typedef struct { float x,y,z,rhw,u,v,w; } Vertex;
    TRY("Shadow sample FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW|D3DFVF_TEX1|D3DFVF_TEXCOORDSIZE3(0)));
    TRY("Shadow min", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MINFILTER,D3DTEXF_POINT));
    TRY("Shadow mag", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAGFILTER,D3DTEXF_POINT));
    TRY("Shadow screen depth", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,FALSE));
    TRY("Clear shadow display", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET,0,1,0));
    TRY("Begin shadow sampling", IDirect3DDevice9_BeginScene(dev));
    for (unsigned face = 0; face < 8; ++face) {
        IDirect3DBaseTexture9 *image = face < 2 ? (IDirect3DBaseTexture9 *)shadow_map[face] :
                                                (IDirect3DBaseTexture9 *)shadow_cube;
        TRY("Bind shadow", IDirect3DDevice9_SetTexture(dev,0,image));
        TRY("Shadow reader", IDirect3DDevice9_SetPixelShader(dev,shadow_read[face >= 2]));
        Vertex v[4];
        for (unsigned i = 0; i < 4; ++i) {
            float u = i & 1 ? .75f : .25f, t = i >= 2 ? .75f : .25f;
            float a = 2*u-1, b = 2*t-1;
            // Stay inside each cube face, away from the seams.
            const float dir[8][3] = {{u,t,1},{u,t,1},{1,-b,-a},{-1,-b,a},
                                     {a,1,b},{a,-1,-b},{a,-b,1},{-a,-b,-1}};
            v[i] = (Vertex){(face%4+(i&1))*(width/4)-.5f,(face/4+i/2)*(height/2)-.5f,
                            .5f,1,dir[face][0],dir[face][1],dir[face][2]};
        }
        TRY("Shadow tile", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,v,sizeof *v));
    }
    TRY("End shadow sampling", IDirect3DDevice9_EndScene(dev));
    TRY("Unbind shadow", IDirect3DDevice9_SetTexture(dev,0,NULL));
    TRY("Unbind shadow reader", IDirect3DDevice9_SetPixelShader(dev,NULL));
    return shadow_check(back,0);
}

static BOOL shadow_mode(void)
{
    if (!pump(FALSE)) return fail("Cancelled");
    TRY("Shadow back buffer", IDirect3DDevice9_GetBackBuffer(dev,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    TRY("Detach screen depth", IDirect3DDevice9_SetDepthStencilSurface(dev,NULL));
    for (unsigned i = 0; i < 2; ++i) {
        TRY("Create shadow map", IDirect3DDevice9_CreateTexture(dev,2048,2048,1,D3DUSAGE_RENDERTARGET,
            D3DFMT_R32F,D3DPOOL_DEFAULT,&shadow_map[i],NULL));
        const DWORD code[] = {
            D3DPS_VERSION(2,0),
            0x0200001f,0x80000000,0xb0070000, // dcl t0.xyz
            0x0200001f,i ? 0x98000000 : 0x90000000,0xa00f0800, // cube or 2D
            0x03000042,0x800f0000,0xb0e40000,0xa0e40800, // texld r0, t0, s0
            0x02000001,0x800f0001,0x80000000, // mov r1, r0.x
            0x02000001,0x800f0800,0x80e40001,D3DPS_END()
        };
        TRY("Create shadow reader", IDirect3DDevice9_CreatePixelShader(dev,code,&shadow_read[i]));
    }
    TRY("Create shadow depth", IDirect3DDevice9_CreateDepthStencilSurface(dev,2048,2048,D3DFMT_D24S8,
        D3DMULTISAMPLE_NONE,0,FALSE,&depth,NULL));
    TRY("Create shadow cube", IDirect3DDevice9_CreateCubeTexture(dev,512,1,D3DUSAGE_RENDERTARGET,
        D3DFMT_R32F,D3DPOOL_DEFAULT,&shadow_cube,NULL));
    TRY("Create cube depth", IDirect3DDevice9_CreateDepthStencilSurface(dev,512,512,D3DFMT_D24S8,
        D3DMULTISAMPLE_NONE,0,FALSE,&shadow_cube_z,NULL));
    static const DWORD writer[] = {D3DPS_VERSION(2,0),0x02000001,0x800f0800,0xa0e40000,D3DPS_END()};
    TRY("Create shadow writer", IDirect3DDevice9_CreatePixelShader(dev,writer,&shadow_write));
    TRY("Shadow writer", IDirect3DDevice9_SetPixelShader(dev,shadow_write));
    TRY("Shadow FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    TRY("Shadow culling", IDirect3DDevice9_SetRenderState(dev,D3DRS_CULLMODE,D3DCULL_NONE));
    TRY("Shadow lighting", IDirect3DDevice9_SetRenderState(dev,D3DRS_LIGHTING,FALSE));
    TRY("Shadow depth test", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,TRUE));
    TRY("Shadow depth writes", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZWRITEENABLE,TRUE));
    TRY("Shadow less", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZFUNC,D3DCMP_LESS));
    for (unsigned i = 0; i < 8; ++i) {
        unsigned face = (3*i+frames)%8;
        if (!shadow_draw(face,face < 2 ? depth : shadow_cube_z)) return FALSE;
    }
    if (!square_size(back,width,height)) return FALSE;
    for (unsigned i = 0; i < 8; ++i) if (!shadow_fetch(i)) return FALSE;
    if (!shadow_display()) return FALSE;
    TRY("Present shadow", IDirect3DDevice9_Present(dev,NULL,NULL,NULL,NULL));
    ++frames;
    shadow_release();
    release_surfaces();
    IDirect3DSurface9_Release(back);
    back = NULL;
    return TRUE;
}

// Compare the reference depth at each tap before filtering. Use real
// depth writes with colour masked, then unbind the surface before reading.
static BOOL pcf_test, pcf_packed, pcf_fallback, pcf_float, no_pcf_float, pcf_24f, no_pcf_24f, pcf_32, no_pcf_32;
// Three adjacent IEEE binary32 depths that all round to the same D24.
// The fourth quadrant retains the clear value (7/8).
static const float pcf_depths[] = {0x1.fffffep-4f, 0.125f, 0x1.000002p-3f, 0x1.000004p-3f};
// Adjacent 20e4 values around 1/8 in the first two columns,
// then zero and the first two 20e4 subnormals. Test a reference
// strictly between texels too. Only the stored depths get rounded.
static const float z24f_write[2][3] = {
    {0x1.fffffp-4f, .125f, 0x1.00001p-3f}, {0, 0x1p-34f, 0x1p-33f}
};
static const float z24f_read[2][4] = {
    {0x1.fffffp-4f, .125f, 0x1.000002p-3f, 0x1.000012p-3f},
    {0, 0x1p-34f, 3*0x1p-35f, 5*0x1p-35f}
};
// The last two columns write 1/4, 3/4 and 7/4 of a D32 unit.
// Quantization gives 0, 1 and 2. D32F would preserve the fractions.
static const float z32_write[3] = {0x1p-34f, 3*0x1p-34f, 7*0x1p-34f};
static const D3DFORMAT packed_maps[] = {D3DFMT_D15S1, D3DFMT_D24X4S4};

static BOOL pcf_write(unsigned col)
{
    static const D3DFORMAT formats[] = {D3DFMT_D16,D3DFMT_D16_LOCKABLE,D3DFMT_D24X8,D3DFMT_D24S8};
    static const DWORD stencil_bits[] = {0,1,0,15};
    D3DFORMAT format = pcf_32 ? D3DFMT_D32 : pcf_24f ? D3DFMT_D24FS8 :
                       pcf_float ? D3DFMT_D32F_LOCKABLE :
                       pcf_packed ? packed_maps[col / 2] : formats[col];
    TRY("Create PCF texture", IDirect3DDevice9_CreateTexture(dev,width,height,1,D3DUSAGE_DEPTHSTENCIL,
        format,D3DPOOL_DEFAULT,&shadow_map[0],NULL));
    TRY("PCF surface", IDirect3DTexture9_GetSurfaceLevel(shadow_map[0],0,&depth));
    TRY("Bind PCF depth", IDirect3DDevice9_SetDepthStencilSurface(dev,depth));
    TRY("PCF test", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,TRUE));
    TRY("PCF writes", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZWRITEENABLE,TRUE));
    TRY("PCF mask", IDirect3DDevice9_SetRenderState(dev,D3DRS_COLORWRITEENABLE,0));
    TRY("PCF writer FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    TRY("Clear PCF map", IDirect3DDevice9_Clear(dev,0,NULL,
        D3DCLEAR_ZBUFFER | (pcf_24f || pcf_packed || (!pcf_float && !pcf_32 && col == 3) ? D3DCLEAR_STENCIL : 0),0,.875f,
        pcf_24f ? (col & 1 ? 0xff : 0) : pcf_packed ? stencil_bits[col] : 0xe9));
    for (unsigned i = 0; i < 3; ++i) {
        unsigned quadrant = i ^ ((frames + col + software) & 3);
        float z = pcf_32 && col >= 2 ? z32_write[i] : pcf_24f ? z24f_write[col/2][i] :
                  pcf_float || pcf_32 ? pcf_depths[i] : (2*i+1)/8.f;
        if (!square_quad((quadrant&1)*width/2,(quadrant>>1)*height/2,width/2,height/2,z,0xffff0000)) return FALSE;
    }
    TRY("Detach PCF depth", IDirect3DDevice9_SetDepthStencilSurface(dev,NULL));
    IDirect3DSurface9_Release(depth);
    depth = NULL;
    return TRUE;
}

static BOOL pcf_read(unsigned col)
{
    typedef struct { float x,y,z,rhw,u,v,r,q; } Vertex;
    TRY("Disable PCF test", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,FALSE));
    TRY("Disable PCF writes", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZWRITEENABLE,FALSE));
    TRY("Restore PCF mask", IDirect3DDevice9_SetRenderState(dev,D3DRS_COLORWRITEENABLE,15));
    TRY("PCF reader FVF", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW|D3DFVF_TEX1|D3DFVF_TEXCOORDSIZE4(0)));
    TRY("Bind PCF texture", IDirect3DDevice9_SetTexture(dev,0,(IDirect3DBaseTexture9 *)shadow_map[0]));
    TRY("Begin PCF sampling", IDirect3DDevice9_BeginScene(dev));
    for (unsigned row = 0; row < 8; ++row) {
        static const float reference[] = {.25f,.25f,.50f,.75f,.25f,.50f,.75f,.9375f};
        // 1/8 rounds to 4096/32767. Bracket that value so that reading
        // either D15S1 word as a plain D16 changes one of the two rows.
        float z = pcf_float ? pcf_depths[row < 4 ? 1 + (row & 1) : row - 4] : reference[row];
        if (pcf_32) {
            static const unsigned threshold[] = {2,0,1,3,2,3,0,1};
            z = col < 2 ? pcf_depths[threshold[row]] : threshold[row]*0x1p-32f;
        }
        if (pcf_24f) {
            static const unsigned threshold[] = {2,1,2,1,0,3,2,1};
            z = z24f_read[col/2][threshold[row]];
        }
        if (pcf_packed && col < 2 && (row == 4 || row == 5))
            z = row == 4 ? .125003f : .125008f;
        // Sample every format through each reader at both filter settings.
        unsigned reader = (row + col + frames) & 3;
        TRY("PCF stage", IDirect3DDevice9_SetTextureStageState(dev,0,D3DTSS_TEXTURETRANSFORMFLAGS,
            reader < 2 ? D3DTTFF_COUNT4|D3DTTFF_PROJECTED : D3DTTFF_DISABLE));
        TRY("PCF reader", IDirect3DDevice9_SetPixelShader(dev,pcf_reader[reader]));
        DWORD filter = row < 4 ? D3DTEXF_POINT : D3DTEXF_LINEAR;
        TRY("PCF min", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MINFILTER,filter));
        TRY("PCF mag", IDirect3DDevice9_SetSamplerState(dev,0,D3DSAMP_MAGFILTER,filter));
        float u = row < 4 ? (row&1 ? .75f : .25f) : .5f;
        float v = row < 4 ? (row&2 ? .75f : .25f) : .5f;
        float q = row&1 ? .5f : 2.f;
        Vertex vertices[4];
        for (unsigned i = 0; i < 4; ++i)
            vertices[i] = (Vertex){(col+(i&1))*(width/4)-.5f,(row+(i>>1))*(height/8)-.5f,
                                    .5f,1,u*q,v*q,z*q,q};
        TRY("PCF tile", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,vertices,sizeof *vertices));
    }
    TRY("End PCF sampling", IDirect3DDevice9_EndScene(dev));
    TRY("Unbind PCF texture", IDirect3DDevice9_SetTexture(dev,0,NULL));
    TRY("Unbind PCF reader", IDirect3DDevice9_SetPixelShader(dev,NULL));
    TRY("Restore PCF stage", IDirect3DDevice9_SetTextureStageState(dev,0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE));
    IDirect3DTexture9_Release(shadow_map[0]);
    shadow_map[0] = NULL;
    return TRUE;
}

// A sloped plane, viewed with an orthographic camera. The vertex
// program transforms it into light space (w grows from 1 to 2).
// Read D16 and D24 simultaneously, selecting the two outside samplers.
static BOOL pcf_plane(void)
{
    static const D3DVERTEXELEMENT9 input[] = {
        {0,0,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
        D3DDECL_END()
    };
    static const DWORD vs[] = {
        D3DVS_VERSION(3,0),
        0x0200001f,0x80000000,0x900f0000, // dcl_position v0
        0x0200001f,0x80000000,0xe00f0000, // dcl_position o0
        0x0200001f,0x80050005,0xe00f0007, // dcl_texcoord5 o7
        0x02000001,0xe00f0000,0x90e40000, // mov o0, v0
        0x03000009,0xe0010007,0x90e40000,0xa0e40004, // dp4 o7.x, v0, c4
        0x03000009,0xe0020007,0x90e40000,0xa0e40005,
        0x03000009,0xe0040007,0x90e40000,0xa0e40006,
        0x03000009,0xe0080007,0x90e40000,0xa0e40007,D3DVS_END()
    };
    static const DWORD ps[] = {
        D3DPS_VERSION(3,0),
        0x0200001f,0x80050005,0x900f0003, // dcl_texcoord5 v3
        0x0200001f,0x90000000,0xa00f0800,
        0x0200001f,0x90000000,0xa00f080f,
        0x03010042,0x800f0000,0x90e40003,0xa0e40800, // texldp r0, v3, s0
        0x03010042,0x800f0001,0x90e40003,0xa0e4080f, // texldp r1, v3, s15
        0x02000001,0x80020000,0x80e40001, // mov r0.g, r1
        0x03000005,0x80040000,0x80e40000,0x80e40001, // mul r0.b, r0, r1
        0x02000001,0x800f0800,0x80e40000,D3DPS_END()
    };
    static const float plane[][4] = {{-1,1,.5f,1},{1,1,.5f,1},{-1,-1,.5f,1},{1,-1,.5f,1}};
    const float matrix[][4] = {{1,0,0,1},{0,-.625f,0,.625f+1.f/(12*width)},
                              {.5f,-.1875f,0,.8125f+1.f/(16*width)},{.5f,0,0,1.5f}};
    if (!pcf_write(frames&1)) return FALSE;
    shadow_map[1] = shadow_map[0];
    shadow_map[0] = NULL;
    if (!pcf_write(3-(frames&1))) return FALSE;
    TRY("Plane declaration", IDirect3DDevice9_CreateVertexDeclaration(dev,input,&pcf_decl));
    TRY("Plane VS", IDirect3DDevice9_CreateVertexShader(dev,vs,&pcf_vs));
    TRY("Plane PS", IDirect3DDevice9_CreatePixelShader(dev,ps,&pcf_reader[3]));
    TRY("Plane Z", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,FALSE));
    TRY("Plane writes", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZWRITEENABLE,FALSE));
    TRY("Plane mask", IDirect3DDevice9_SetRenderState(dev,D3DRS_COLORWRITEENABLE,15));
    TRY("Plane vertices", IDirect3DDevice9_SetVertexDeclaration(dev,pcf_decl));
    TRY("Plane light", IDirect3DDevice9_SetVertexShaderConstantF(dev,4,matrix[0],4));
    TRY("Bind plane VS", IDirect3DDevice9_SetVertexShader(dev,pcf_vs));
    TRY("Bind plane PS", IDirect3DDevice9_SetPixelShader(dev,pcf_reader[3]));
    for (unsigned i = 0; i < 2; ++i) {
        DWORD s = 15*i;
        TRY("Plane depth", IDirect3DDevice9_SetTexture(dev,s,(IDirect3DBaseTexture9 *)shadow_map[1-i]));
        TRY("Plane min", IDirect3DDevice9_SetSamplerState(dev,s,D3DSAMP_MINFILTER,D3DTEXF_POINT));
        TRY("Plane mag", IDirect3DDevice9_SetSamplerState(dev,s,D3DSAMP_MAGFILTER,D3DTEXF_POINT));
        TRY("Plane clamp U", IDirect3DDevice9_SetSamplerState(dev,s,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP));
        TRY("Plane clamp V", IDirect3DDevice9_SetSamplerState(dev,s,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP));
    }
    TRY("Begin plane", IDirect3DDevice9_BeginScene(dev));
    TRY("Draw plane", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,plane,sizeof plane[0]));
    TRY("End plane", IDirect3DDevice9_EndScene(dev));
    TRY("Unbind plane D16", IDirect3DDevice9_SetTexture(dev,0,NULL));
    TRY("Unbind plane D24", IDirect3DDevice9_SetTexture(dev,15,NULL));
    TRY("Unbind plane VS", IDirect3DDevice9_SetVertexShader(dev,NULL));
    TRY("Unbind plane PS", IDirect3DDevice9_SetPixelShader(dev,NULL));
    TRY("Unbind plane input", IDirect3DDevice9_SetVertexDeclaration(dev,NULL));
    return TRUE;
}

static unsigned pcf_plane_rgb(unsigned x, unsigned y)
{
    // Pixel centres are at integer coordinates. Scale u, v and z by
    // the common denominator before comparing. Small offsets in c5/c6
    // keep the edges away from pixel centres in all six modes.
    unsigned w = width+x;
    unsigned q = (4*x >= w) | ((20*y+1 >= 6*w) << 1);
    unsigned z = 2*(width+8*x+4*y)+1;
    unsigned a = q ^ ((frames + (frames&1) + software) & 3);
    unsigned b = q ^ ((frames + 3 - (frames&1) + software) & 3);
    BOOL red = z <= 2*(2*a+1)*w, green = z <= 2*(2*b+1)*w;
    return red && green ? 0xffffff : red ? 0xff0000 : green ? 0x00ff00 : 0;
}

static unsigned pcf_grid_rgb(unsigned x, unsigned y)
{
    static const unsigned pass[] = {1,1,2,3}, grey[] = {191,128,64,0};
    unsigned row = y/(height/8), col = x/(width/4);
    unsigned z = row ^ ((frames + col + software) & 3);
    unsigned c = row < 4 ? (z >= pass[row] ? 255 : 0) : grey[row-4];
    if (pcf_24f) {
        static const unsigned light[] = {255,64,128,191};
        c = row < 4 ? (z >= 2 - (row & 1) ? 255 : 0) : light[row-4];
    }
    if (pcf_32) {
        static const unsigned pass32[] = {2,0,1,3}, light32[] = {128,64,255,191};
        c = row < 4 ? (z >= pass32[row] ? 255 : 0) : light32[row-4];
    }
    if (pcf_float) c = row < 4 ? (z >= 1 + (row & 1) ? 255 : 0) : (255*(8-row)+2)/4;
    if (pcf_packed && col < 2 && (row == 4 || row == 5)) c = row == 4 ? 255 : 191;
    return c*0x010101;
}

static BOOL pcf_check(void)
{
    D3DLOCKED_RECT r;
    TRY("Lock PCF", IDirect3DSurface9_LockRect(back,&r,NULL,D3DLOCK_READONLY));
    BOOL ok = r.pBits && r.Pitch >= (int)(width*bits/8) && (unsigned)r.Pitch <= 0x7fffffffu/height;
    for (unsigned y = 0; ok && y < height; ++y) {
        const BYTE *line = (const BYTE *)r.pBits + y*r.Pitch;
        for (unsigned x = 0; x < width; ++x) {
            expected = pack_pixel(pcf_vs_test ? pcf_plane_rgb(x,y) : pcf_grid_rgb(x,y));
            actual = bits == 16 ? ((const WORD *)line)[x] : ((const DWORD *)line)[x] & 0xffffff;
            if (actual != expected) {
                bad_x = x;
                bad_y = y;
                ok = FALSE;
                break;
            }
            ++samples;
        }
    }
    TRY("Unlock PCF", IDirect3DSurface9_UnlockRect(back));
    return ok || fail("PCF sampling");
}

static BOOL pcf_mode(void)
{
    static const DWORD code13[] = {
        D3DPS_VERSION(1,3),D3DSIO_TEX,0xb00f0000,
        D3DSIO_MOV,0x800f0000,0xb0e40000,D3DPS_END()
    };
    static const DWORD code20[] = {
        D3DPS_VERSION(2,0),
        0x0200001f,0x80000000,0xb00f0000, // dcl t0
        0x0200001f,0x90000000,0xa00f0800, // dcl_2d s0
        0x03010042,0x800f0000,0xb0e40000,0xa0e40800, // texldp r0, t0, s0
        0x02000001,0x800f0800,0x80e40000,D3DPS_END() // mov oC0, r0
    };
    static const DWORD code30[] = {
        D3DPS_VERSION(3,0),
        0x0200001f,0x80000005,0x900f0000, // dcl_texcoord0 v0
        0x0200001f,0x90000000,0xa00f0800, // dcl_2d s0
        0x03010042,0x800f0000,0x90e40000,0xa0e40800, // texldp r0, v0, s0
        0x02000001,0x800f0800,0x80e40000,D3DPS_END() // mov oC0, r0
    };
    if (!pump(FALSE)) return fail("Cancelled");
    TRY("PCF back buffer", IDirect3DDevice9_GetBackBuffer(dev,0,0,D3DBACKBUFFER_TYPE_MONO,&back));
    const DWORD *programs[] = {NULL,code13,code20,code30};
    if (!pcf_vs_test) {
        for (unsigned i = 1; i < 4; ++i)
            TRY("Create PCF reader", IDirect3DDevice9_CreatePixelShader(dev,programs[i],&pcf_reader[i]));
    }
    TRY("PCF culling", IDirect3DDevice9_SetRenderState(dev,D3DRS_CULLMODE,D3DCULL_NONE));
    TRY("PCF lighting", IDirect3DDevice9_SetRenderState(dev,D3DRS_LIGHTING,FALSE));
    TRY("PCF less", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZFUNC,D3DCMP_LESS));
    TRY("Clear PCF display", IDirect3DDevice9_Clear(dev,0,NULL,D3DCLEAR_TARGET,0xff00ff,1,0));
    if (pcf_vs_test) {
        if (!pcf_plane()) return FALSE;
    } else {
        for (unsigned col = 0; col < 4; ++col)
            if (!pcf_write(col) || !pcf_read(col)) return FALSE;
    }
    if (!pcf_check()) return FALSE;
    TRY("Present PCF", IDirect3DDevice9_Present(dev,NULL,NULL,NULL,NULL));
    ++frames;
    shadow_release();
    IDirect3DSurface9_Release(back);
    back = NULL;
    return TRUE;
}
