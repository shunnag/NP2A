// Ten different formats and row strides on one repeatedly overwritten
// allocation. Sample all 8/16-bit codes in the point-filtered case.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void metal_channels(bool linear, bool compute, bool replay)
{
    enum { N = 256, W = 1024, H = 768 };
    unsigned saved = state, before = submissions, passes = rendered;
    ND2 a = {.pixels=calloc(1, XPDM_BYTES), .gpu=calloc(1, ND2_GPU_BYTES)};
    ND2 b = {.pixels=a.pixels, .gpu=calloc(1, ND2_GPU_BYTES)};
    assert(a.pixels && a.gpu && b.gpu && !rs8_pending());
    RS8Packet q = {.op=RS8_DRAW, .version=RS8_VERSION_XRGB, .size=sizeof q,
                   .cards=1, .width=W, .height=H, .count=2,
                   .style={.cull=1, .shade=2, .blend=RS8_DEST_ALPHA,
                           .stage={.color=2, .color1=2, .alpha=2, .alpha1=2,
                                   .u=1, .v=1, .min=linear+1, .mag=linear+1, .mip=1}},
                   .image={.width=N, .height=N, .levels=1, .offset={XPDM_HEAP}}};
    RS8Target ref, test;
    assert(rs8_target(&ref, NULL, 1, &a, &q) && rs8_target(&test, NULL, 1, &b, &q));
    compute_only = compute;
    for (unsigned f = RS8_L8; f < RS8_CHANNEL_END; ++f) {
        unsigned i = f - RS8_L8, x = (i%4)*N, y = (i/4)*N;
        unsigned n = rs8_channel_bytes(f), pitch = n*(N+1);
        q.image.format = f;
        q.image.pitch[0] = pitch;
        assert(rs8_layer_ok(&q.image, &q.style.stage));
        uint8_t *p = (uint8_t *)a.pixels + XPDM_HEAP;
        for (unsigned k = 0; k < N*N; ++k) {
            unsigned v = k * 0x9e3779b1u;
            memcpy(p + pitch*(k/N) + n*(k%N), &v, n);
        }
        RS8Vertex v[6];
        quad(v, x-.5f, y-.5f, N, N, 1);
        for (unsigned j = 0; j < 6; ++j) {
            v[j].rw = 1.f;
            v[j].u = (v[j].x > x) + (linear ? .25f / N : 0.f);
            v[j].v = (v[j].y > y) - (linear ? .5f / N : 0.f);
        }
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v+3);
        assert(rs8_enqueue(&test, v));
        memset(p, 0x5a, pitch*N);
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
