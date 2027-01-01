// All 25 U/V pairs share one submission and reuse the same texture.
// Compare independent raster paths including the fractional border taps.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void metal_address8(bool dxt, bool linear, bool compute, bool replay, bool srgb)
{
    enum { N = 64, W = 5 * N };
    unsigned saved = state, before = submissions, passes = rendered;
    state = 38;
    ND2 a = {.pixels=calloc(1, XPDM_BYTES), .gpu=calloc(1, ND2_GPU_BYTES)};
    ND2 b = {.pixels=a.pixels, .gpu=calloc(1, ND2_GPU_BYTES)};
    assert(a.pixels && a.gpu && b.gpu && !rs8_pending());
    if (srgb) {
        memset(a.gpu, 0x79, ND2_GPU_BYTES);
        memset(b.gpu, 0x79, ND2_GPU_BYTES);
    }
    for (unsigned i = 0; i < 15; ++i) a.pixels[XPDM_HEAP/4+i] = random_word();
    RS8Packet q = {.op=RS8_DRAW, .version=RS8_VERSION_XRGB, .size=sizeof q,
                   .cards=1, .width=W, .height=W, .count=2,
                   .style={.cull=1, .shade=2, .stage={.color=2, .color1=2, .alpha=2, .alpha1=2,
                            .min=linear+1, .mag=linear+1, .mip=1}},
                   .image={.width=dxt ? 8 : 5, .height=dxt ? 4 : 3, .format=dxt ? RS8_DXT5 : RS8_8888,
                           .levels=1, .offset={XPDM_HEAP}, .pitch={dxt ? 32 : 20}}};
    RS8Target ref, test;
    assert(rs8_target(&ref, NULL, 1, &a, &q) && rs8_target(&test, NULL, 1, &b, &q));
    compute_only = compute;
    for (unsigned i = 0; i < 25; ++i) {
        unsigned x = i%5, y = i/5;
        RS8Stage *stage = &q.style.stage;
        stage->u = x+1;
        stage->v = y+1;
        rs8_set_sampler(stage, random_word(), srgb && i % 4 != 1);
        if (srgb) {
            q.style.blend = RS8_DEST_ALPHA | (i % 4 ? RS8_POST_SRGB : 0);
            if (i % 4 == 3) {
                q.style.blend |= 1 | 16 | rs8_alpha_channels(1, 2, 1);
                q.style.source = 5;
                q.style.destination = 6;
            }
        }
        assert(rs8_layer_ok(&q.image, stage, XPDM_BYTES));
        RS8Vertex v[6];
        quad(v, x*N, y*N, N, N, 1);
        for (unsigned j = 0; j < 6; ++j) {
            v[j].rw = 1.f;
            v[j].u = v[j].x > x*N ? 2.f : -2.f;
            v[j].v = v[j].y > y*N ? 2.f : -2.f;
        }
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v+3);
        assert(rs8_enqueue(&test, v));
    }
    fail = replay;
    failed = false;
    rs8_flush();
    fail = compute_only = false;
    assert(failed == replay && submissions == before+1 && rendered == passes + !compute);
    assert(!memcmp(a.gpu, b.gpu, ND2_GPU_BYTES));
    free(a.gpu);
    free(b.gpu);
    free(a.pixels);
    state = saved;
}
