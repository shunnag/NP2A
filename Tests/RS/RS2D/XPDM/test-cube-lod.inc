// Direction derivatives must stay on the current cube face, including
// when the two pixels used for a derivative choose different faces.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { CUBE_FIXED, CUBE_PROJECT, CUBE_PS11, CUBE_PS14, CUBE_PHASE, CUBE_PS20, CUBE_PROGRAMS };

static void cube_program8(RS8PS20State *s, unsigned mode, unsigned base)
{
    enum { r0 = 0x80e40000u, t0 = 0xb0e40000u, out = 0x800f0000u, tex = 0xb00f0000u };
    RS8PSState *p = &s->base;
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
            0x0200001f,0x80000000u,tex, 0x0200001f,0x98000000u,0xa00f0800u,
            0x03000042,out,t0,0xa0e40800u, 0x02000001,0x800f0800u,r0}};
        RS8PS20Info info;
        assert(rs8_ps20_decode(&info, s->inst, &fn) && info.cubes == 1 && info.samples == 1);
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
    p->cubes = 1;
    p->map[0].stage = (RS8Stage){.color=2,.color1=2,.alpha=2,.alpha1=2,.min=1,.mag=1,.mip=2,.u=3,.v=3};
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
