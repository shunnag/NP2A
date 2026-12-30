// Shader Model 3 pixel inputs on Windows 2000. Resolve absolute pixel
// coordinates, both windings, signed values, upper constants and LOD.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexShader9 *ps30_vertex, *sprite_vertex;
static IDirect3DPixelShader9 *ps30_code[10];
static IDirect3DTexture9 *ps30_image;
static BOOL point_planes;

static DWORD ps30_color(unsigned pass, unsigned x, unsigned y)
{
    switch (pass) {
    case PS30_HIGH: return 0xff00ff;
    case PS30_DEF: return 0x00ffff;
    case PS30_POS: return x >= SIDE/2 ? 0xffffff : 0;
    case PS30_FACE: return 0xffffff;
    case PS30_REVERSE: return 0xff0000;
    case PS30_EXPLICIT: return 0x00ff00;
    case PS30_PAIR: return 0x0000ff;
    case PS30_CLIP: return x < SIDE/4 || x >= 3*SIDE/4 ? 0x203040 : 0xffff00;
    case PS30_NOCLIP: return 0xffff00;
    case PS30_SPRITE:
    case PS30_PLAIN:
        if (x < 32 || y < 32 || x >= 96 || y >= 96) return 0x203040;
        if (pass == PS30_PLAIN) return 0xbf40ff;
        return (((x-32)*255+32)/64 << 16) | (((y-32)*255+32)/64 << 8) | 0xff;
    case PS30_POINT:
    case PS30_CENTER:
    case PS30_BARE:
        if (x < 16 || x >= 112 || y < 16 || y >= 112) return 0x203040;
        // The software pipeline can report centre-only clipping even
        // when the HAL supports clipping the entire footprint.
        if (!point_planes) return pass == PS30_POINT ? 0x203040 : 0x00ffff;
        if (pass == PS30_CENTER && x < 40) return 0x203040;
        if (pass == PS30_POINT && (x < 73 || y < 41 || x+y > 172)) return 0x203040;
        return 0x00ffff;
    case PS30_GOURAUD:
    case PS30_SPECULAR: {
        // RHW is 1 on the left, 4 on the right. Evaluate the colour
        // at each pixel centre using integers, independent of either GPU.
        unsigned n = 2*x + 1, d = 2*SIDE + 3*n;
        unsigned c = (4*n*255 + d/2)/d;
        return pass == PS30_GOURAUD ? c << 16 | (255-c) : c << 8;
    }
    default: return 0xffff00;
    }
}

static BOOL draw_color_ramp(BOOL specular)
{
    static const DWORD copy[] = {
        D3DPS_VERSION(2,0), 0x0200001f,0x80000000,0x900f0001,
        0x02000001,0x800f0800,0x90e40001,D3DPS_END()
    };
    if (specular && !ps30_code[8])
        TRY("PS20 specular", IDirect3DDevice9_CreatePixelShader(dev,copy,&ps30_code[8]));
    TRY("Colour input", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_SPECULAR));
    TRY("Colour shader", IDirect3DDevice9_SetPixelShader(dev,specular ? ps30_code[8] : NULL));
    struct { float x,y,z,rhw; DWORD diffuse, secondary; } q[4];
    for (unsigned i=0; i<4; ++i) {
        q[i].x = (width-SIDE)*.5f - .5f + ((i&1) ? SIDE : 0);
        q[i].y = (height-SIDE)*.5f - .5f + ((i&2) ? SIDE : 0);
        q[i].z = .25f;
        q[i].rhw = (i&1) ? 4.f : 1.f;
        q[i].diffuse = (i&1) ? 0xffff0000 : 0xff0000ff;
        q[i].secondary = (i&1) ? 0xff00ff00 : 0xff000000;
    }
    TRY("Colour ramp", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,q,sizeof *q));
    TRY("Colour reset", IDirect3DDevice9_SetPixelShader(dev,NULL));
    return TRUE;
}

static BOOL draw_depth_clip(BOOL clip)
{
    TRY("TL input", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZRHW|D3DFVF_DIFFUSE));
    TRY("TL clip", IDirect3DDevice9_SetRenderState(dev,D3DRS_CLIPPING,clip));
    TRY("TL disable depth", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,D3DZB_FALSE));
    struct { float x,y,z,rhw; DWORD diffuse; } q[4];
    for (unsigned i=0; i<4; ++i) {
        q[i].x = (width-SIDE)*.5f - .5f + ((i&1) ? SIDE : 0);
        q[i].y = (height-SIDE)*.5f - .5f + ((i&2) ? SIDE : 0);
        q[i].z = (i&1) ? 1.5f : -.5f;
        q[i].rhw = 1.f;
        q[i].diffuse = 0xffffff00;
    }
    TRY("TL draw", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,q,sizeof *q));
    TRY("TL depth", IDirect3DDevice9_SetRenderState(dev,D3DRS_ZENABLE,D3DZB_TRUE));
    TRY("TL restore", IDirect3DDevice9_SetRenderState(dev,D3DRS_CLIPPING,TRUE));
    return TRUE;
}

