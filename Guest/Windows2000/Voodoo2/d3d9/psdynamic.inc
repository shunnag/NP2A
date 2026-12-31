// Per-pixel flow and quad reconvergence on the system Direct3D 9 HAL.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *dynamic_ps[4];

static DWORD varying_color(unsigned pass, unsigned x, unsigned y)
{
    BOOL right = x >= SIDE/2, bottom = y >= SIDE/2;
    if (pass == PS_BRANCH) return right ? 0xffffff : 0;
    if (pass == PS_BREAKP) return bottom ? 0x00ff00 : 0xffffff;
    if (pass == PS_CALLNZ) return bottom && right ? 0xff0000 : 0;
    return x == SIDE/2 || x == SIDE/2+1 ? 0xffffff : 0;
}

static BOOL draw_ps_dynamic(unsigned pass)
{
#define DYN_UV D3DPS_VERSION(2,1), 0x0200001f,0x80000000,0xb00f0000
#define DYN_ZERO 0x02000001,0x800f001f,0xa055001e
#define DYN_WHITE 0x02000001,0x800f001f,0xa0ff001e
#define DYN_RESULT 0x02000001,0x800f0800,0x80e4001f
#define DYN_REP 0x01000026,0xf0e4000f
    static const DWORD choose[] = {
        DYN_UV, 0x02010029,0xb0000000,0xa0aa001e, DYN_WHITE,42,DYN_ZERO,43,
        DYN_RESULT, D3DPS_END()
    };
    static const DWORD loop[] = {
        DYN_UV, DYN_ZERO,
        0x0301005e,0xb00f1000,0xb0550000,0xa0aa001e,
        DYN_REP, 0x01000060,0xb0001000, // breakp p0.x
        0x03000002,0x800f001f,0x80e4001f,0xa0ff001f,39,
        0x01000028,0xb0001000,0x02000001,0x8002001f,0xa0ff001e,43,
        DYN_RESULT, D3DPS_END()
    };
    static const DWORD call[] = {
        DYN_UV, DYN_ZERO,
        0x0301005e,0xb00f1000,0xb0000000,0xa0aa001e,
        0x0200001a,0xa0e41000,0xb0001000,
        DYN_RESULT,28, 0x0100001e,0xa0e41000,
        DYN_REP, 0x0204002d,0xb0550000,0xa0aa001e, // break_lt t0.y,c30.z
        0x03000002,0x8001001f,0x80e4001f,0xa0ff001f,39,28, D3DPS_END()
    };
    // Put the discontinuity between pixels 64 and 65, inside the
    // same aligned pair. Only that pair has a nonzero x derivative.
    static const DWORD join[] = {
        DYN_UV, 0x05000051,0xa00f001d,0x3f020000,0,0,0,
        0x02010029,0xb0000000,0xa000001d,DYN_WHITE,42,DYN_ZERO,43,
        0x0200005b,0x800f001f,0x80e4001f, DYN_RESULT, D3DPS_END()
    };
#undef DYN_UV
#undef DYN_ZERO
#undef DYN_WHITE
#undef DYN_RESULT
#undef DYN_REP
    const DWORD *code[] = {choose, loop, call, join};
    const char *names[] = {"Create ps ifc", "Create ps breakp", "Create ps callnz", "Create ps merge"};
    unsigned slot = pass - PS_BRANCH;
    if (!dynamic_ps[slot]) TRY(names[slot], IDirect3DDevice9_CreatePixelShader(dev, code[slot], &dynamic_ps[slot]));
    const int count[] = {4,0,0,0};
    TRY("ps dynamic i15", IDirect3DDevice9_SetPixelShaderConstantI(dev, 15, count, 1));
    return ps2x_quad(pass, dynamic_ps[slot], texture, FALSE);
}
