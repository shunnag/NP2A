// GPU/CPU agreement for the programmable fragment path. Exercise all
// four samplers, kill, alpha/depth tests, cube orientation, and replay
// after both the original geometry and texture bytes have changed.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void pixel_programs(unsigned cards, bool replay, bool integrated, bool wide, bool mixed)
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
    assert(rs8_target(&ref, cpu, cards, &d, &q));
    assert(!wide || integrated);
    if (integrated) {
        if (wide) {
            q.version = RS8_VERSION_XRGB;
            assert(!rs8_target(&test, gpu, cards, &d, &q));
            ref.view[0].xrgb = calloc(width * height, sizeof(uint32_t));
            assert(ref.view[0].xrgb && ref.view[0].stride == width);
        }
        assert(cards == 1);
        d.gpu = calloc(1, ND2_GPU_BYTES);
        assert(d.gpu && rs8_target(&test, NULL, 1, &d, &q));
        for (unsigned y = 0; y < height; ++y) {
            unsigned from = y * ref.view[0].stride, to = y * test.view[0].stride;
            if (wide) {
                assert(test.view[0].xrgb);
                for (unsigned x = 0; x < width; ++x)
                    test.view[0].xrgb[to+x] = ref.view[0].xrgb[from+x] = (from+x) * 9631 & 0xffffff;
            } else memcpy(test.view[0].color + to, ref.view[0].color + from, width * 2);
            memcpy(test.view[0].depth + to, ref.view[0].depth + from, width * 2);
        }
    } else assert(rs8_target(&test, gpu, cards, &d, &q));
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
        {.size=0},
        {.size=6, .code={66,tex, 5,out,t,v0}},
        {.size=9, .code={66,tex,65,tex+1, 4,out,t,v0,c0}},
        {.size=5, .code={66,tex, 1,0x80170000u,0xb11b0000u}},
        {.size=10, .code={RS8_PS12, 9,out+1,v0,c0, 88,out,v0|0x02000000,r0+1,v0}},
        {.size=9, .code={RS8_PS12, 64,tex, 82,tex+1,t, 1,out,t+1}},
        {.size=9, .code={RS8_PS12, 64,tex, 83,tex+1,t, 1,out,t+1}},
        {.size=9, .code={RS8_PS12, 64,tex, 85,tex+1,t, 1,out,t+1}},
        {.size=15, .code={RS8_PS12, 64,tex, 73,tex+1,t, 73,tex+2,t, 86,tex+3,t, 1,out,t+3}},
        {.size=12, .code={RS8_PS13, 64,tex, 71,tex+1,t, 84,tex+2,t, 1,out,t}}
    };
    static const RS8PS14Code extended[] = {
        // Distinct destinations and input coordinates, six simultaneous samplers.
        {.size=40,.code={RS8_PS14,
            66,out,t+5, 66,out+1,t+4, 66,out+2,t+3, 66,out+3,t+2, 66,out+4,t+1, 66,out+5,t,
            2,0x8f0f0000u,r0,r0+1, 2,0x8f0f0002u,r0+2,r0+3, 2,0x8f0f0004u,r0+4,r0+5,
            18,out,r0+2,r0,r0+4, 5,out,r0,v0}},
        // Phase-one ALU, dependent read with quotient, kill and component CND.
        {.size=19,.code={RS8_PS14, 64,0x80070005u,t+4, 2,out+5,r0+5,c0,
            RS8_PHASE, 65,tex, 66,out+4,0x89e40005u, 80,out,r0+4,r0+4,v0}},
        {.size=10,.code={RS8_PS14, 64,0x80070005u,t, RS8_PHASE, 87,out+5, 1,out,c0+1}},
        {.size=19,.code={RS8_PS14, 64,0x80070005u,t+4, 89,0x80030005u,r0+5,c0,
            RS8_PHASE, 66,out+5,r0+5, 66,out+4,0xbaf40005u, 2,0x8f0f0000u,r0+4,r0+5}},
        {.size=0}, // six fixed stages
        // Two projected texture units. Use the fractional LOD from
        // the first and the detail factor from the second.
        {.size=23,.code={RS8_PS14,
            64,0x80070004u,0xb0f40000u, 66,out,0xbaf40000u,
            64,0x80070005u,0xb0f40001u, 66,out+1,0xbaf40001u,
            18,out+2,0x80550004u,r0+1,r0, 18,out,0x80000005u,r0+2,r0+1}}
    };
    const unsigned legacy = sizeof programs / sizeof *programs;
    unsigned total = legacy + (integrated ? sizeof extended / sizeof *extended : 0);
    RS8Vertex v[faces*3];
    RS8PSFace extra[faces];
    RS8PSBatch batch = {.position=v, .face=extra, .visible=faces, .capacity=faces};
    unsigned before = submissions;
    for (unsigned j = 0; j < total; ++j) {
        bool tmu = j == legacy + 5;
        uint32_t old_random = state;
        RS8PSState env = {0};
        if (j >= legacy && !extended[j - legacy].size)
            env.program = (RS8PSProgram){.addressing=6, .samples=63, .coords=63, .phase14=1};
        else if (j >= legacy) assert(rs8_ps14_decode(&env.program, extended + (j - legacy)));
        else if (programs[j].size) assert(rs8_ps_decode(&env.program, programs + j));
        else env.program = (RS8PSProgram){.addressing=4, .samples=15, .coords=15};
        env.constants[0] = (RS8Color).125f;
        env.constants[1] = (RS8Color){.25f,.5f,.75f,1.f};
        if (!j || j == 6) env.cubes = env.program.samples;
        for (unsigned unit = 0; unit < RS8_PS14_SAMPLERS; ++unit) if (env.program.samples & (1u << unit)) {
            RS8PSMap *s = env.map + unit;
            s->stage = (RS8Stage){.u=1,.v=3,.mag=2,.min=2,.mip=2,.color=unit == 2 ? 7 : 4,
                                   .color1=1,.color2=2,.alpha=2,.alpha1=1};
            if (mixed && wide && j >= legacy && unit == 4) s->stage.min = 6;
            s->bump[0] = s->bump[3] = .0625f;
            for (unsigned k = 0; k < ((env.cubes & (1u << unit)) ? 6u : 1u); ++k) {
                unsigned format = j == 3 && !unit ? RS8_V8U8 : j == 2 ? RS8_DXT5 : RS8_8888;
                if (integrated && unit == 1) {
                    if (j == 1) format = RS8_Q8W8V8U8;
                    if (j == 4) format = RS8_V16U16;
                }
                unsigned base = XPDM_HEAP + (unit * 6 + k) * 1024;
                s->face[k] = (RS8Image){.width=16, .height=16, .format=format, .levels=1,
                                         .pitch={64}, .offset={base}};
                for (unsigned i = 0; i < 1024; ++i) ram[base+i] = random_word() >> 24;
                if (tmu) {
                    RS8Stage *stage = &s->stage;
                    stage->color = rs8_tmu_word(219 | (6 << 8) | (7 << 14), 4, 1u << unit, 1);
                    stage->mip = 3;
                    rs8_set_levels(stage, 0x3e800000, 0);
                    assert(rs8_append_level(s->face, base + 1024, 32));
                    assert(rs8_append_level(s->face, base + 1280, 16));
                    assert(rs8_append_level(s->face, base + 1344, 8));
                    for (unsigned i = 1024; i < 1360; ++i) ram[base+i] = random_word() >> 24;
                }
                if (unit == 4 && (j == legacy + 1 || j == legacy + 4)) {
                    memset(ram + base + 1024, 0xc9, 256);
                    assert(rs8_append_level(&s->face[k], base + 1024, 32));
                }
            }
        }
        bool direct = j >= 8 && j < 11;
        if (direct) {
            RS8PSMap *s = env.map;
            s->stage.v = 1;
            s->face[0].format = RS8_DXT5;
            assert(rs8_append_level(s->face, XPDM_HEAP + 256, 32));
            assert(rs8_ps_dxt5_path(&env, false) == RS8_DXT5_DIRECT);
            assert(rs8_ps_dxt5_path(&env, true) == (j == 9 ? RS8_DXT5_DIRECT : RS8_DXT5_XY));
            RS8PSState volume = env;
            volume.map[0].depth = 4;
            assert(rs8_ps_dxt5_path(&volume, true) != RS8_DXT5_XY);
#define EXCLUDE_DIRECT(field, val) do { RS8PSState t = env; t.field = val; \
                                        assert(!rs8_ps_direct_dxt5(&t)); } while (0)
            EXCLUDE_DIRECT(program.addressing, 0);
            EXCLUDE_DIRECT(program.addressing, 3);
            EXCLUDE_DIRECT(program.count, 4);
            EXCLUDE_DIRECT(program.samples, 3);
            EXCLUDE_DIRECT(program.inst[0].op, 64);
            EXCLUDE_DIRECT(program.inst[0].dst, 3);
            if (j == 9) {
                EXCLUDE_DIRECT(program.inst[1].op, 66);
                EXCLUDE_DIRECT(program.inst[1].dst, 6);
            }
            EXCLUDE_DIRECT(cubes, 1);
            EXCLUDE_DIRECT(map[0].face[0].format, RS8_DXT1);
            EXCLUDE_DIRECT(map[0].face[0].levels, 0);
            EXCLUDE_DIRECT(map[0].stage.v, 3);
            EXCLUDE_DIRECT(map[0].stage.u, 3);
            EXCLUDE_DIRECT(map[0].stage.mip, 3);
            EXCLUDE_DIRECT(map[0].stage.min, 1);
            EXCLUDE_DIRECT(map[0].stage.min, 10);
            EXCLUDE_DIRECT(map[0].stage.mag, 1);
#undef EXCLUDE_DIRECT
        }
        for (unsigned i = 0; i < faces; i += 2) quad(v + i * 3, (i/2 % 4) * 64, i/8 * 32, 64, 32, 1);
        for (unsigned i = 0; i < faces; ++i) {
            for (unsigned k = 0; k < 3; ++k) {
                RS8Vertex *corner = v + 3*i + k;
                float x = corner->x / width, y = corner->y / height;
                corner->rw = j == 2 ? 1.f + x : 1.f;
                RS8Color t0 = {x - .25f, y, .875f, 1};
                if (j == 9) t0.xy *= 32;
                if (!j) t0[(i/2 % 6) >> 1] = (i/2 & 1) ? -1 : 1;
                extra[i].v[k] = (RS8PSUV){.t = {t0, {j == 9 ? x - .5f : 1.f,x,y,1}, {x,1,y,1}, {x,y,1,1}}};
                if (j >= legacy) {
                    float scale = j == legacy + 1 || j == legacy + 4 ? 16.f : 1.f;
                    extra[i].v[k].t[4] = (RS8Color){x*(mixed && wide ? 128.f : scale), y*scale, .625f, 1.f};
                    extra[i].v[k].t[5] = (RS8Color){y,x,.5f,1.f+x};
                }
                if (tmu) {
                    float scale = (float)(8u << ((i >> 1) & 3u));
                    corner->z = 0.f;
                    extra[i].v[k].t[0] = (RS8Color){x*scale, y*scale, 0, 1.f+x};
                    extra[i].v[k].t[1] = (RS8Color){x*scale, y*scale, 0, 1.5f-y*.5f};
                }
                if (env.program.writes_depth) {
                    // Alternate between a failing vertex Z and a passing
                    // shader depth, and vice versa. Early Z would drop
                    // the first set and store the wrong Z in the other.
                    bool near = !(i & 2);
                    corner->z = near ? 1.f : 0.f;
                    extra[i].v[k] = (RS8PSUV){.t = {{near ? .03125f : .9375f,1,0,1},
                                                   {1,0,0,1}, {0,1,0,1}}};
                }
            }
            assert(rs8_ps_coords(&env, v + 3*i, extra + i));
        }
        if (tmu) state = old_random;
        for (unsigned i = 0; i < faces; ++i) rs8_raster(&ref, v + 3*i, &env, extra+i);
        if (mixed && j == 0) {
            // A fixed-function command in the middle of a group must
            // ignore older programs even when the batch uses PS 1.1.
            assert(rs8_ps_enqueue(&test, &env, &batch));
            unsigned size = rs8_queue.used;
            unsigned attributes = sizeof env + sizeof extra;
            for (unsigned i = 0; i < faces; ++i) rs8_triangle(&ref, v + 3*i);
            assert(rs8_enqueue(&test, v));
            assert(rs8_queue.map.materials[1].program == 0);
            for (unsigned i = 0; i < faces; ++i) rs8_raster(&ref, v + 3*i, &env, extra+i);
            assert(rs8_ps_enqueue(&test, &env, &batch));
            assert(rs8_queue.used == size + attributes);
            // Rebinding a mutable cube must resnapshot the changed face only.
            memset(ram + XPDM_HEAP, 0x8f, 1024);
            for (unsigned i = 0; i < faces; ++i) rs8_raster(&ref, v + 3*i, &env, extra+i);
        }
        assert(rs8_ps_enqueue(&test, &env, &batch) && rs8_queue.region.features ==
               (RS8_PIXEL_PROGRAM | (wide ? RS8_WIDE_TARGET : 0)));
        assert(rs8_queue.map.materials[rs8_queue.materials - 1].direct_dxt5 == direct);
        if (mixed && j == 0)
            assert(rs8_queue.used == 3 * (sizeof env + sizeof extra) + 7 * 1024);
        memset(v, 0, sizeof v);
        memset(extra, 0, sizeof extra);
        memset(&env, 0, sizeof env);
        memset(ram + XPDM_HEAP, 0, 36 * 1024);
        if (mixed && j + 1 < total) {
            assert(submissions == before);
            continue;
        }
        fail = replay;
        rs8_flush();
        fail = false;
        assert(submissions == before + 1 && !rs8_pending());
        before = submissions;
        if (integrated) {
            for (unsigned y = 0; y < height; ++y) {
                unsigned a = y * ref.view[0].stride, b = y * test.view[0].stride;
                if (wide) assert(!memcmp(test.view[0].xrgb+b, ref.view[0].xrgb+a, width * 4));
                else assert(!memcmp(test.view[0].color + b, ref.view[0].color + a, width * 2));
                assert(!memcmp(test.view[0].depth + b, ref.view[0].depth + a, width * 2));
            }
        } else same(cpu, gpu, cards, 801 + j);
    }
    printf("RS3D ps_1_1 to ps_1_%u: %u cards, %s, six cube faces, DXT, %u samplers and Z exact\n",
           integrated ? 4 : 3, integrated ? 0 : cards, replay ? "replay" : "Metal", integrated ? 6 : 4);
    if (mixed) puts("RS-GPU: fixed and programmable draws in one submission, texture rebinding exact");
    if (integrated) puts("RS-GPU: projected Glide detail and split LOD factors exact");
    if (wide) {
        free(ref.view[0].xrgb);
        puts("RS-GPU: six samplers, X8R8G8B8 blending and Z16 exact");
    }
    free(d.gpu);
    free(gpu);
    free(cpu);
    free(ram);
}