static BOOL draw_point_clip(unsigned pass)
{
    // At a 128-pixel viewport these planes retain only x >= 72.5,
    // y >= 40.5 and x+y <= 172.5. The centre itself is discarded.
    static const float plane[3][4] = {
        {1,0,0,-.1328125f}, {0,-1,0,.3671875f}, {-1,1,0,.6953125f}
    };
    const float inside[4] = {1,0,0,.3828125f}; // x >= 39.5
    D3DCAPS9 caps;
    TRY("Active point caps", IDirect3DDevice9_GetDeviceCaps(dev,&caps));
    point_planes = !!(caps.PrimitiveMiscCaps & D3DPMISCCAPS_CLIPPLANESCALEDPOINTS);
    if (!software && !point_planes) return fail("Missing scaled point clipping");
    D3DVIEWPORT9 full = {0,0,width,height,0,1};
    D3DVIEWPORT9 area = {(width-SIDE)/2,(height-SIDE)/2,SIDE,SIDE,0,1};
    TRY("Point viewport", IDirect3DDevice9_SetViewport(dev,&area));
    TRY("Point input", IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZ|D3DFVF_DIFFUSE));
    for (unsigned i=0; i<3; ++i)
        TRY("Point plane", IDirect3DDevice9_SetClipPlane(dev,i,plane[i]));
    if (pass == PS30_CENTER) TRY("Point edge", IDirect3DDevice9_SetClipPlane(dev,0,inside));
    TRY("Point clipping", IDirect3DDevice9_SetRenderState(dev,D3DRS_CLIPPLANEENABLE,
                                                        pass == PS30_CENTER ? 1 : pass == PS30_POINT ? 7 : 0));
    TRY("Point size", IDirect3DDevice9_SetRenderState(dev,D3DRS_POINTSIZE,0x42c00000));
    TRY("Point sprite", IDirect3DDevice9_SetRenderState(dev,D3DRS_POINTSPRITEENABLE,TRUE));
    struct { float x,y,z; DWORD diffuse; } point = {0,0,.25f,0xff00ffff};
    TRY("Point draw", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_POINTLIST,1,&point,sizeof point));
    TRY("Point reset", IDirect3DDevice9_SetRenderState(dev,D3DRS_POINTSPRITEENABLE,FALSE));
    TRY("Point size reset", IDirect3DDevice9_SetRenderState(dev,D3DRS_POINTSIZE,0x3f800000));
    TRY("Point planes off", IDirect3DDevice9_SetRenderState(dev,D3DRS_CLIPPLANEENABLE,0));
    TRY("Point full", IDirect3DDevice9_SetViewport(dev,&full));
    return TRUE;
}

static BOOL draw_sprite30(BOOL sprite)
{
    // v0 holds colour, v9 holds TEXCOORD0. Enabling a point sprite
    // must replace only the coordinate, independent of register order.
    static const DWORD vs[] = {
        D3DVS_VERSION(3,0),
        0x0200001f,0x80000000,0x900f0000,
        0x0200001f,0x80000000,0xe00f0000,
        0x0200001f,0x8000000a,0xe00f0007,
        0x0200001f,0x80000005,0xe00f0003,
        0x02000001,0xe00f0000,0x90e40000,
        0x02000001,0xe00f0007,0xa0e4000b,
        0x02000001,0xe00f0003,0xa0e4000a,D3DVS_END()
    };
    static const DWORD ps[] = {
        D3DPS_VERSION(3,0),
        0x0200001f,0x8000000a,0x900f0000,
        0x0200001f,0x80000005,0x900f0009,
        0x02000001,0x800f001f,0x90e40000,
        0x02000001,0x8003001f,0x90e40009,
        0x02000001,0x800f0800,0x80e4001f,D3DPS_END()
    };
    if (!sprite_vertex)
        TRY("Sprite VS", IDirect3DDevice9_CreateVertexShader(dev,vs,&sprite_vertex));
    if (!ps30_code[9])
        TRY("Sprite PS", IDirect3DDevice9_CreatePixelShader(dev,ps,&ps30_code[9]));
    TRY("Sprite input", IDirect3DDevice9_SetVertexDeclaration(dev,vs30_decl));
    TRY("Sprite vertex", IDirect3DDevice9_SetVertexShader(dev,sprite_vertex));
    TRY("Sprite pixel", IDirect3DDevice9_SetPixelShader(dev,ps30_code[9]));
    const float vertex[] = {0,0,.25f,1}, constants[] = {.75f,.25f,0,1, 0,0,1,1};
    TRY("Sprite registers", IDirect3DDevice9_SetVertexShaderConstantF(dev,10,constants,2));
    TRY("Sprite size", IDirect3DDevice9_SetRenderState(dev,D3DRS_POINTSIZE,0x42800000));
    TRY("Sprite mapping", IDirect3DDevice9_SetRenderState(dev,D3DRS_POINTSPRITEENABLE,sprite));
    TRY("Sprite draw", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_POINTLIST,1,vertex,sizeof vertex));
    TRY("Sprite restore", IDirect3DDevice9_SetRenderState(dev,D3DRS_POINTSPRITEENABLE,FALSE));
    TRY("Sprite size reset", IDirect3DDevice9_SetRenderState(dev,D3DRS_POINTSIZE,0x3f800000));
    TRY("Sprite VS reset", IDirect3DDevice9_SetVertexShader(dev,NULL));
    TRY("Sprite PS reset", IDirect3DDevice9_SetPixelShader(dev,NULL));
    return TRUE;
}

