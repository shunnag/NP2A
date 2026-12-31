// Exercise ps_2_a via the system Direct3D 9 runtime, including level
// selection that cannot be inferred from the screen-space quad alone.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static IDirect3DPixelShader9 *shaders2a[4];
static IDirect3DTexture9 *ps2a_mips;

static DWORD ps2a_color(unsigned pass, unsigned x, unsigned y)
{
    BOOL right = x >= SIDE/2, bottom = y >= SIDE/2;
    if (pass == PS_EXPLICIT) return right ? 0x00ff00 : 0xff0000;
    if (pass == PS_CHAIN) {
        // Eight dependent lookups cycle red -> green -> blue -> red.
        const DWORD colors[] = {0x0000ff, 0xff0000, 0x00ff00, 0xffffff};
        return colors[2*bottom + right];
    }
    BOOL magenta = pass == PS_MASK ? right : bottom;
    BOOL green = pass == PS_MASK ? bottom : right;
    return (magenta ? 0xff00ff : 0) | (green ? 0x00ff00 : 0);
}

static BOOL ps2a_upload(void)
{
    const DWORD colors[] = {0xffff0000, 0xff00ff00, 0xff0000ff};
    TRY("ps_2_a mips", IDirect3DDevice9_CreateTexture(dev, 4, 4, 3, 0, D3DFMT_A8R8G8B8,
                                                        D3DPOOL_MANAGED, &ps2a_mips, NULL));
    for (unsigned l = 0; l < 3; ++l) {
        D3DLOCKED_RECT lock;
        unsigned side = 4 >> l;
        TRY("ps_2_a lock", IDirect3DTexture9_LockRect(ps2a_mips, l, &lock, NULL, 0));
        BOOL ok = lock.pBits && lock.Pitch >= 4*(int)side && !(lock.Pitch & 3) && lock.Pitch < 0x1000000;
        if (ok) for (unsigned y = 0; y < side; ++y) {
            DWORD *row = (DWORD *)((BYTE *)lock.pBits + lock.Pitch*y);
            for (unsigned x = 0; x < side; ++x) row[x] = colors[l];
        }
        TRY("ps_2_a unlock", IDirect3DTexture9_UnlockRect(ps2a_mips, l));
        if (!ok) return fail("ps_2_a pitch");
    }
    return TRUE;
}

static BOOL draw_ps2a(unsigned pass)
{
    // c30 = (SIDE, 0, .5, 1). All paths use the last temporary.
#define PS2A_UV D3DPS_VERSION(2, 1), 0x0200001f, 0x80000000, 0xb00f0000
#define PS2A_S15 0x0200001f, 0x90000000, 0xa00f080f
#define PS2A_MASK 0x02000001, 0x800f001f, 0xa0aa001e, \
                  0x13000001, 0x800f001f, 0xb0e41000, 0xa0ff001e, \
                  0x13000001, 0x800f001f, 0xbde41000, 0xa055001e
#define PS2A_OUT 0x02000001, 0x800f0800, 0x80e4001f, D3DPS_END()
    static const DWORD pred[] = {
        PS2A_UV, 0x0301005e, 0xb00f1000, 0xb0440000, 0xa0aa001e, // setp_gt p0,t0.xyxy,c30.z
        PS2A_MASK, PS2A_OUT
    };
    static const DWORD derive[] = {
        PS2A_UV,
        0x03000005, 0x800f001f, 0xb0000000, 0xb0550000, // f = u*v
        0x0200005b, 0x800f001c, 0x80e4001f,
        0x0200005c, 0x800f001d, 0x80e4001f,
        0x02000001, 0x8002001c, 0x80e4001d,             // dx.g = dy.g
        0x03000005, 0x800f001c, 0x80e4001c, 0xa000001e, // (v,u,v,v)
        0x0301005e, 0xb00f1000, 0x80e4001c, 0xa0aa001e,
        PS2A_MASK, PS2A_OUT
    };
    static const DWORD explicit_lod[] = {
        PS2A_UV, PS2A_S15,
        0x02000001, 0x800f001e, 0xa055001e,
        0x02000001, 0x800f001d, 0xa055001e,
        0x0301005e, 0xb00f1000, 0xb0000000, 0xa0aa001e,
        0x13000001, 0x8001001e, 0xb0001000, 0xa0aa001e, // right half uses a 2-texel step
        0x0500005d, 0x800f001f, 0xb0e40000, 0xa0e4080f, 0x80e4001e, 0x80e4001d,
        PS2A_OUT
    };
#define PS2A_READ 0x03000042, 0x800f001f, 0x80e4001f, 0xa0e4080f
    static const DWORD chain[] = {
        PS2A_UV, PS2A_S15, 0x03000042, 0x800f001f, 0xb0e40000, 0xa0e4080f,
        PS2A_READ, PS2A_READ, PS2A_READ, PS2A_READ, PS2A_READ, PS2A_READ, PS2A_READ, PS2A_READ,
        PS2A_OUT
    };
#undef PS2A_READ
#undef PS2A_OUT
#undef PS2A_MASK
#undef PS2A_S15
#undef PS2A_UV
    unsigned slot = pass - PS_MASK;
    const DWORD *code[] = {pred, derive, explicit_lod, chain};
    const char *names[] = {"Create ps_2_a p0", "Create ps_2_a dsx/dsy", "Create ps_2_a texldd", "Create ps_2_a chain"};
    if (!shaders2a[slot])
        TRY(names[slot], IDirect3DDevice9_CreatePixelShader(dev, code[slot], &shaders2a[slot]));
    BOOL mip = pass == PS_EXPLICIT;
    if (mip && !ps2a_mips && !ps2a_upload()) return FALSE;
    return ps2x_quad(pass, shaders2a[slot], mip ? ps2a_mips : texture, mip);
}
