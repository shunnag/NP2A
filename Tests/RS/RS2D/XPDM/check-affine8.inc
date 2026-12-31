// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// In a 2x1 alpha ramp from 0 to 253, U=.5 evaluates to exactly
// 126.5, which rounds up to 127. One small step to the left must
// fail the test. The affine coordinates are dyadic at all vertices.
// Check interior samples to avoid depending on edge inclusion rules.
static void affine_alpha(void)
{
    enum { N = 48, COLS = 18, ROWS = 10, TILES = COLS * ROWS };
    ND2 d = {.pixels=calloc(1, XPDM_BYTES), .gpu=calloc(1, ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu);
    d.pixels[XPDM_HEAP/4] = 0x00ffffff;
    d.pixels[XPDM_HEAP/4+1] = 0xfdffffff;
    RS8Packet q = {.op=RS8_DRAW, .version=RS8_VERSION, .size=sizeof q, .cards=1,
        .width=COLS*N, .height=ROWS*N, .count=TILES,
        .style={.z=1, .write_z=1, .compare_z=8, .test=1, .compare=7, .reference=127, .shade=2, .cull=1,
                .stage={.color=2, .color1=2, .alpha=2, .alpha1=2, .u=3, .v=3, .min=2, .mag=2, .mip=1}},
        .image={.width=2, .height=1, .levels=1, .format=RS8_8888, .offset={XPDM_HEAP}, .pitch={8}}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q) && rs8_style_ok(&q, XPDM_BYTES));
    RS8Vertex v[3*TILES];
    unsigned cases = 0;
    for (int slope = 0; slope < 2; ++slope) for (int step = -1; step <= 1; ++step) {
        float u = (slope ? 0.f : .5f) + step * 0x1p-19f;
        for (int i = 0; i < TILES; ++i) {
            int x = i % COLS, y = i / COLS;
            for (int j = 0; j < 3; ++j) {
                v[3*i+j] = (RS8Vertex){.x=x*N+(j==1 ? 12+2*x : 0), .y=y*N+(j==2 ? 9+4*y : 0),
                    .z=.25f, .rw=.125f, .u=u+(j==1 ? slope : 0), .v=.5f};
            }
        }
        memset(d.gpu, 0, ND2_GPU_BYTES);
#ifdef RS8_METAL
        unsigned before = submissions, passes = rendered;
        bool replay = fail;
        failed = false;
        assert(!rs8_pending() && rs8_enqueue(&target, v));
        rs8_flush();
        assert(submissions == before+1 && failed == replay);
        assert(rendered == passes + !compute_only);
#else
        for (int i = 0; i < TILES; ++i) rs8_triangle(&target, v+3*i);
#endif
        const RS8View *view = target.view;
        for (int x = 0; x < COLS; ++x) for (int y = 0; y < ROWS; ++y)
            for (int j = 1; 2*j < 9+4*y; ++j) {
                unsigned at = (y*N+j)*view->stride+x*N+6+x;
                assert(view->depth[at] == (step >= 0 ? rs8_z(.25f) : 0));
                assert(view->color[at] == (step >= 0 ? 0xffff : 0));
                ++cases;
            }
    }
    assert(cases == 14040);
    printf("RS-GPU affine alpha ramp: %u midpoint and neighbour samples OK\n", cases);
    free(d.gpu);
    free(d.pixels);
}
