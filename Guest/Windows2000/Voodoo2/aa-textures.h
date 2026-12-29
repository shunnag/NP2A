// A single texture lookup determines alpha for the whole pixel. Test
// four 32x16 strips in the unused border of the lower-right AA tile.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#if DIRECT3D_VERSION >= 0x0900
static IDirect3DTexture9 *aa_image;
static IDirect3DPixelShader9 *aa_shaders[3];
#define AA_FILTER(name) AA_CALL(SetSamplerState,0,D3DSAMP_##name,D3DTEXF_LINEAR)
#define AA_FORMAT(fvf) AA_CALL(SetFVF,fvf)
#else
static IDirect3DTexture8 *aa_image;
static DWORD aa_shaders[3];
#define AA_FILTER(name) AA_CALL(SetTextureStageState,0,D3DTSS_##name,D3DTEXF_LINEAR)
#define AA_FORMAT(fvf) AA_CALL(SetVertexShader,fvf)
#endif

static void aa_release_textures(void)
{
    if (aa_image) aa_image->lpVtbl->Release(aa_image);
    aa_image = NULL;
    for (unsigned i=0; i<3; ++i) if (aa_shaders[i]) {
#if DIRECT3D_VERSION >= 0x0900
        aa_shaders[i]->lpVtbl->Release(aa_shaders[i]);
#else
        dev->lpVtbl->DeletePixelShader(dev,aa_shaders[i]);
#endif
        aa_shaders[i]=0;
    }
}

static BOOL aa_open_textures(void)
{
    static const DWORD copy[] = {
        D3DPS_VERSION(1,1), D3DSIO_TEX,0xb00f0000,
        D3DSIO_MOV,0x800f0000,0xb0e40000, D3DPS_END()
    };
    static const DWORD modulate[] = {
        D3DPS_VERSION(1,4), D3DSIO_TEX,0x800f0000,0xb0e40000,
        D3DSIO_MUL,0x800f0000,0x80e40000,0x90e40000, D3DPS_END()
    };
    static const DWORD diffuse[] = {
        D3DPS_VERSION(1,1), D3DSIO_MOV,0x800f0000,0x90e40000, D3DPS_END()
    };
    AA_CALL(CreatePixelShader,diffuse,aa_shaders+2);
    AA_CALL(CreatePixelShader,copy,aa_shaders);
    AA_CALL(CreatePixelShader,modulate,aa_shaders+1);
#if DIRECT3D_VERSION >= 0x0900
    AA_CALL(CreateTexture,2,1,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&aa_image,NULL);
#else
    AA_CALL(CreateTexture,2,1,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&aa_image);
#endif
    D3DLOCKED_RECT r;
    TRY("AA texture",aa_image->lpVtbl->LockRect(aa_image,0,&r,NULL,0));
    ((DWORD *)r.pBits)[0]=0x00ffffff;
    ((DWORD *)r.pBits)[1]=0xffffffff;
    TRY("AA unlock",aa_image->lpVtbl->UnlockRect(aa_image,0));
    AA_FILTER(MINFILTER);
    AA_FILTER(MAGFILTER);
    AA_STATE(ALPHAFUNC,D3DCMP_GREATER);
    AA_STATE(ALPHAREF,127);
    return TRUE;
}