static BOOL draw_ps30(unsigned pass, const float (*triangles)[4])
{
    if (pass >= PS30_SPRITE) return draw_sprite30(pass == PS30_SPRITE);
    if (pass >= PS30_POINT) return draw_point_clip(pass);
    if (pass >= PS30_CLIP) return draw_depth_clip(pass == PS30_CLIP);
    if (pass >= PS30_GOURAUD) return draw_color_ramp(pass == PS30_SPECULAR);
    static const D3DVERTEXELEMENT9 input[] = {
        {0,0,D3DDECLTYPE_FLOAT4,D3DDECLMETHOD_DEFAULT,D3DDECLUSAGE_POSITION,0},
        D3DDECL_END()
    };
    // o4 and o2 feed v9 and v8. The order of declarations and the
    // register numbers on the two stages are intentionally different.
    static const DWORD vs[] = {
        D3DVS_VERSION(3,0),
        0x0200001f,0x80000000,0x900f0000,
        0x0200001f,0x80000000,0xe00f0000,
        0x0200001f,0x80010005,0xe00f0004,
        0x0200001f,0x80000005,0xe00f0002,
        0x02000001,0xe00f0000,0x90e40000,
        0x02000001,0xe00f0004,0xa0e4000b,
        0x02000001,0xe00f0002,0xa0e4000a,D3DVS_END()
    };
#define PS30_V D3DPS_VERSION(3,0)
#define PS30_R 0x02000001,0x800f0800,0x80e4001f,D3DPS_END()
#define PS30_MOV 0x02000001,0x800f001f
    static const DWORD high[] = {
        PS30_V, PS30_MOV,0xabe400df, PS30_R
    };
    static const DWORD local[] = {
        PS30_V, 0x05000051,0xa00f00df,0,0x3f800000,0x3f800000,0x3f800000,
        PS30_MOV,0xa0e400df, PS30_R
    };
    static const DWORD pos[] = {
        PS30_V, 0x0200001f,0x80000000,0x90031000,
        0x02030029,0x90001000,0xa00000df,
        PS30_MOV,0xa0ff00df,42,PS30_MOV,0xa05500df,43, PS30_R
    };
    static const DWORD face[] = {
        PS30_V, 0x0200001f,0x80000000,0x900f1001,
        0x02010029,0x90e41001,0xa05500df,
        PS30_MOV,0xa0ff00df,42,PS30_MOV,0xa0e400df,43, PS30_R
    };
    static const DWORD sample[] = {
        PS30_V, 0x0200001f,0x90000000,0xa00f080f,
        PS30_MOV,0xa0e400df,
        0x0300005f,0x800f001f,0x80e4001f,0xa0e4080f, PS30_R
    };
    static const DWORD pair[] = {
        PS30_V, 0x0200001f,0x80010005,0x900f0009,
        PS30_MOV,0x9be40009, PS30_R
    };
    static const DWORD loop[] = {
        PS30_V, 0x0200001f,0x80000005,0x900f0008,
        0x0200001f,0x80010005,0x900f0009,
        PS30_MOV,0xa05500df,
        0x0200001b,0xf0e40800,0xf0e4000f,
        0x04000002,0x800f001f,0x80e4001f,0x90e42008,0xf0e40800,29, PS30_R
    };
#undef PS30_MOV
#undef PS30_R
#undef PS30_V
    static const DWORD *const code[] = {high,local,pos,face,face,sample,pair,loop};
    unsigned k = pass - PS30_HIGH;
    if (!vs30_decl)
        TRY("PS30 declaration", IDirect3DDevice9_CreateVertexDeclaration(dev,input,&vs30_decl));
    if (!ps30_vertex)
        TRY("PS30 vertex", IDirect3DDevice9_CreateVertexShader(dev,vs,&ps30_vertex));
    if (!ps30_code[k])
        TRY(k == 0 ? "PS30 high" : k == 1 ? "PS30 local" : k == 2 ? "PS30 position" :
            k <= 4 ? "PS30 face" : k == 5 ? "PS30 LOD" : k == 6 ? "PS30 link" : "PS30 index",
            IDirect3DDevice9_CreatePixelShader(dev,code[k],&ps30_code[k]));
    TRY("PS30 no texture", IDirect3DDevice9_SetTexture(dev,0,NULL));
    TRY("PS30 input", IDirect3DDevice9_SetVertexDeclaration(dev,vs30_decl));
    TRY("PS30 VS", IDirect3DDevice9_SetVertexShader(dev,ps30_vertex));
    TRY("PS30 PS", IDirect3DDevice9_SetPixelShader(dev,ps30_code[k]));
    const float value[2][4] = {{1.f,0.f,0.f,1.f},{0.f,1.f,0.f,1.f}};
    const float neg[] = {0.f,0.f,-1.f,1.f};
    const float c[] = {pass == PS30_POS ? width*.5f : pass == PS30_HIGH ? -1.f : 1.f,
                       0.f,pass == PS30_HIGH ? -1.f : 0.f,1.f};
    const int range[] = {2,1,-1,0};
    TRY("PS30 outputs", IDirect3DDevice9_SetVertexShaderConstantF(dev,10,value[0],2));
    if (pass == PS30_PAIR) TRY("PS30 sign", IDirect3DDevice9_SetVertexShaderConstantF(dev,11,neg,1));
    TRY("PS30 upper", IDirect3DDevice9_SetPixelShaderConstantF(dev,223,c,1));
    if (pass == PS30_INDEX) TRY("PS30 loop", IDirect3DDevice9_SetPixelShaderConstantI(dev,15,range,1));
    if (pass == PS30_EXPLICIT) {
        if (!ps30_image) {
            TRY("PS30 image", IDirect3DDevice9_CreateTexture(dev,4,4,3,0,D3DFMT_A8R8G8B8,
                D3DPOOL_MANAGED,&ps30_image,NULL));
            for (unsigned j = 0; j < 3; ++j) {
                D3DLOCKED_RECT lock;
                TRY("PS30 lock", IDirect3DTexture9_LockRect(ps30_image,j,&lock,NULL,0));
                for (unsigned y=0; y<(4u>>j); ++y) {
                    DWORD *row = (DWORD *)((BYTE *)lock.pBits + y*lock.Pitch);
                    for (unsigned x=0; x<(4u>>j); ++x)
                        row[x] = 0xff000000u | (0xff0000u >> (8*j));
                }
                TRY("PS30 unlock", IDirect3DTexture9_UnlockRect(ps30_image,j));
            }
        }
        TRY("PS30 texture", IDirect3DDevice9_SetTexture(dev,15,(IDirect3DBaseTexture9 *)ps30_image));
        TRY("PS30 mip", IDirect3DDevice9_SetSamplerState(dev,15,D3DSAMP_MIPFILTER,D3DTEXF_POINT));
    }
    float quad[4][4];
    for (unsigned i=0; i<4; ++i) {
        unsigned j = pass == PS30_REVERSE ? i ^ 1 : i;
        quad[i][0] = ((j & 1 ? SIDE : -SIDE) - 1.f) / width;
        quad[i][1] = ((j & 2 ? -SIDE : SIDE) + 1.f) / height;
        quad[i][2] = .25f;
        quad[i][3] = 1.f;
    }
    if (triangles) {
        TRY("PS30 face list", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLELIST,2,triangles,16));
    } else {
        TRY("PS30 draw", IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLESTRIP,2,quad,16));
    }
    if (pass == PS30_EXPLICIT) {
        TRY("PS30 reset", IDirect3DDevice9_SetSamplerState(dev,15,D3DSAMP_MIPFILTER,D3DTEXF_NONE));
        TRY("PS30 detach", IDirect3DDevice9_SetTexture(dev,15,NULL));
    }
    TRY("PS30 unbind VS", IDirect3DDevice9_SetVertexShader(dev,NULL));
    TRY("PS30 unbind PS", IDirect3DDevice9_SetPixelShader(dev,NULL));
    return TRUE;
}
