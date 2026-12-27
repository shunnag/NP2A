// Exercise independent W addressing, a 1x1xN mip tail and a footprint
// entirely along Z. Compare the delayed Metal draw and CPU replay with
// analytically chosen colours after overwriting the original allocation.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void volume_program(unsigned program, unsigned mode, unsigned filter, bool replay)
{
    enum { W = 64, H = 16 };
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1,
                   .width=W, .height=H, .count=2, .style={.cull=1, .shade=2}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    RS8PS20State state20 = {0};
    RS8PSState *ps = &state20.base;
    unsigned sampler = program == 3 ? 15 : 0;
    if (!program) {
        ps->program.addressing = 1;
    } else if (program == 1) {
        RS8PSCode fn = {.size=5,.code={66,0xb00f0000,1,0x800f0000,0xb0e40000}};
        assert(rs8_ps_decode(&ps->program, &fn));
    } else if (program == 2) {
        RS8PS14Code fn = {.size=4,.code={RS8_PS14,66,0x800f0000,0xb0e40000}};
        assert(rs8_ps14_decode(&ps->program, &fn));
    } else {
        RS8PS20Code fn = {.size=13, .code={
            0x0200001f,0x80000000,0xb00f0000, 0x0200001f,0xa0000000,0xa00f080f,
            0x03000042,0x800f0000,0xb0e40000,0xa0e4080f, 0x02000001,0x800f0800,0x80e40000}};
        RS8PS20Info info;
        assert(rs8_ps20_decode(&info, state20.inst, &fn) && info.cubes == 0x80000000u);
        state20.outputs = info.outputs;
        ps->model20 = 1;
        ps->program.count = info.count;
    }
    ps->cubes = rs8_volume_bit(sampler);
    ps->program.samples = 1u << sampler;
    ps->program.coords = 1;
    RS8PSMap *map = rs8_ps_mutable(ps, sampler);
    map->stage = (RS8Stage){.color=2,.color1=2,.alpha=2,.alpha1=2,.u=3,.v=3,
                            .min=filter ? 2 : 1,.mag=filter ? 2 : 1,.mip=3};
    if (filter == 2) rs8_set_levels(&map->stage, 0x3f000000, 0); // +0.5
    map->depth = 16;
    map->address_w = mode;
    map->border = 0xff101010;
    RS8Image *image = map->face;
    *image = (RS8Image){.width=4,.height=2,.format=RS8_8888};
    unsigned at = XPDM_HEAP;
    for (unsigned i = 0; i < 5; ++i) {
        unsigned w = rs8_volume_dim(4,i), h = rs8_volume_dim(2,i), dcount = 16 >> i;
        unsigned pitch = 4*w + 12;
        assert(rs8_append_level(image, at, pitch));
        for (unsigned z = 0; z < dcount; ++z) {
            unsigned value = 32 + i*32 + 8*z;
            for (unsigned y = 0; y < h; ++y) {
                for (unsigned x = 0; x < w; ++x) d.pixels[at/4+x] = 0xff000000 | value*0x10101;
                at += pitch;
            }
        }
        at += 16;
    }
    assert(rs8_volume_valid(image, 16, XPDM_HEAP, at-16));
    assert(!rs8_volume_valid(image, 16, XPDM_HEAP, at-17));
    RS8Vertex v[6];
    RS8PSFace extra[2] = {0};
    uint32_t seed = state;
    quad(v, 0, 0, W, H, 1);
    state = seed;
    for (unsigned j = 0; j < 6; ++j) {
        float z = v[j].x / (filter == 2 ? 4.f : 32.f) - .5f;
        extra[j/3].v[j%3].t[0] = (RS8Color){.5f,.5f,z,1.f};
    }
    for (unsigned i = 0; i < 2; ++i) assert(rs8_ps_coords(ps, v + i*3, extra+i));
    RS8PSBatch batch = {.position=v, .face=extra, .visible=2, .capacity=2};
    assert(rs8_ps_enqueue(&target, ps, &batch));
    memset((uint8_t *)d.pixels + XPDM_HEAP, 0xee, at - XPDM_HEAP);
    fail = replay;
    failed = false;
    rs8_flush();
    fail = false;
    assert(failed == replay);
    for (unsigned x = 0; x < W; ++x) {
        float z = x / (filter == 2 ? 4.f : 32.f) - .5f;
        unsigned expected = 0;
        for (unsigned i = filter == 2 ? 2 : 0; i <= (filter == 2 ? 3u : 0u); ++i) {
            int n = 16 >> i;
            float coord = z*n - (filter ? .5f : 0.f);
            int first = (int)floorf(coord);
            float sum = 0;
            for (int j = 0; j <= !!filter; ++j) {
                int k = first + j;
                if (mode == 1) k = (k + n) % n;
                if (mode == 2) {
                    k = (k + 2*n) % (2*n);
                    if (k >= n) k = 2*n - 1 - k;
                }
                if (mode == 5 && k < 0) k = -1 - k;
                if (mode == 3 || mode == 5) k = k < 0 ? 0 : k < n ? k : n-1;
                float value = k < 0 || k >= n ? 16 : 32 + 32*i + 8*k;
                float t = coord - first;
                sum += value * (!filter ? 1.f : j ? t : 1.f-t);
            }
            expected += (unsigned)sum;
        }
        if (filter == 2) expected /= 2;
        for (unsigned y = 0; y < H; ++y) {
            unsigned got = target.view[0].xrgb[y * ND2_GPU_PITCH + x] & 0xffffff;
            assert(got == expected * 0x10101);
        }
    }
    free(d.pixels);
    free(d.gpu);
}
