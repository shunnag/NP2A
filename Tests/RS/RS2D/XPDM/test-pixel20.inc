// Exercise both ends of the register files and reproduce writes and
// texture gradients without a D3D runtime or a GPU.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void ps_math20(void)
{
    RS8PS20State s = {0};
    RS8PS20Info info;
    RS8PS20Code code;
    RS8PSFace face = {0};
    RS8Color w = {1,0,0,0}, a = {.25f,.5f,.75f,1}, zero = {0}, got;
    float depth = -1.f;
#define PS20_FN(...) do { unsigned words[] = {__VA_ARGS__}; code.size = sizeof words / 4; \
    memcpy(code.code, words, sizeof words); } while (0)
#define PS20_BAD(...) do { PS20_FN(__VA_ARGS__); assert(!rs8_ps20_decode(&info, s.inst, &code)); } while (0)
    enum { mov=0x02000001, output=0x800f0800u, c0=0xa0e40000u, r0=0x80e40000u, tmp=0x800f0000u };
    PS20_BAD(mov,output,c0+32);
    PS20_BAD(mov,output,r0+12);
    PS20_BAD(mov,tmp+12,c0, mov,output,c0);
    PS20_BAD(mov,output+1,c0);
    PS20_BAD(mov,output,c0, mov,output+2,c0);
    PS20_BAD(mov,output,c0, mov,output,c0, mov,output+1,c0);
    PS20_BAD(mov,output+1,c0, mov,output^0x20000,c0);
    PS20_BAD(mov,output,c0^0x10000, mov,output+1,c0);
    PS20_BAD(mov,output,c0, mov,output+4,c0);
    PS20_BAD(mov,output,c0, mov,output+1,c0, mov,output+1,c0);
    PS20_BAD(mov,output,c0, mov,(output+1)^0x10000,c0);
    PS20_BAD(mov,output,c0, mov,output+1,c0^0x10000);
    PS20_BAD(mov,output,c0, mov,output+1,c0|0x01000000);
    PS20_BAD(mov,output,c0, 0x03000005,output+1,c0,c0);
    PS20_BAD(mov,output,0x90e40000u); // v0 undeclared
    PS20_BAD(mov,output,c0 | 0x2000);
    PS20_BAD(0x03000001,output,c0);
    PS20_BAD(0x03000014,tmp,c0,c0+29,mov,output,r0);
    PS20_BAD(0x03000017,tmp,c0,r0+10,mov,output,r0);
    PS20_BAD(0x0200001f,0x80000000,0xb00f0008, mov,output,c0);
    PS20_BAD(0x0200001f,0x90000000,0xa00f0810, mov,output,c0);
    PS20_BAD(0x0200001f,0xa8000000,0xa00f0800, mov,output,c0); // reserved sampler type
    PS20_FN(0x0200001f,0xa0000000,0xa00f0800, mov,output,c0); // declared but unused volume
    assert(rs8_ps20_decode(&info, s.inst, &code) && !info.samples && !info.cubes);
    PS20_BAD(0x03000042,tmp,r0,0xa0e40800,mov,output,r0); // undeclared sampler
    PS20_BAD(0x01000041,0x800f000c,mov,output,c0);
    PS20_BAD(0x10000000, mov,output,c0);
    PS20_BAD(0x01000028,0xe0e40800,mov,output,c0); // IF
    PS20_FN(0x0200001f,0x80000000,0x900f0000,
            0x03000014,tmp+11,0x90e40000,c0+28, // m4x4 r11,v0,c28
            0x02000001,0x8008000b,0xa000001c, // replace alpha with c28.x
            mov,output,r0+11);
    assert(rs8_ps20_decode(&info, s.inst, &code));
    s.base.program.count = info.count;
    for (unsigned i = 0; i < 4; ++i) s.constants[28+i][3-i] = 1.f;
    got = a;
    assert(rs8_ps20_fragment(NULL, &s, &face, w, &got, zero, false, zero, &depth, (RS8PS20Steps){0}));
    assert(got.x == 1 && got.y == .75f && got.z == .5f && got.w == 0);
    assert(depth == -1.f && info.count == 3);
    PS20_FN(mov,tmp,c0+1, mov,output+1,r0, mov,tmp,c0+2, mov,output+3,c0+3,
            mov,output,c0, mov,output+2,r0);
    assert(rs8_ps20_decode(&info, s.inst, &code) && info.outputs == 15);
    s.base.program.count = info.count;
    RS8Color extra[3];
    for (unsigned i = 0; i < 4; ++i) s.constants[i] = (RS8Color){.25f*i, .5f, .75f, 1.f};
    assert(rs8_ps20_shade(NULL, &s, &face, w, &got, zero, false, zero, &depth, (RS8PS20Steps){0}, extra, NULL, 0));
    assert(!got.x && extra[0].x == .25f && extra[1].x == .5f && extra[2].x == .75f);
    assert(rs8_ps20_fragment(NULL, &s, &face, w, &got, zero, false, zero, &depth, (RS8PS20Steps){0}));
    assert(!got.x && got.w == 1);
    s.outputs = info.outputs;
    for (unsigned i = 0; i < 4; ++i) s.constants[i] = (RS8Color){-.5f,1.5f,2.f,-1.f};
    for (unsigned mask = 0; mask < 16; ++mask) {
        assert(rs8_ps20_shade(NULL,&s,&face,w,&got,zero,false,zero,&depth,(RS8PS20Steps){0},extra,NULL,mask));
        for (unsigned i = 0; i < 4; ++i) {
            RS8Color v = i ? extra[i-1] : got;
            if (mask & (1u<<i)) assert(v.x == -.5f && v.y == 1.5f && v.z == 2.f && v.w == -1.f);
            else assert(!v.x && v.y == 1.f && v.z == 1.f && !v.w);
        }
    }
    RS8Color e = {1,0,0,0}, f = {0,1,0,0};
    assert(rs8_ps20_alu(33,e,f,zero).z == 1.f);
    assert(rs8_ps20_alu(90,a,a,e).x == 1.3125f);
    assert(rs8_ps20_alu(88,-a,e,f).y == 1.f);
    assert(rs8_ps20_alu(88,zero,e,f).x == 1.f);
    assert(rs8_ps20_alu(19,-a,e,f).y == .5f);
    assert(rs8_ps20_alu(35,-a,e,f).z == .75f);
    assert(rs8_ps20_alu(36,2*f,e,f).y == 1.f);
    assert(rs8_ps20_alu(37,zero,e,f).x == 1.f && rs8_ps20_alu(37,zero,e,f).y == 0.f);
    assert(rs8_ps20_alu(14,2*e,e,f).z == 4.f && rs8_ps20_alu(15,-4*e,e,f).y == 2.f);
    assert(rs8_ps20_alu(6,4*e,e,f).z == .25f && rs8_ps20_alu(7,-4*e,e,f).y == .5f);
    assert(rs8_ps20_alu(32,-2*e,3*e,f).z == 8.f);
    // The two budgets are independent even if the encoded page has room.
    PS20_FN(mov,output,c0);
    for (unsigned i = 0; i < 63; ++i) {
        code.code[code.size++] = mov;
        code.code[code.size++] = tmp;
        code.code[code.size++] = c0;
    }
    for (unsigned i = 0; i < 32; ++i) {
        code.code[code.size++] = 0x01000041;
        code.code[code.size++] = tmp;
    }
    assert(rs8_ps20_decode(&info, s.inst, &code) && info.count == 96);
    code.code[code.size++] = 0;
    assert(!rs8_ps20_decode(&info, s.inst, &code));
    code.code[code.size-1] = 0x01000041;
    code.code[code.size++] = tmp;
    assert(!rs8_ps20_decode(&info, s.inst, &code));
    code.size = RS8_PS20_WORDS+1;
    assert(!rs8_ps20_decode(&info, s.inst, &code));
