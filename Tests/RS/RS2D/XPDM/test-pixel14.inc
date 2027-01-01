// Shader model 1.4. Check results independently of the shared CPU/Metal
// implementation. All colors and coordinate boundaries here are exact.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void ps_math14(void)
{
    enum { r = 0x80e40000u, v = 0x90e40000u, c = 0xa0e40000u, t = 0xb0e40000u,
           out = 0x800f0000u, rgb = 0x80070000u, rg = 0x80030000u };
    RS8PSState s = {0};
    RS8PSFace f = {0};
    RS8Color w = {1,0,0,0}, a = {.25f,.5f,.75f,1}, b = {1,.75f,.5f,.25f}, got;
    s.constants[0] = (RS8Color){.25f,.5f,.75f,1};
    s.constants[1] = (RS8Color){1,.25f,0,1};
    const uint16_t pixels[] = {0xf800,0x07e0,0x001f,0xffff,0x001f};
    const uint8_t *ram = (const uint8_t *)pixels;
    float z = 0;
    RS8Color step = {0};
    RS8PS14Code fn;
#define PS14_FN(...) do { unsigned words[] = {RS8_PS14, __VA_ARGS__}; \
    fn.size = sizeof words / sizeof *words; memcpy(fn.code, words, sizeof words); } while (0)
#define PS14_EXEC() (got = a, rs8_ps14_decode(&s.program, &fn) && \
    rs8_ps_fragment_at(ram, &s, &f, w, &got, b, false, step, &z, 0))
    // CND compares each lane separately, with a strict threshold.
    PS14_FN(80,out,v,v,v+1);
    assert(PS14_EXEC() && got.x == 1 && got.y == .75f && got.z == .75f && got.w == 1);
    assert(s.program.phase14 == 1 && !s.program.address14 && !s.program.samples);
    PS14_FN(1,out | 0x03000000u,c, 1,rgb | 0x0d000000u,r, 0x40000001u,0x8e080000u,0x80000000u);
    assert(PS14_EXEC() && got.x == .25f && got.y == .5f && got.z == .75f && got.w == .5f);
    // Texture read from t5 with projective divide. The sampler is r4.
    f.v[0].t[5] = (RS8Color){1.5f,.5f,.5f,2};
    s.map[4].face[0] = (RS8Image){.width=2, .height=2, .format=RS8_565, .levels=1, .pitch={4}};
    s.map[4].stage = (RS8Stage){.min=1, .mag=1, .u=3, .v=3};
    s.map[5] = s.map[4];
    PS14_FN(66,out+4,0xbaf40005u, 1,out,r+4);
    assert(PS14_EXEC() && !got.x && got.y == 1 && !got.z && got.w == 1);
    assert(s.program.samples == 16 && s.program.coords == 32 && s.program.address14 == 1);
    PS14_FN(64,rg+4,0xbaf40005u, 1,out,r+4);
    assert(PS14_EXEC() && got.x == .75f && got.y == .25f && !got.z);
    PS14_FN(64,rgb+4,0xb0f40005u, 1,out | 0x0f000000u,r+4);
    assert(PS14_EXEC() && got.x == .75f && got.y == .25f && got.z == 1);
    // Snapshot r5 before the first read in phase two overwrites it.
    f.v[0].t[5] = (RS8Color){.375f,.125f,.5f,1};
    PS14_FN(64,rgb+5,t+5, RS8_PHASE, 66,out+5,t, 66,out+4,0x89e40005u, 1,out,r+4);
    assert(PS14_EXEC() && !got.x && got.y == 1 && !got.z);
    assert(s.program.phase14 == 2 && s.program.addressing == 1 &&
           s.program.address14 == 2 && s.program.samples == 48 && s.program.coords == 33);
    // The projected derivative spans two texels only after dividing by Z.
    f.v[1].t[5] = (RS8Color){.875f,.125f,.5f,1};
    step.x = 1;
    s.map[4].face[0].levels = 2;
    s.map[4].face[0].offset[1] = 8;
    s.map[4].face[0].pitch[1] = 2;
    s.map[4].stage.mip = 2;
    assert(PS14_EXEC() && !got.x && !got.y && got.z == 1);
    step.x = .5f;
    assert(PS14_EXEC() && !got.x && got.y == 1 && !got.z);
    // BEM takes the destination stage's matrix. An unused texture on
    // that stage does not imply an identity or a zero matrix.
    s.map[5].bump[0] = .5f;
    s.map[5].bump[1] = .25f;
    s.map[5].bump[3] = -1;
    PS14_FN(89,rg+5,c,c+1, RS8_PHASE, 1,out,r+5);
    assert(PS14_EXEC() && got.x == .75f && got.y == .5f && !got.w &&
           s.program.bump14 == 32 && !s.program.samples);
    // Phase two uses r5.r / r5.g even with no color texture bound.
    PS14_FN(1,out+5,c, RS8_PHASE, 87,out+5, 1,out,v);
    assert(PS14_EXEC() && s.program.writes_depth && z == .5f && got.y == .5f);
    s.constants[0].y = 0;
    assert(PS14_EXEC() && z == 1);
    fn.code[9] = r + 5;
    assert(!rs8_ps14_decode(&s.program, &fn));
    PS14_FN(64,rgb+1,t, RS8_PHASE, 65,out+1, 1,out,c);
    f.v[0].t[0].z = -.25f;
    assert(rs8_ps14_decode(&s.program, &fn) && !PS14_EXEC());
    PS14_FN(65,0xb00f0000u, 1,out,c);
    assert(rs8_ps14_decode(&s.program, &fn) && !PS14_EXEC());
    f.v[0].t[0].z = 0;
    assert(PS14_EXEC());
    // The guest and host use this same bounded parser.