static bool sparse_enqueue(const RS8Target *r, const RS8PSState *ps, const RS8PSBatch *batch)
{
    return ps ? rs8_ps_enqueue(r, ps, batch) : rs8_fixed_planes(r, batch);
}

// One draw mixes RGBA8 and clipped colors, including consecutive planes.
// Surround it with ordinary materials, overwrite every caller allocation,
// then compare normal submission and a forced replay with immediate CPU.
static void sparse_pixel_colors(unsigned mode, RS8PSState *ps)
{
    enum { W = 256, H = 96, F = 8 };
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    ND2 cpu = {.pixels = d.pixels, .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && cpu.gpu && !rs8_pending());
    unsigned saved = state;
    unsigned shade = (mode & 4) ? RS8_SHADE_PERSPECTIVE : (mode & 2) ? 1 : 2;
    RS8Packet q = {.op = RS8_PS_DRAW, .version = RS8_VERSION_XRGB, .size = sizeof q,
        .width = W, .height = H, .cards = 1, .count = F, .preserve_winding = 1,
        .style = {.cull=1, .shade=shade, .fog=(mode>>3)&1, .fog_color=0x80aa22}};
    RS8Target ref, test;
    assert(rs8_target(&ref,NULL,1,&cpu,&q) && rs8_target(&test,NULL,1,&d,&q));
    if (!ps) {
        q.op = RS8_DRAW;
        q.style.stage.color = q.style.stage.alpha = 1;
        if (mode & 8 || (mode & 32 && mode & 1)) {
            // Include non-aligned texture ends and matches that must
            // be invalidated when the last color plane forces a flush.
            q.image = (RS8Image){.width=1, .height=1, .levels=1, .pitch={4}, .format=RS8_8888};
            d.pixels[0] = 0xffbedbc3;
            q.style.stage = (RS8Stage){.color=4, .color1=2, .color2=1, .alpha=2, .alpha1=2,
                                       .u=1, .v=1, .mag=1, .min=1};
            if (mode & (2|32)) test.next = ref.next = (RS8Layer){.image=q.image, .stage=q.style.stage};
        }
    } else if (ps->model20) q.op = RS8_PS20_DRAW;
    RS8Vertex v[3*F];
    RS8PSFace extra[F] = {0};
    RS8ClipColors planes[3] = {{.face=1}, {.face=2}, {.face=6}};
    RS8PSBatch batch = {.position=v, .face=extra, .visible=F, .capacity=F};
    unsigned before = submissions;
    compute_only = (mode & 16) != 0;
    bool boundary = (mode & 32) != 0;
    for (unsigned i = 0; i < 3; ++i) {
        for (unsigned j = 0; j < F/2; ++j) quad(v+6*j, 64*j-.5f, 32*i-.5f, 64, 32, 1);
        if (i == 1) {
            batch.colors = (RS8ClipBatch){.data=planes, .used=3, .capacity=3};
            // None of these invalid lists may flush the ordinary draw
            // or consume space in its texture snapshot.
            unsigned used = rs8_queue.used;
            RS8PSBatch bad = batch;
            bad.colors.used = F + 1;
            assert(!sparse_enqueue(&test, ps, &bad));
            bad.colors.used = 3;
            bad.colors.data = NULL;
            assert(!sparse_enqueue(&test, ps, &bad));
            planes[2].face = F;
            assert(!sparse_enqueue(&test, ps, &batch));
            planes[2].face = 2;
            assert(!sparse_enqueue(&test, ps, &batch));
            planes[2].face = 6;
            if (!ps) {
                test.third.image.levels = 1;
                assert(!rs8_fixed_planes(&test, &batch));
                test.third.image.levels = 0;
            }
            assert(rs8_queue.materials == 1 && submissions == before && rs8_queue.used == used);
            if (boundary) {
                // Space for the whole draw except its last plane.
                unsigned extra_bytes = ps ? rs8_ps_bytes(ps) + F*sizeof(RS8PSFace) : 0;
                rs8_queue.used = RS8_SNAPSHOT - extra_bytes - 2*sizeof(RS8ClipColors);
                assert(!(rs8_queue.used & 15) && rs8_queue.used > used);
            }
            for (unsigned j = 0; j < 3; ++j) {
                RS8ClipColors *p = planes+j;
                RS8Vertex *t = v+3*p->face;
                if (j != 1) rs8_reverse(t,NULL);
                for (unsigned k = 0; k < 3; ++k) {
                    float f = shade == 1 ? .625f : .75f*k-.25f;
                    t[k].rw = (k+1)*.5f;
                    t[k].diffuse = t[k].secondary = 0;
                    p->diffuse[k] = (RS8Color){f,1.f-f,.5f,1.f};
                    p->secondary[k] = (RS8Color){1.f-f,.25f,f,q.style.fog ? .5f*k : 1.f};
                }
            }
        } else batch.colors = (RS8ClipBatch){0};
        unsigned next = 0;
        for (unsigned j = 0; j < F; ++j) {
            ref.colors = rs8_face_colors(&batch.colors,&next,j);
            rs8_raster(&ref, v+3*j, ps, ps ? extra+j : NULL);
        }
        rs8_submit_expanded(&test, &q, ps, &batch);
        unsigned flushed = boundary && i != 0;
        assert(rs8_pending() && submissions == before+flushed && rs8_queue.materials == i+1-flushed);
        for (unsigned j = 0; j < F; ++j) {
            unsigned offset = rs8_queue.map.faces[(i-flushed)*F+j].colors;
            assert(!!offset == (i == 1 && (j == 1 || j == 2 || j == 6)));
            if (offset) assert(!(offset&15) && offset <= rs8_queue.used-sizeof(RS8ClipColors));
        }
    }
    memset(v, 0, sizeof v);
    memset(planes, 0, sizeof planes);
    memset(extra, 0, sizeof extra);
    if (ps) memset(ps, 0, rs8_ps_bytes(ps));
    failed = false;
    fail = mode & 1;
    rs8_flush();
    assert(failed == fail && submissions == before+1+boundary);
    fail = compute_only = false;
    assert(!memcmp(d.gpu,cpu.gpu,ND2_GPU_BYTES));
    free(cpu.gpu);
    free(d.gpu);
    free(d.pixels);
    state = saved;
}
