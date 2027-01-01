// Uniform ps_2_x control on the Windows 2000 HAL. One shader sees two
// consecutive constant sets, another replaces them with local values.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *flow_ps[3];

static DWORD flow_color(unsigned pass, unsigned x, unsigned y)
{
    if (pass == PS_REPEAT) return 0x00ffff;
    if (pass == PS_ZERO) return 0x00ff00;
    if (pass == PS_LOCAL) return 0xff0000;
    return ps2b_color(PS_LONG, x, y);
}

static BOOL draw_ps_flow(unsigned pass)
{
    // c30 = (SIDE, 0, .5, 1), c31.w = .25.
#define PSF_RESULT 0x02000001, 0x800f0800, 0x80e4001f
#define PSF_ZERO 0x02000001, 0x800f001f, 0xa055001e
#define PSF_REP 0x01000026, 0xf0e4000f
    static const DWORD repeat[] = {
        D3DPS_VERSION(2,1), PSF_ZERO, PSF_REP,
        0x03000002, 0x800f001f, 0x80e4001f, 0xa0ff001f, 39,
        0x01000028, 0xe0e4080f, // if b15
        0x02000001, 0x8002001f, 0xa0ff001e, 42,
        0x02000001, 0x8001001f, 0xa055001e, 43,
        PSF_RESULT, D3DPS_END()
    };
    static const DWORD local[] = {
        D3DPS_VERSION(2,1),
        0x05000030, 0xf00f000f, 4,0,0,0, // defi i15,4,0,0,0
        0x0200002f, 0xe00f080f, 1,       // defb b15,true
        PSF_ZERO, PSF_REP,
        0x03000002, 0x8001001f, 0x80e4001f, 0xa0ff001f,
        0x01000028, 0xede4080f, 44, 43, 39, // if !b15, break, endif, endrep
        PSF_RESULT, D3DPS_END()
    };
    static const DWORD call[] = {
        D3DPS_VERSION(2,1),
        0x0200001f, 0x80000000, 0xb00f0000, 0x0200001f, 0x90000000, 0xa00f080f,
        PSF_ZERO,
        0x0200001a, 0xa0e41000, 0xe0e4080f, // callnz l0, b15
        PSF_RESULT, 28,
        0x0100001e, 0xa0e41000, 0x01000019, 0xa0e41001, 28,
        0x0100001e, 0xa0e41001, 0x03000042, 0x800f001f, 0xb0e40000, 0xa0e4080f, 28,
        D3DPS_END()
    };
#undef PSF_RESULT
#undef PSF_ZERO
#undef PSF_REP
    unsigned slot = pass == PS_CALL ? 2 : pass == PS_LOCAL ? 1 : 0;
    const DWORD *code[] = {repeat, local, call};
    const char *names[] = {"Create ps rep", "Create ps local", "Create ps call"};
    if (!flow_ps[slot]) TRY(names[slot], IDirect3DDevice9_CreatePixelShader(dev, code[slot], &flow_ps[slot]));
    const int count[] = {pass == PS_REPEAT ? 4 : 0, 1, 2, 3};
    const BOOL select = pass == PS_ZERO || pass == PS_CALL;
    TRY("ps i15", IDirect3DDevice9_SetPixelShaderConstantI(dev, 15, count, 1));
    TRY("ps b15", IDirect3DDevice9_SetPixelShaderConstantB(dev, 15, &select, 1));
    return ps2x_quad(pass, flow_ps[slot], texture, FALSE);
}