#define PS14_REJECT(...) do { PS14_FN(__VA_ARGS__); assert(!rs8_ps14_decode(&s.program, &fn)); } while (0)
    PS14_REJECT(1,out+6,v);
    PS14_REJECT(1,out,r+6);
    PS14_REJECT(1,out,c+8);
    PS14_REJECT(1,out,t);
    PS14_REJECT(1,out,v, RS8_PHASE, 1,out,v);
    PS14_REJECT(1,out,c, RS8_PHASE, RS8_PHASE, 1,out,v);
    PS14_REJECT(1,out,c, RS8_PHASE);
    PS14_REJECT(64,rgb,t+6);
    PS14_REJECT(64,rgb,0xbaf40000u);
    PS14_REJECT(66,out,t, 66,out+1,0xb0f40000u);
    PS14_REJECT(66,out,0xb9e40000u);
    PS14_REJECT(66,out,r);
    PS14_REJECT(1,out,c, RS8_PHASE, 66,out,r+1);
    PS14_REJECT(1,out,c, RS8_PHASE, 66,out,0x89e40000u, 66,out+1,0x89e40000u, 66,out+2,0x89e40000u);
    PS14_REJECT(87,out+5, 1,out,c);
    PS14_REJECT(1,out+5,c, RS8_PHASE, 87,out+4, 1,out,c);
    PS14_REJECT(89,rg,c,c+1);
    PS14_REJECT(89,rg,c,c+1, 89,rg+1,c,c+1, RS8_PHASE, 1,out,v);
    PS14_REJECT(1,out,c, 66,out,t);
    PS14_REJECT(1,out,c, 0x40000001u,rgb+1,r);
    PS14_REJECT(1,out,c, 1,out,c, 1,out,c, 1,out,c, 1,out,c, 1,out,c, 1,out,c, 1,out,c, 1,out,c);
    PS14_REJECT(66,out,t, 66,out,t, 66,out,t, 66,out,t, 66,out,t, 66,out,t, 66,out,t);
    PS14_REJECT(4,out,v,c);
    // Every slot occupied, including an alpha co-issue on each
    // arithmetic instruction. No guest END marker in the transport.
    fn.size = 1;
    fn.code[0] = RS8_PS14;
    for (unsigned phase = 0; phase < 2; ++phase) {
        if (phase) fn.code[fn.size++] = RS8_PHASE;
        for (unsigned j = 0; j < 6; ++j) {
            fn.code[fn.size++] = 66;
            fn.code[fn.size++] = out + j;
            fn.code[fn.size++] = t + j;
        }
        for (unsigned j = 0; j < 8; ++j) {
            const unsigned pair[] = {4,rgb,r,c,c+1, 0x40000004,0x80080000u,r,c,c+1};
            memcpy(fn.code + fn.size, pair, sizeof pair);
            fn.size += sizeof pair / sizeof *pair;
        }
    }
    assert(fn.size == RS8_PS14_WORDS && rs8_ps14_decode(&s.program, &fn));
    assert(s.program.count == RS8_PS14_SLOTS && s.program.phase14 == 23 &&
           s.program.addressing == 6 && s.program.address14 == 6 && s.program.samples == 63);
    fn.size = RS8_PS14_WORDS + 1;
    assert(!rs8_ps14_decode(&s.program, &fn));
#undef PS14_REJECT
#undef PS14_EXEC
#undef PS14_FN
}