static BOOL aa_cutouts(void)
{
    AA_STATE(ALPHATESTENABLE,TRUE);
    AA_FORMAT(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);
    AA_CALL(SetTexture,0,(void *)aa_image);
    for (unsigned i=0; i<4; ++i) {
        float x = i&1 ? 127.5f : 95.5f, y = i<2 ? 95.5f : 143.5f;
        // A bilinear ramp from transparent to opaque. The first three
        // meet alpha 0.5 at the centre of pixel 16, in both directions.
        // For the fourth, RHW doubles from left to right.
        float u = i==1 ? 97.f/128 : i==3 ? .25f : 31.f/128;
        float t = i==1 ? 33.f/128 : u+.5f, rw = i==3 ? 2.f : 1.f;
        struct { float x,y,z,rhw; DWORD diffuse; float u,v; } v[4] = {
            {x,   y,   .5f,1, ~0u,u,.5f}, {x+32,y,   .5f,rw,~0u,t,.5f},
            {x,   y+16,.5f,1, ~0u,u,.5f}, {x+32,y+16,.5f,rw,~0u,t,.5f}
        };
        if (i==1 || i==2) AA_CALL(SetPixelShader,aa_shaders[i-1]);
        AA_CALL(DrawPrimitiveUP,D3DPT_TRIANGLESTRIP,2,v,sizeof v[0]);
    }
    // Four more strips use vertex alpha. At column 8 the interpolated
    // value is 128.03125 on the left and 126.96875 on the right. Using
    // the positive X sample instead would reverse both decisions.
    for (unsigned i=0; i<4; ++i) {
        float x = i&1 ? 143.5f : 95.5f, y = i<2 ? 111.5f : 127.5f;
        DWORD a = i&1 ? 0x00ffffff : 0xffffffff;
        DWORD b = i&1 ? 0xefffffff : 0x10ffffff;
        struct { float x,y,z,rhw; DWORD diffuse; float u,v; } v[4] = {
            {x,   y,   .5f,1,a,.75f,.5f}, {x+16,y,   .5f,1,b,.75f,.5f},
            {x,   y+16,.5f,1,a,.75f,.5f}, {x+16,y+16,.5f,1,b,.75f,.5f}
        };
        // Fixed, ps_1_1 MOV, ps_1_4 modulate with opaque white, fixed.
        if (i==0 || i==3) {
            AA_CALL(SetPixelShader,0);
            AA_CALL(SetTexture,0,NULL);
        } else {
            if (i==2) AA_CALL(SetTexture,0,(void *)aa_image);
            AA_CALL(SetPixelShader,aa_shaders[3-i]);
        }
        AA_CALL(DrawPrimitiveUP,D3DPT_TRIANGLESTRIP,2,v,sizeof v[0]);
    }
    AA_FORMAT(D3DFVF_XYZRHW|D3DFVF_DIFFUSE);
    AA_STATE(ALPHATESTENABLE,FALSE);
    return TRUE;
}

// Write the same depth plane in one indexed draw and in four shorter
// draws. EQUAL must replace every magenta sample, even on shared edges.
// The outside of the grid follows the original 32x32 clear rectangle.
static BOOL aa_mesh_depth(DWORD fill)
{
#if DIRECT3D_VERSION >= 0x0900
    D3DVIEWPORT9 saved, tile = {0,0,256,256,0,1};
#else
    D3DVIEWPORT8 saved, tile = {0,0,256,256,0,1};
#endif
    static struct { float x,y,z; DWORD diffuse; } v[17*17];
    static WORD indices[16*16*6];
    AA_CALL(GetViewport,&saved);
    AA_CALL(SetViewport,&tile);
    AA_FORMAT(D3DFVF_XYZ|D3DFVF_DIFFUSE);
    DWORD seed = 1;
    for (unsigned j=0; j<=16; ++j) for (unsigned i=0; i<=16; ++i) {
        unsigned k = 17*j+i;
        seed = seed*1664525u + 1013904223u;
        // All coordinates land on the 1/256 pixel grid. Vary the
        // interior so adjacent triangles have different slopes.
        float x = 111.5f + 2*i, y = 111.5f + 2*j;
        if (i && j && i<16 && j<16) {
            x += (int)((seed >> 24) & 127) / 256.f;
            y += (int)((seed >> 16) & 127) / 256.f;
        }
        v[k].x = x/128 - 1;
        v[k].y = 1 - y/128;
        v[k].z = .5f + (seed >> 10) / 8388608.f;
        v[k].diffuse = 0xffff00ff;
        if (i<16 && j<16) {
            WORD *p = indices + 6*(16*j+i);
            p[0]=k; p[1]=p[4]=k+1; p[2]=p[3]=k+17; p[5]=k+18;
        }
    }
    AA_CALL(DrawIndexedPrimitiveUP,D3DPT_TRIANGLELIST,0,17*17,512,
            indices,D3DFMT_INDEX16,v,sizeof v[0]);
    AA_STATE(ZFUNC,D3DCMP_EQUAL);
    for (unsigned i=0; i<17*17; ++i) v[i].diffuse = fill;
    for (unsigned i=0; i<4; ++i) {
        AA_CALL(DrawIndexedPrimitiveUP,D3DPT_TRIANGLELIST,0,17*17,128,
                indices+3*128*i,D3DFMT_INDEX16,v,sizeof v[0]);
    }
    AA_STATE(ZFUNC,D3DCMP_LESS);
    AA_FORMAT(D3DFVF_XYZRHW|D3DFVF_DIFFUSE);
    AA_CALL(SetViewport,&saved);
    return TRUE;
}
#undef AA_FILTER
#undef AA_FORMAT