#undef PS20_BAD
#undef PS20_FN
}

#include "test-pixel2b.inc"
#include "test-pixel2a.inc"
#include "test-pixel-flow20.inc"
#include "test-pixel-dynamic20.inc"
#include "test-pixel30.inc"

static void pixel_draw20(ND2 *d)
{
    ps_math20();
    ps_math2b(d);
    ps_math2a();
    ps_flow20(d);
    ps_diverge20();
    ps_math30(d);
    Machine *m = d->context;
    BYTE *ram = (BYTE *)m->pages;
    enum { addr = 0xf91, vertices = 0x1e20, image = 0x1f81 };
    _Static_assert(193 + sizeof(RS8PSDraw) <= addr && addr + sizeof(RS8PS20Code) <= vertices &&
                   vertices + 4 * 88 <= image && image + sizeof(RS8Volume) <= 8192, "fixture");
    RS8PSDraw call = {.pixel = {.program = 0x4000 + addr}};
    RS8Packet *q = &call.vertex.triple.env.dual.model.packet;
    *q = (RS8Packet){.size = sizeof *q, .version = RS8_VERSION, .cards = 1, .op = RS8_PS20_DRAW,
        .width = 8, .height = 8, .vertices = 0x4000 + vertices, .stride = 88, .bytes = 352,
        .fvf = 0x80000804u, .primitive = RS8_STRIP, .count = 2,
        .style = {.cull=3, .shade=2, .z=1, .write_z=1, .compare_z=2}};
    RS8PS20Code code = {.size=21, .code={
        0x0200001f, 0x80000000, 0xb00f0007, 0x0200001f, 0x90000000, 0xa00f080f,
        0x02000001, 0x800f000b, 0xa0e4001f, 0x01000041, 0x800f000b,
        0x03010042, 0x800f000b, 0xb0e40007, 0xa0e4080f,
        0x02000001, 0x900f0800, 0xb0aa0007, 0x02000001, 0x800f0800, 0x80e4000b}};
    code.stages[15] = (RS8Stage){.min=1, .mag=1, .u=3, .v=3, .mip=1};
    code.stages[7].coord = 7;
    code.maps[15] = 0x4000 + image;
    RS8Image im = {.width=2, .height=1, .format=RS8_565, .levels=1, .pitch={4}, .offset={XPDM_HEAP}};
    const uint16_t colors[] = {0xf800,0x07e0};
    float v[4][22] = {{1,1,.75f,1}, {7,1,.75f,1}, {1,7,.75f,1}, {7,7,.75f,1}};
    for (unsigned i = 0; i < 4; ++i) {
        v[i][18] = .75f;
        v[i][20] = .25f;
        v[i][21] = 2.f;
    }
    memcpy(ram + vertices, v, sizeof v);
    memcpy(ram + image, &im, sizeof im);
    memcpy((BYTE *)d->pixels + XPDM_HEAP, colors, sizeof colors);
    for (unsigned pos = 0; pos < 8*ND2_GPU_PITCH; ++pos) {
        d->gpu[pos] = 0x1f;
        d->gpu[ND2_GPU_WORDS + pos] = 32768;
    }
    // TEXKILL still needs the sign of c31.w. Ignore the unused c0 NaN
    // and keep the other lanes of c31 when one component is exceptional.
    code.constants[0][1] = 0x7fc00001;
    code.constants[31][2] = 0x7f800000;
    for (unsigned i = 0; i < 2; ++i) {
        code.constants[31][3] = i ? 0x7fc00000u : 0xbf800000u;
        memcpy(ram + addr, &code, sizeof code);
        assert(pixel_issue(d, &call) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
            unsigned at = ND2_GPU_PITCH*y + x;
            bool hit = i && x && y && x < 7 && y < 7;
            assert(d->gpu[at] == (hit ? 0xf800 : 0x1f));
            assert(d->gpu[ND2_GPU_WORDS + at] == (hit ? 16384 : 32768));
        }
    }
    call.pixel.cubes = 1u << 15;
    assert(pixel_issue(d, &call) == ND2_INVALID);
    call.pixel.cubes = 0;
    code.stages[7].coord = 8;
    memcpy(ram + addr, &code, sizeof code);
    assert(pixel_issue(d, &call) == ND2_INVALID);
    code.stages[7].coord = 7;
    m->deny = 1;
    assert(pixel_issue(d, &call) == ND2_INVALID);
    m->deny = 0;
    // TEXLDP also divides Z. The four-component coordinate t7 selects
    // slice 1, in the last allocation that fits in the heap.
    code.code[4] = 0xa0000000;
    memcpy(ram + addr, &code, sizeof code);
    q->style.compare_z = 8;
    RS8Volume volume = {.image={.width=2,.height=1,.format=RS8_8888,.levels=1,
        .offset={XPDM_BYTES-8*16},.pitch={16}}, .depth=8, .address_w=3};
    uint32_t data[32] = {[0]=0xffff0000, [4]=0xff00ff00, [8]=0xff0000ff};
    memcpy((BYTE *)d->pixels + volume.image.offset[0], data, sizeof data);
    memcpy(ram + image, &volume, sizeof volume);
    assert(pixel_issue(d, &call) == ND2_INVALID); // mismatched declaration
    call.pixel.cubes = 0x80008000u;
    assert(pixel_issue(d, &call) == ND2_INVALID);
    call.pixel.cubes = 0x80000000u;
    assert(pixel_issue(d, &call) == ND2_OK);
    assert(d->gpu[3*ND2_GPU_PITCH+3] == 0x07e0);
    // The same padded slice also describes two signed UV texels.
    // G=0xff supplies a small negative V. Missing blue is one.
    RS8Volume signed_uv = volume;
    signed_uv.image.format = RS8_V8U8;
    memcpy(ram + image, &signed_uv, sizeof signed_uv);
    assert(pixel_issue(d, &call) == ND2_OK && d->gpu[3*ND2_GPU_PITCH+3] == 0x001f);
    memcpy(ram + image, &volume, sizeof volume);
    assert(pixel_issue(d, &call) == ND2_OK && d->gpu[3*ND2_GPU_PITCH+3] == 0x07e0);
    for (unsigned i = 0; i < 12; ++i) {
        RS8Volume bad = volume;
        switch (i) {
        case 0: bad.image.offset[0] += 4; break;
        case 1: bad.depth = 9; break; // one slice beyond the heap
        case 2: bad.depth = 256; break;
        case 3: bad.image.pitch[0] = 4; break;
        case 4: bad.address_w = 6; break;
        case 5: bad.image.format = RS8_COLOR_ONLY; break;
        case 6: bad.image.levels = RS8_LODS + 1; break;
        case 7: bad.depth = 0; break;
        case 8: bad.image.format = RS8_DXT1; bad.image.pitch[0] = 12; break;
        case 9: bad.image.format = RS8_DXT5; bad.image.pitch[0] = 8; break;
        case 10: bad.image.format = RS8_V8U8; bad.image.pitch[0] = 2; break;
        case 11: bad.image.format = RS8_Q8W8V8U8; bad.image.pitch[0] = 4; break;
        }
        memcpy(ram + image, &bad, sizeof bad);
        assert(pixel_issue(d, &call) == ND2_INVALID && d->gpu[3*ND2_GPU_PITCH+3] == 0x07e0);
    }
    volume.depth = 3; // TEXLDP at the same W now selects slice 0.
    memcpy(ram + image, &volume, sizeof volume);
    assert(pixel_issue(d, &call) == ND2_OK && d->gpu[3*ND2_GPU_PITCH+3] == 0xf800);
    puts("RS-GPU ps_2_0: t7, s15, r11, c31, TEXKILL.W, TEXLDP, D16 and split code page OK");
}
