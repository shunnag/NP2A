// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// One bit from each sampler identifies a skipped or duplicated stage.
// Bump tests cross the boundary between the two map arrays. Exercise
// both submission paths and replay after the guest overwrites the data.
static void fixed_eight(bool compute, bool replay)
{
    enum { W = 128, H = 96 };
    unsigned saved = state;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    ND2 cpu = {.pixels = d.pixels, .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && cpu.gpu && !rs8_pending());
    RS8Packet q = {.op=RS8_CASCADE8, .version=RS8_VERSION_XRGB, .size=sizeof q,
        .width=W, .height=H, .cards=1, .count=2, .preserve_winding=1,
        .style={.cull=1, .shade=2, .test=1, .compare=3, .reference=255}};
    RS8Target ref, test;
    assert(rs8_target(&ref,NULL,1,&cpu,&q) && rs8_target(&test,NULL,1,&d,&q));
    compute_only = compute;
    for (unsigned mode = 0; mode < 8; ++mode) {
        unsigned stages = 7 + (mode & 1), last = stages - 1;
        bool bump = mode & 2, project = mode & 4;
        RS8PS20State storage = {0};
        RS8PSState *env = &storage.base;
        env->model20 = RS8_FIXED_WIDE;
        env->program.phase14 = 1;
        env->program.addressing = stages;
        env->program.coords = env->program.samples = (1u << stages)-1;
        if (project) env->projection = 3u << (3*last);
        unsigned expected = 0;
        for (unsigned j = 0; j < stages; ++j) {
            unsigned offset = XPDM_HEAP + 16*j;
            RS8PSMap *map = rs8_ps_mutable(env, j);
            map->stage = (RS8Stage){.u=3,.v=3,.min=1,.mag=1,.mip=1,
                .color=j ? 7u : 2u,.color1=2,.color2=1,.alpha=2,.alpha1=2};
            map->face[0] = (RS8Image){.width=2,.height=1,.levels=1,.pitch={8},
                                      .format=RS8_8888,.offset={offset}};
            unsigned value = 1u << j;
            d.pixels[offset/4] = 0xff000000 | value;
            d.pixels[offset/4+1] = 0xff000000 | (value << 8);
            if (bump && j + 1 == last) {
                map->stage.color = RS8_BUMP;
                map->bump[0] = .5f;
                map->face[0].format = RS8_X8L8V8U8;
                d.pixels[offset/4] = 127;
            } else {
                if (bump && j == last) map->stage.min = 2;
                expected |= value << ((j == last && (bump || project)) ? 8 : 0);
            }
        }
        env->legacy_steps = rs8_legacy_steps(env);
        assert(env->legacy_steps == (bump ? 1u << (last-1) : 0));
        RS8Vertex v[6];
        quad(v,-.5f,-.5f,W,H,1);
        RS8PSFace extra[2] = {0};
        RS8PSBatch batch = {.position=v, .face=extra, .visible=2, .capacity=2};
        for (unsigned j = 0; j < 6; ++j)
            for (unsigned k = 0; k < stages; ++k)
                extra[j/3].v[j%3].t[k] = (RS8Color){.25f,.25f,.375f,1};
        memset(d.gpu,0,ND2_GPU_BYTES);
        memset(cpu.gpu,0,ND2_GPU_BYTES);
        for (unsigned j = 0; j < 2; ++j) {
            assert(rs8_ps_coords(env, v+3*j, extra+j));
            rs8_raster(&ref, v+3*j, env, extra+j);
        }
        for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x)
            assert((ref.view[0].xrgb[x + y*ref.view[0].stride] & 0xffffff) == expected);
        unsigned before = submissions;
        assert(rs8_ps_enqueue(&test,env,&batch));
        memset(&storage,0,sizeof storage);
        memset((uint8_t *)d.pixels+XPDM_HEAP,0,128);
        failed = false;
        fail = replay;
        rs8_flush();
        assert(submissions == before+1 && failed == fail && !rs8_pending());
        fail = false;
        assert(!memcmp(d.gpu,cpu.gpu,ND2_GPU_BYTES));
    }
    compute_only = false;
    free(cpu.gpu);
    free(d.gpu);
    free(d.pixels);
    state = saved;
}
