// Direction derivatives must stay on the current cube face, including
// when the two pixels used for a derivative choose different faces.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { CUBE_FIXED, CUBE_PROJECT, CUBE_PS11, CUBE_PS14, CUBE_PHASE, CUBE_PS20, CUBE_PROGRAMS };

enum { SPATIAL_2D=2, SPATIAL_CUBE=3, SPATIAL_VOLUME=4 }; // D3DSTT_*
static void spatial_program8(RS8PS20State *s, unsigned mode, unsigned type)
{
    enum { r0 = 0x80e40000u, t0 = 0xb0e40000u, out = 0x800f0000u, tex = 0xb00f0000u };
    RS8PSState *p = &s->base;
    unsigned mask = type == SPATIAL_CUBE ? 1u : type == SPATIAL_VOLUME ? rs8_volume_bit(0) : 0;
    if (mode == CUBE_PS11) {
        RS8PSCode fn = {.size=5, .code={66,tex,1,out,t0}};
        assert(rs8_ps_decode(&p->program, &fn));
    } else if (mode == CUBE_PS14) {
        RS8PS14Code fn = {.size=4, .code={RS8_PS14,66,out,t0}};
        assert(rs8_ps14_decode(&p->program, &fn));
    } else if (mode == CUBE_PHASE) {
        RS8PS14Code fn = {.size=8, .code={RS8_PS14,64,0x80070001,t0,RS8_PHASE,66,out,r0+1}};
        assert(rs8_ps14_decode(&p->program, &fn));
    } else if (mode == CUBE_PS20) {
        RS8PS20Code fn = {.size=13, .code={
            0x0200001f,0x80000000u,tex, 0x0200001f,0x80000000u | (type << 27),0xa00f0800u,
            0x03000042,out,t0,0xa0e40800u, 0x02000001,0x800f0800u,r0}};
        RS8PS20Info info;
        assert(rs8_ps20_decode(&info, s->inst, &fn) && info.cubes == mask && info.samples == 1);
        p->model20 = 1;
        p->program.count = info.count;
        p->program.coords = info.coords;
        p->program.samples = info.samples;
        s->helpers = info.dependent;
        s->outputs = info.outputs;
    } else {
        p->program.samples = p->program.addressing = p->program.coords = 1;
        if (mode == CUBE_PROJECT) p->projection = 4;
    }
    p->cubes = mask;
    p->map[0].stage = (RS8Stage){.color=2,.color1=2,.alpha=2,.alpha1=2,.min=1,.mag=1,.mip=2,.u=3,.v=3};
}

static void cube_program8(RS8PS20State *s, unsigned mode, unsigned base)
{
    spatial_program8(s,mode,SPATIAL_CUBE);
    RS8PSState *p = &s->base;
    for (unsigned j = 0; j < 6; ++j) {
        unsigned at = base + 176*j;
        p->map[0].face[j] = (RS8Image){.width=8, .height=8, .levels=4, .format=RS8_565,
            .offset={at,at+128,at+160,at+168}, .pitch={16,8,4,2}};
    }
}

static void cube_levels8(uint16_t *pixels)
{
    for (unsigned j = 0; j < 6; ++j) {
        for (unsigned i = 0; i < 88; ++i)
            pixels[j*88+i] = i < 64 ? 0xf800 : i < 80 ? 0x07e0 : i < 84 ? 0x001f : 0xffff;
    }
}

// One pixel spans 16 texels on a single face. Four are red, the
// other twelve blue. A sample at the centre alone would see red.
enum { CUBE_SPAN_WORDS = 1364, CUBE_SPAN_CASES = 9 };

static void cube_span8(RS8PS20State *s, unsigned mode, unsigned base, uint16_t *pixels, unsigned test)
{
    static const unsigned limits[] = {1,2,4,8,16,16,16,8,16};
    cube_program8(s,mode,base);
    RS8PSMap *m = &s->base.map[0];
    m->stage.min = 3;
    m->stage.mag = 2;
    rs8_set_anisotropy(&m->stage,limits[test]);
    if (test == 5) m->stage.mip = 1;
    if (test == 6) rs8_set_levels(&m->stage,0,2);
    if (test == 7) {
        m->stage.mip = 3;
        rs8_set_levels(&m->stage,0x3f000000,0); // +0.5
    }
    for (unsigned j = 0; j < 6; ++j) {
        unsigned at = base + 2*j*CUBE_SPAN_WORDS;
        m->face[j] = (RS8Image){.width=32, .height=32, .levels=5, .format=RS8_565,
            .offset={at,at+2048,at+2560,at+2688,at+2720}, .pitch={64,32,16,8,4}};
        uint16_t *p = pixels + j*CUBE_SPAN_WORDS;
        for (unsigned y = 0; y < 32; ++y) for (unsigned x = 0; x < 32; ++x) {
            bool stripe = (x+10)%16 < 4 || (y+10)%16 < 4;
            p[y*32+x] = stripe ? 0xf800 : 0x001f;
        }
        for (unsigned i = 1024; i < CUBE_SPAN_WORDS; ++i)
            p[i] = i < 1280 ? 0x07e0 : i < 1344 ? 0x001f : i < 1360 ? 0xffff : 0xffe0;
    }
}

