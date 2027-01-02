/* Taps: compare the four TEXLDL components before raster interpolation.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
static const char demo_name[] = "Taps";
static const char *const labels[] = {"", "Test R", "Test G", "Test B", "Test A"};
enum { step = 128, needs_vertex_texture = 1 };
#include "viewer.inc"

static IDirect3DVertexDeclaration9 *layout;
static IDirect3DTexture9 *tile[2];
static IDirect3DCubeTexture9 *cube;
static IDirect3DVertexShader9 *vertex[2];
static IDirect3DPixelShader9 *pixel;

static const DWORD colors[] = {0x3a53cf12,0xe25eb478,0x584c23fe,0x07560d63};
typedef struct { float p[4], uv[4], ref[4]; } Point;

// Give every face a different set of colors. The first view uses +Z.
static DWORD texel(unsigned i, unsigned page, unsigned level)
{
    return colors[i] ^ (page * 0x070f0501u) ^ (level * 0x1735010bu);
}

// Each 16, 8, 4 or 2 texel level repeats its own 2x2 pattern.
// Use integer coordinates and a 15-bit denominator for the reference.
// Round each product and each addition to binary32 even on x87.
static float reference(unsigned component, unsigned x, unsigned y, unsigned pass, unsigned page,
                       unsigned pair, unsigned blend)
{
    static const unsigned shift[] = {16,8,0,24};
    volatile float sum = 0.f;
    for (unsigned k=0; k<=(pair!=0); ++k) {
        unsigned level = pair ? pair-1+k : 0;
        unsigned u = pair && !k ? 16+2*x : x;
        unsigned v = pair && !k ? 16+2*y : y;
        // The finer footprint can start at texel 2. Match the
        // two-texel period on each axis before exchanging corners.
        unsigned first = ((u/32)&1) + 2*((v/32)&1);
        u %= 32;
        v %= 32;
        for (unsigned i=0; i<4; ++i) {
            // Clockwise for 2D textures, row order for the cube.
            unsigned j = pass != 2 && i >= 2 ? i^1 : i;
            unsigned code = (texel(first^j, page, level) >> shift[component]) & 255;
            unsigned weight = (j&1 ? u : 32-u)*(j&2 ? v : 32-v)*(k ? blend : 32-blend);
            volatile float value = component == 3 && pass == 1 ? 1.f : code * (1.f/255);
            volatile float tap = value * (weight / 32768.f);
            sum = sum + tap;
        }
    }
    return sum;
}

static void upload(D3DLOCKED_RECT r, unsigned page, unsigned level)
{
    for (unsigned y=0; y<(16u>>level); ++y) {
        DWORD *row = (DWORD *)((BYTE *)r.pBits + y*r.Pitch);
        for (unsigned x=0; x<(16u>>level); ++x)
            row[x] = texel((x&1)+2*(y&1), page, level);
    }
}

static BOOL shaders(void)
{
    static const D3DVERTEXELEMENT9 elements[] = {
        {0,0,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_POSITION,0},
        {0,16,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,0},
        {0,32,D3DDECLTYPE_FLOAT4,0,D3DDECLUSAGE_TEXCOORD,1},
        D3DDECL_END()
    };
    static const DWORD copy[] = {
        D3DPS_VERSION(3,0),
        0x0200001f,0x8000000a,0x900f0000, // dcl_color v0
        0x02000001,0x800f0800,0x90e40000, // mov oC0, v0
        D3DPS_END()
    };
    SET(CreateVertexDeclaration,elements,&layout);
    SET(CreatePixelShader,copy,&pixel);
    for (unsigned i=0; i<2; ++i) {
        const DWORD code[] = {
            D3DVS_VERSION(3,0),
            0x0200001f,0x80000000,0x900f0000, // dcl_position v0
            0x0200001f,0x80000005,0x900f0001, // dcl_texcoord0 v1
            0x0200001f,0x80010005,0x900f0002, // dcl_texcoord1 v2
            0x0200001f,0x80000000,0xe00f0000, // dcl_position o0
            0x0200001f,0x8000000a,0xe00f0001, // dcl_color o1
            0x0200001f,i ? 0x98000000 : 0x90000000,0xa00f0800, // cube or 2D
            0x02000001,0xe00f0000,0x90e40000,            // mov o0, v0
            0x0300005f,0x800f0000,0x90e40001,0xa0e40800, // texldl r0, v1, s0
            0x0300000c,0x800f0001,0x80e40000,0x90e40002, // slt r1, r0, v2
            0x0300000c,0x800f0000,0x90e40002,0x80e40000, // slt r0, v2, r0
            0x03000002,0x800f0000,0x80e40000,0x80e40001, // add r0, r0, r1
            0x03000009,0x80010000,0x80e40000,0xa0e40000, // dp4 r0.x, r0, c0
            0x0300000a,0x80010000,0x80000000,0xa0000000, // min r0.x, r0.x, c0.x
            0x02000001,0x800f0001,0xa0e40002,            // mov r1, c2 (one c# read port)
            0x04000004,0xe00f0001,0x80000000,0xa0e40001,0x80e40001, // mad o1, r0.x, c1, r1
            D3DVS_END()
        };
        SET(CreateVertexShader,code,&vertex[i]);
    }
    return TRUE;
}

static BOOL setup_scene(HMODULE d3dx)
{
    (void)d3dx;
    if (!shaders()) return FALSE;
    D3DPOOL pool = software ? D3DPOOL_SCRATCH : D3DPOOL_MANAGED;
    D3DLOCKED_RECT r;
    for (unsigned i=0; i<2; ++i) {
        SET(CreateTexture,16,16,4,0,i ? D3DFMT_X8R8G8B8 : D3DFMT_A8R8G8B8,pool,&tile[i],NULL);
        for (unsigned j=0; j<4; ++j) {
            TRY("Lock tile",IDirect3DTexture9_LockRect(tile[i],j,&r,NULL,0));
            upload(r, 0, j);
            TRY("Unlock tile",IDirect3DTexture9_UnlockRect(tile[i],j));
        }
    }
    SET(CreateCubeTexture,16,4,0,D3DFMT_A8R8G8B8,pool,&cube,NULL);
    for (unsigned i=0; i<6; ++i) for (unsigned j=0; j<4; ++j) {
        TRY("Lock cube",IDirect3DCubeTexture9_LockRect(cube,(D3DCUBEMAP_FACES)i,j,&r,NULL,0));
        upload(r, (i+2)%6, j);
        TRY("Unlock cube",IDirect3DCubeTexture9_UnlockRect(cube,(D3DCUBEMAP_FACES)i,j));
    }
    return TRUE;
}

static BOOL reset_device(void)
{
    SET(Reset,presentation());
    return TRUE;
}

static void release_scene(void)
{
    for (unsigned i=0; i<2; ++i) {
        if (tile[i]) IDirect3DTexture9_Release(tile[i]);
        if (vertex[i]) IDirect3DVertexShader9_Release(vertex[i]);
    }
    if (cube) IDirect3DCubeTexture9_Release(cube);
    if (pixel) IDirect3DPixelShader9_Release(pixel);
    if (layout) IDirect3DVertexDeclaration9_Release(layout);
}

static BOOL panel(unsigned pass, unsigned phase)
{
    BOOL is_cube = pass == 2;
    unsigned page = is_cube ? phase%6 : 0;
    IDirect3DBaseTexture9 *map = is_cube ? (IDirect3DBaseTexture9 *)cube :
                                           (IDirect3DBaseTexture9 *)tile[pass==1];
    SET(SetTexture,D3DVERTEXTEXTURESAMPLER0,map);
    SET(SetVertexShader,vertex[is_cube]);
    // Each tile repeats a single pair of fractions and expected RGBA.
    static Point row[32*6];
    for (unsigned y=0; y<32; ++y) {
        for (unsigned x=0; x<32; ++x) {
            unsigned sx = (x + phase) & 31, sy = (y + phase*3) & 31;
            // Home samples just the top level. The next three views
            // cover all adjacent pairs. In the coarser level the first
            // texel centre is at 1/size in finer-level coordinates.
            // Shift once per revolution so every face sees every pair.
            unsigned pair = (phase + phase/6)%4, level = pair ? pair-1 : 0;
            unsigned blend = pair ? (x+3*y+phase)&31 : 0;
            float size = (float)(16u >> level);
            float u = (pair ? 1.f+sx/16.f : .5f+sx/32.f) / size;
            float v = (pair ? 1.f+sy/16.f : .5f+sy/32.f) / size;
            Point a = { .uv = {u,v,0,level+blend/32.f} };
            if (is_cube) {
                float s = 2*u-1, t = 2*v-1;
                const float directions[][3] = {
                    {s,-t,1}, {-s,-t,-1}, {1,-t,-s}, {-1,-t,s}, {s,1,t}, {s,-1,-t}
                };
                for (unsigned i=0; i<3; ++i) a.uv[i] = directions[page][i];
            }
            for (unsigned i=0; i<4; ++i) a.ref[i] = reference(i,sx,sy,pass,page,pair,blend);
            if (pass == 3) {
                // Negative control. One component differs by one binary32 step.
                union { float f; DWORD bits; } t = {a.ref[mode-1]};
                --t.bits;
                a.ref[mode-1] = t.f;
            }
            for (unsigned j=0; j<6; ++j) {
                static const unsigned corner[] = {0,1,2,2,1,3};
                unsigned px = 40 + 304*(pass&1) + 8*(x+(corner[j]&1));
                unsigned py = 32 + 224*(pass>>1) + 6*(y+(corner[j]>>1));
                a.p[0] = px*(2.f/W)-1;
                a.p[1] = 1-py*(2.f/H);
                a.p[2] = .5f;
                a.p[3] = 1;
                row[x*6+j] = a;
            }
        }
        SET(DrawPrimitiveUP,D3DPT_TRIANGLELIST,64,row,sizeof(Point));
    }
    return TRUE;
}

static BOOL paint(void)
{
    const DWORD unit = D3DVERTEXTEXTURESAMPLER0;
    static const float constants[] = {1,1,1,1, 1,-1,0,0, 0,1,0,1};
    SET(SetRenderState,D3DRS_CULLMODE,D3DCULL_NONE);
    SET(SetRenderState,D3DRS_ZENABLE,D3DZB_FALSE);
    SET(SetVertexDeclaration,layout);
    SET(SetPixelShader,pixel);
    SET(SetVertexShaderConstantF,0,constants,3);
    SET(SetSamplerState,unit,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
    SET(SetSamplerState,unit,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
    SET(SetSamplerState,unit,D3DSAMP_MIPFILTER,D3DTEXF_LINEAR);
    SET(SetSamplerState,unit,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);
    SET(SetSamplerState,unit,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
    SET(Clear,0,NULL,D3DCLEAR_TARGET,0xff132637,1,0);
    // The strip above the negative control identifies the selected channel.
    // The square moves with a single step, even on a fully matching image.
    static const DWORD channel[] = {0,0xffff0000,0xff00ff00,0xff0000ff,0xffffffff};
    // One complete cycle covers both the 32 weights and six faces.
    // A step left from Home reaches the face before +Z.
    unsigned phase = ((LONG)ticks / step % 96 + 96) % 96;
    LONG bar = 344 + 64*(mode-1), dot = 40 + 8*(phase&31);
    // A single row would alias three phases with different faces.
    LONG y = 228 + 8*(phase/32);
    D3DRECT mark = {bar,236,bar+64,244}, point = {dot,y,dot+8,y+8};
    SET(Clear,1,&mark,D3DCLEAR_TARGET,channel[mode],1,0);
    SET(Clear,1,&point,D3DCLEAR_TARGET,0xffffffff,1,0);
    for (unsigned i=0; i<4; ++i) if (!panel(i, phase)) return FALSE;
    return TRUE;
}
