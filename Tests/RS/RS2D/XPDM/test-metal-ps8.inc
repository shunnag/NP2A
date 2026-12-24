// GPU/CPU agreement for the programmable fragment path. Exercise all
// four samplers, kill, alpha/depth tests, cube orientation, and replay
// after both the original geometry and texture bytes have changed.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void pixel_programs(unsigned cards, bool replay)
{
    enum { width = 256, height = 128, faces = 32 };
    V2Card *cpu = calloc(cards, sizeof *cpu), *gpu = calloc(cards, sizeof *gpu);
    uint8_t *ram = calloc(1, XPDM_BYTES);
    assert(cpu && gpu && ram);
    board(cpu, cards, width, height);
    memcpy(gpu, cpu, cards * sizeof *cpu);
    ND2 d = {.pixels = (uint32_t *)ram};
    RS8Packet q = {.version=RS8_VERSION, .size=sizeof q, .cards=cards,
                   .width=width, .height=height, .count=faces,
                   .style={.cull=1, .shade=2, .z=1, .compare_z=4, .write_z=1,
                           .test=1, .compare=7, .reference=80, .blend=1, .source=5, .destination=6}};
    RS8Target ref, test;
    assert(rs8_target(&ref, cpu, cards, &d, &q) && rs8_target(&test, gpu, cards, &d, &q));
    enum { t = 0xb0e40000u, tex = 0xb00f0000u, out = 0x800f0000u,
           v0 = 0x90e40000u, c0 = 0xa0e40000u, r0 = 0x80e40000u };
    static const RS8PSCode programs[] = {
        {.size=5, .code={66,tex, 1,out,t}},
        {.size=10, .code={65,tex, 66,tex+1, 66,tex+2, 5,out,t+1,t+2}},
        {.size=13, .code={66,tex, 66,tex+1, 66,tex+2, 66,tex+3, 4,out,t+1,t+2,t+3}},
        {.size=9, .code={66,tex, 67,tex+1,t, 2,out,t+1,c0}},
        {.size=15, .code={66,tex, 66,tex+1, 66,tex+2, 18,out,t,t+1,t+2, 5,out,r0,v0}},
        {.size=8, .code={64,tex, 1,0x80070000u,t, 0x40000001u,0x80080000u,0x90ff0000u}},
        {.size=14, .code={64,tex, 73,tex+1,t, 73,tex+2,t, 74,tex+3,t, 1,out,t+3}},
        {.size=0}
    };
    RS8Vertex v[faces*3];
    RS8PSFace extra[faces];
    RS8PSBatch batch = {.position=v, .face=extra, .visible=faces, .capacity=faces};
    for (unsigned j = 0; j < sizeof programs / sizeof *programs; ++j) {
        RS8PSState env = {0};
        if (programs[j].size) assert(rs8_ps_decode(&env.program, programs + j));
        else env.program = (RS8PSProgram){.addressing=4, .samples=15, .coords=15};
        env.constants[0] = (RS8Color).125f;
        if (!j || j == 6) env.cubes = env.program.samples;
        for (unsigned unit = 0; unit < 4; ++unit) if (env.program.samples & (1u << unit)) {
            RS8PSMap *s = env.map + unit;
            s->stage = (RS8Stage){.u=1,.v=3,.mag=2,.min=2,.mip=2,.color=unit == 2 ? 7 : 4,
                                   .color1=1,.color2=2,.alpha=2,.alpha1=1};
            s->bump[0] = s->bump[3] = .0625f;
            for (unsigned k = 0; k < ((env.cubes & (1u << unit)) ? 6u : 1u); ++k) {
                unsigned format = j == 3 && !unit ? RS8_V8U8 : j == 2 ? RS8_DXT5 : RS8_8888;
                unsigned base = XPDM_HEAP + (unit * 6 + k) * 1024;
                s->face[k] = (RS8Image){.width=16, .height=16, .format=format, .levels=1,
                                         .pitch={64}, .offset={base}};
                for (unsigned i = 0; i < 1024; ++i) ram[base+i] = random_word() >> 24;
            }
        }
        for (unsigned i = 0; i < faces; i += 2) quad(v + i * 3, (i/2 % 4) * 64, i/8 * 32, 64, 32, 1);
        for (unsigned i = 0; i < faces; ++i) {
            for (unsigned k = 0; k < 3; ++k) {
                RS8Vertex *corner = v + 3*i + k;
                float x = corner->x / width, y = corner->y / height;
                corner->rw = j == 2 ? 1.f + x : 1.f;
                RS8Color t0 = {x - .25f, y, .875f, 1};
                if (!j) t0[(i/2 % 6) >> 1] = (i/2 & 1) ? -1 : 1;
                extra[i].v[k] = (RS8PSUV){.t = {t0, {1,x,y,1}, {x,1,y,1}, {x,y,1,1}}};
            }
            assert(rs8_ps_coords(&env, v + 3*i, extra + i));
        }
        for (unsigned i = 0; i < faces; ++i) rs8_raster(&ref, v + 3*i, &env, extra+i);
        unsigned before = submissions;
        assert(rs8_ps_enqueue(&test, &env, &batch) && rs8_queue.region.features == RS8_PIXEL_PROGRAM);
        memset(v, 0, sizeof v);
        memset(extra, 0, sizeof extra);
        memset(&env, 0, sizeof env);
        memset(ram + XPDM_HEAP, 0, 24 * 1024);
        fail = replay;
        rs8_flush();
        fail = false;
        assert(submissions == before + 1 && !rs8_pending());
        same(cpu, gpu, cards, 801 + j);
    }
    printf("RS3D ps_1_1: %u cards, %s, six cube faces, DXT, four samplers, Z and counters exact\n",
           cards, replay ? "replay" : "Metal");
    free(gpu);
    free(cpu);
    free(ram);
}
