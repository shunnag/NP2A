// Retain two directional shadow maps and six point-light faces at once.
// Read after the last write, then sample them into a 4 by 2 contact sheet.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static BOOL shadow_test;
static IDirect3DTexture9 *shadow_map[2];
static IDirect3DCubeTexture9 *shadow_cube;
static IDirect3DSurface9 *shadow_cube_z;
static IDirect3DPixelShader9 *shadow_write, *shadow_read[2];

static void shadow_release(void)
{
    for (unsigned i = 0; i < 2; ++i) {
        if (shadow_map[i]) IDirect3DTexture9_Release(shadow_map[i]);
        if (shadow_read[i]) IDirect3DPixelShader9_Release(shadow_read[i]);
        shadow_map[i] = NULL;
        shadow_read[i] = NULL;
    }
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
