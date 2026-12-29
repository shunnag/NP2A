// Sixteen different inputs within the same draw. All vertices of
// one tile take the same path, so exact RGB is independent of filtering.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DVertexShader9 *varying_vs[3];

static DWORD vs2x_color(unsigned pass, unsigned x, unsigned y)
{
    unsigned k = y / (SIDE/4) * 4 + x / (SIDE/4);
    if (pass == VS_LOOP) k ^= 4;
    if (pass == VS_MASK ? !(k & 8) : (k & 8)) k ^= 7;
    return (k & 1 ? 0xff0000 : 0) | (k & 2 ? 0xff00 : 0) | (k & 4 ? 0xff : 0);
}

static BOOL draw_vs2x(unsigned pass)
{
    // c0 = threshold, c1 = black, c2 = white. v1 is a packed ARGB
    // vertex colour. Test the last temp and the last integer constant.
#define VS2X_SETUP D3DVS_VERSION(2,1), \
    0x0200001f,0x80000000,0x900f0000, \
    0x0200001f,0x8000000a,0x900f0001, \
    0x02000001,0xc00f0000,0x90e40000, \
    0x02000001,0x800f001f,0xa0e40001
// Vertex subtraction is encoded as ADD with a negated source.
#define VS2X_INVERT 0x01000028,0xb0ff1000, \
    0x03000002,0x8007001f,0xa0e40002,0x81e4001f,0x0000002b
#define VS2X_RGB 0x02000001,0xd00f0000,0x80e4001f
    static const DWORD branch[] = {
        VS2X_SETUP,
        0x0301005e,0xb00f1000,0x90e40001,0xa0e40000, // setp_gt p0, v1, c0
        0x02010029,0x90000001,0xa0000000,            // if_gt v1.x, c0.x
        0x02000001,0x8001001f,0xa0000002,
        0x0000002b,
        0x01000028,0xbd551000,                      // if !p0.y
        0x02000001,0x8002001f,0xa0550001,
        0x0000002a,                                 // else
        0x02000001,0x8002001f,0xa0550002,
        0x0000002b,
        0x0200001a,0xa0e41000,0xb0aa1000,           // callnz l0, p0.z
        VS2X_INVERT, VS2X_RGB, 0x0000001c,
        0x0100001e,0xa0e41000,                      // label l0
        0x02000001,0x8004001f,0xa0aa0002,
        0x0000001c,D3DVS_END()
    };
    static const DWORD masked[] = {
        VS2X_SETUP,
        0x0304005e,0xb00f1000,0x90e40001,0xa0e40000, // setp_lt p0, v1, c0
        0x13000001,0x8007001f,0xbde41000,0xa0e40002, // (!p0) mov r31.xyz, c2
        0x14000002,0x8007001f,0xb0ff1000,0xa0e40002,0x81e4001f,
        VS2X_RGB, D3DVS_END()
    };
    static const DWORD loop[] = {
        VS2X_SETUP,
        0x0301005e,0xb00f1000,0x90e40001,0xa0e40000,
        0x01000026,0xf0e4000f,                      // rep i15
        0x0204002d,0x90000001,0xa0000000,           // break_lt v1.x, c0.x
        0x02000001,0x8001001f,0xa0000002,
        0x0000002c,0x00000027,                      // break, endrep
        0x0200001b,0xf0e40800,0xf0e4000f,           // loop aL, i15
        0x01000060,0xbd551000,                      // breakp !p0.y
        0x02000001,0x8002001f,0xa0550002,
        0x0000002c,0x0000001d,
        0x01000026,0xf0e4000f,
        0x01000028,0xb0aa1000,                      // if p0.z
        0x0000002c,0x0000002b,                      // break, endif
        0x02000001,0x8004001f,0xa0aa0002,
        0x00000027,
        VS2X_INVERT, VS2X_RGB, D3DVS_END()
    };
#undef VS2X_RGB
#undef VS2X_INVERT
#undef VS2X_SETUP
    static const float values[3][4] = {{.5f,.5f,.5f,.5f},{0,0,0,1},{1,1,1,1}};
    static const int count[4] = {3,0,1,0};
    static const char *const names[] = {"vs_2_x branch","vs_2_x predicate","vs_2_x break"};
    static const BYTE order[] = {0,1,2,2,1,3};
    // Keep the 2304-byte grid out of mode() when this pass is inlined.
    // The freestanding x86 test has no CRT stack probe helper.
    static Model v[16*6];
    for (unsigned k = 0; k < 16; ++k) {
        DWORD color = (k&1 ? 0xff0000 : 0) | (k&2 ? 0xff00 : 0) |
                      (k&4 ? 0xff : 0) | (k&8 ? 0xff000000 : 0);
        for (unsigned j = 0; j < 6; ++j) {
            float x = (width-SIDE)/2.f + (k%4+(order[j]&1))*(SIDE/4) - .5f;
            float y = (height-SIDE)/2.f + (k/4+(order[j]>>1))*(SIDE/4) - .5f;
            v[6*k+j] = (Model){2*x/width-1,1-2*y/height,.25f,color,0,0};
        }
    }
    unsigned k = pass - VS_BRANCH;
    IDirect3DVertexShader9 **s = varying_vs + k;
    const DWORD *code = k == 0 ? branch : k == 1 ? masked : loop;
    TRY("vs_2_x layout",IDirect3DDevice9_SetFVF(dev,D3DFVF_XYZ|D3DFVF_DIFFUSE|D3DFVF_TEX1));
    if (!*s) TRY(names[k],IDirect3DDevice9_CreateVertexShader(dev,code,s));
    TRY("vs_2_x vertex colours",IDirect3DDevice9_SetTexture(dev,0,NULL));
    TRY("vs_2_x constants",IDirect3DDevice9_SetVertexShaderConstantF(dev,0,values[0],3));
    TRY("vs_2_x counters",IDirect3DDevice9_SetVertexShaderConstantI(dev,15,count,1));
    TRY("Set vs_2_x",IDirect3DDevice9_SetVertexShader(dev,*s));
    TRY("Draw vs_2_x",IDirect3DDevice9_DrawPrimitiveUP(dev,D3DPT_TRIANGLELIST,32,v,sizeof *v));
    TRY("Unbind vs_2_x",IDirect3DDevice9_SetVertexShader(dev,NULL));
    return TRUE;
}
