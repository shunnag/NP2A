// Exercise ps_2_b on the NT5 hardware device. Build the documented
// instruction tokens here so the probe does not need a D3DX compiler.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *shaders2b[3];

static DWORD ps2b_color(unsigned pass, unsigned x, unsigned y)
{
    const DWORD corners[] = {0xff0000, 0x00ff00, 0x0000ff, 0xffffff};
    DWORD color = corners[2*(y >= SIDE/2) + (x >= SIDE/2)];
    if (pass == PS_READS) return color ^ 0xffffff;
    if (pass == PS_KILL && x < SIDE/2) return 0x203040;
    return color;
}

static BOOL ps2x_quad(unsigned pass, IDirect3DPixelShader9 *shader, IDirect3DTexture9 *image, BOOL mip)
{
    typedef struct { float x, y, z, rw, u, v; } Vertex;
    Vertex v[4];
    for (unsigned j = 0; j < 4; ++j) {
        float u = j & 1, t = j >> 1;
        v[j] = (Vertex){(width-SIDE)/2.f + u*SIDE - .5f, (height-SIDE)/2.f + t*SIDE - .5f,
                        pass == PS_KILL ? .75f : .25f, 1.f, u, t};
    }
    const float c[] = {SIDE, 0.f, .5f, 1.f, -1.f, 1.f, .5f, .25f};
    TRY("ps_2_x FVF", IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_TEX1));
    TRY("ps_2_x bind", IDirect3DDevice9_SetPixelShader(dev, shader));
    TRY("ps_2_x constants", IDirect3DDevice9_SetPixelShaderConstantF(dev, 30, c, 2));
    TRY("ps_2_x s15", IDirect3DDevice9_SetTexture(dev, 15, (IDirect3DBaseTexture9 *)image));
    TRY("ps_2_x mip", IDirect3DDevice9_SetSamplerState(dev, 15, D3DSAMP_MIPFILTER, mip ? D3DTEXF_POINT : D3DTEXF_NONE));
    TRY("ps_2_x U", IDirect3DDevice9_SetSamplerState(dev, 15, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP));
    TRY("ps_2_x V", IDirect3DDevice9_SetSamplerState(dev, 15, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP));
    TRY("ps_2_x draw", IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, v, sizeof *v));
    TRY("ps_2_x reset U", IDirect3DDevice9_SetSamplerState(dev, 15, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP));
    TRY("ps_2_x reset V", IDirect3DDevice9_SetSamplerState(dev, 15, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP));
    TRY("ps_2_x unbind", IDirect3DDevice9_SetTexture(dev, 15, NULL));
    TRY("ps_2_x clear", IDirect3DDevice9_SetPixelShader(dev, NULL));
    return TRUE;
}

static BOOL draw_ps2b(unsigned pass)
{
    unsigned slot = pass - PS_LONG;
    if (!shaders2b[slot]) {
        static DWORD code[7 + 5*512 + 1];
        unsigned n = 0;
#define EMIT2B(...) do { const DWORD op[] = {__VA_ARGS__}; \
    for (unsigned i = 0; i < sizeof op / sizeof op[0]; ++i) code[n++] = op[i]; } while (0)
        EMIT2B(D3DPS_VERSION(2, 1),
               0x0200001f, 0x80000000, 0xb00f0000,  // dcl t0
               0x0200001f, 0x90000000, 0xa00f080f); // dcl_2d s15
        if (pass == PS_LONG) {
            // Exactly 512 slots and more than two pages of operands.
            // An even number of inversions must restore the texel.
            EMIT2B(0x03000042, 0x800f001f, 0xb0e40000, 0xa0e4080f);
            for (unsigned k = 0; k < 510; ++k)
                EMIT2B(0x04000004, 0x800f001f, 0x80e4001f, 0xa000001f, 0xa055001f);
        } else if (pass == PS_READS) {
            // Keep all 32 temporary results live before multiplying
            // their binary colours. Issue 36 texture instructions.
            for (unsigned k = 0; k < 32; ++k)
                EMIT2B(0x03000042, 0x800f0000+k, 0xb0e40000, 0xa0e4080f);
            for (unsigned k = 0; k < 31; ++k)
                EMIT2B(0x03000005, 0x800f001f, 0x80e4001f, 0x80e40000+k);
            for (unsigned k = 0; k < 4; ++k) {
                EMIT2B(0x03000042, 0x800f0000+k, 0xb0e40000, 0xa0e4080f);
                EMIT2B(0x03000005, 0x800f001f, 0x80e4001f, 0x80e40000+k);
            }
            EMIT2B(0x03000002, 0x800f001f, 0xa055001f, 0x81e4001f);
        } else {
            // The fourth component of r31 kills the left half. Without
            // a depth export the right half would fail the Z test.
            EMIT2B(0x02000001, 0x800f001f, 0xa055001f,
                   0x03000002, 0x8008001f, 0xb0000000, 0xa1aa001f,
                   0x01000041, 0x800f001f,
                   0x03000042, 0x800f001e, 0xb0e40000, 0xa0e4080f,
                   0x02000001, 0x800f001f, 0x80e4001e,
                   0x02000001, 0x900f0800, 0xa0ff001f);
        }
        EMIT2B(0x02000001, 0x800f0800, 0x80e4001f, D3DPS_END());
#undef EMIT2B
        const char *names[] = {"Create ps_2_b 512", "Create ps_2_b 36 reads", "Create ps_2_b kill"};
        TRY(names[slot], IDirect3DDevice9_CreatePixelShader(dev, code, &shaders2b[slot]));
    }
    return ps2x_quad(pass, shaders2b[slot], texture, FALSE);
}