// Twelve strips. Vary each of the two minor coordinates per face.
static RS8Color cube_span_coord8(unsigned strip, float t)
{
    RS8Color v = {0,0,0,1};
    v[strip/4] = strip & 2 ? -1.f : 1.f;
    v[(strip/4 + 1 + (strip&1)) % 3] = t;
    return v;
}

// Last case: a tap span centred on a clamped edge covers only
// two red texels. The next pixel lies in the middle of the face.
static float cube_span_t8(unsigned test, unsigned row)
{
    return row - (test == 8 ? 1.f : .5f);
}

static unsigned cube_span_rgb8(unsigned test, unsigned row)
{
    // Mip 4, 3, 2, 1 then all 16 taps at mip 0 with and without
    // mips, MAXMIPLEVEL 2 and halfway between mips 1 and 2.
    static const unsigned expected[] = {
        0xffff00,0xffffff,0x0000ff,0x00ff00,0x4000bf,0x4000bf,0x0000ff,0x008080
    };
    if (test == 8) return row ? 0x4000bf : 0x2000df;
    return expected[test];
}

// All final destinations have constant input coordinates. Only the
// register read by the address instruction varies across the quad.
enum { STEP_AR = CUBE_PROGRAMS, STEP_GB, STEP_RGB, STEP_BEM, STEP_BEML,
       STEP_DP3, STEP_2D, STEP_CUBE, STEP_SPEC, STEP_VSPEC, STEP_CHAIN, STEP_VOLUME, STEP_PROGRAMS };

static void dependent_program8(RS8PS20State *s, unsigned mode, unsigned base, uint16_t *pixels)
{
    enum { tex=0xb00f0000u, t0=0xb0e40000u, out=0x800f0000u };
    RS8PSState *p = &s->base;
    cube_program8(s, CUBE_FIXED, base);
    unsigned j = 1;
    RS8PSCode fn;
    if (mode == STEP_CHAIN) {
        j = 2;
        fn = (RS8PSCode){.size=11, .code={64,tex,69,tex+1,t0,69,tex+2,t0+1,1,out,t0+2}};
    } else if (mode == STEP_2D) {
        j = 2;
        fn = (RS8PSCode){.size=11, .code={64,tex,71,tex+1,t0,72,tex+2,t0,1,out,t0+2}};
    } else if (mode == STEP_SPEC) {
        j = 3;
        fn = (RS8PSCode){.size=15, .code={64,tex,73,tex+1,t0,73,tex+2,t0,76,tex+3,t0,0xa0e40000u,1,out,t0+3}};
        p->constants[0].x = 1;
    } else if (mode == STEP_CUBE || mode == STEP_VSPEC) {
        j = 3;
        unsigned op = mode == STEP_CUBE ? 74 : 77;
        fn = (RS8PSCode){.size=14, .code={64,tex,73,tex+1,t0,73,tex+2,t0,op,tex+3,t0,1,out,t0+3}};
    } else {
        const unsigned op[] = {69,70,82,67,68,83};
        fn = (RS8PSCode){.size=9, .code={RS8_PS12,64,tex,mode == STEP_VOLUME ? 82 : op[mode-STEP_AR],tex+1,t0,1,out,t0+1}};
    }
    assert(rs8_ps_decode(&p->program, &fn));
    p->cubes = mode == STEP_RGB || j == 3 ? 1u << j : 0;
    p->map[j] = p->map[0];
    p->map[0] = (RS8PSMap){0};
    p->map[j].bump[0] = p->map[j].bump[5] = 1;
    if (mode == STEP_CHAIN) {
        // Use four red values in the space reserved for the second face.
        // The first dependent read must produce a result in both neighbours.
        p->map[1].face[0] = (RS8Image){.width=4,.height=4,.levels=1,.format=RS8_565,
            .offset={base+176},.pitch={8}};
        p->map[1].stage = (RS8Stage){.min=1,.mag=2,.mip=1,.u=3,.v=3};
        for (unsigned n = 0; n < 16; ++n) pixels[88+n] = (uint16_t)((n/4) << 14);
    }
    if (mode == STEP_VOLUME) {
        p->cubes = rs8_volume_bit(j);
        p->map[j].depth = 8;
        p->map[j].address_w = 3;
        p->map[j].face[0] = (RS8Image){.width=4,.height=4,.levels=4,.format=RS8_565,
            .offset={base,base+256,base+288,base+292},.pitch={8,4,2,2}};
        for (unsigned n = 0; n < 147; ++n)
            pixels[n] = n < 128 ? 0xf800 : n < 144 ? 0x07e0 : n < 146 ? 0x001f : 0xffff;
    }
    p->legacy_steps = rs8_legacy_steps(p);
    assert(p->legacy_steps == (mode == STEP_CHAIN ? 6u : 1u << j));
}

static void dependent_input8(RS8PSUV *in, unsigned mode, float y)
{
    float u = y * .25f;
    in->t[0] = (RS8Color){1, 0, u, 1};
    if (mode == STEP_AR || mode == STEP_BEM || mode == STEP_BEML || mode == STEP_CHAIN)
        in->t[0].x = u + .125f;
    if (mode == STEP_RGB || mode == STEP_CUBE) in->t[0].z = 2.f * u;
    if (mode == STEP_DP3) in->t[1].z = 1;
    if (mode >= STEP_2D && mode <= STEP_VSPEC) {
        in->t[1].x = in->t[1].w = 1;
        in->t[2][mode == STEP_2D ? 2 : 1] = 1;
        in->t[3].z = 1;
    }
}
