// Different formats and row strides on one repeatedly overwritten
// allocation. Sample all 8/16-bit codes in the point-filtered case.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Interleave values below zero and above one so bilinear filtering
// before and after clamping gives different colours.
static void metal_float_texel(uint8_t *p, unsigned f, unsigned index)
{
    static const uint16_t words[] = {0xb800, 0x3e00, 0x3400, 0x3a00, 0x3c00, 0, 0xb400, 0x4000};
    static const float values[] = {-.5f, 1.5f, .25f, .75f, 1.f, 0.f, -.25f, 2.f};
    unsigned step = f < RS8_R32F ? 2 : 4;
    for (unsigned j = 0; j < rs8_float_bytes(f); j += step) {
        unsigned k = (index >> j) & 7;
        if (step == 2) memcpy(p+j, &words[k], 2);
        else memcpy(p+j, &values[k], 4);
    }
}

// Standard channels, then three layouts each for FP, wide UNORM and signed formats (including CxV8U8).
// Exercise a padded square, a wide base level and its final 1x1 mip.
static void metal_channels(bool linear, bool compute, bool replay, unsigned layout)
{
    bool snorm = layout >= 7, unorm = layout >= 4 && !snorm, floating = layout && layout < 4;
    bool wide = layout && (layout - 1) % 3 != 0;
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
    unsigned first = snorm ? RS8_A2W10V10U10 : floating ? RS8_R16F : unorm ? RS8_A2B10G10R10 : RS8_L8;
    unsigned end = snorm ? RS8_SNORM_END : floating ? RS8_FLOAT_END : unorm ? RS8_CHANNEL_END : RS8_A2B10G10R10;
    for (unsigned f = first; f < end; ++f) {
        unsigned i = f - first, x = (i%4)*N, y = (i/4)*N;
        static const unsigned widths[] = {512,1024,2048,4096,2048,4096};
        unsigned n = rs8_pixel_bytes(f), w = wide ? (snorm ? 4096 : widths[i]) : N, h = wide ? 4 : N;
        unsigned end_offset = XPDM_HEAP;
        q.image = (RS8Image){.width=w, .height=h, .format=f};
        for (;;) {
            unsigned pitch = wide ? (w*n+15)&~15u : n*(w+1);
            assert(rs8_append_level(&q.image, end_offset, pitch));
            uint8_t *p = (uint8_t *)a.pixels + end_offset;
            for (unsigned k = 0; k < w*h; ++k) {
                unsigned v = (k+(q.image.levels-1)*65537u) * 0x9e3779b1u;
                uint8_t *dst = p + pitch*(k/w) + n*(k%w);
                if (floating) metal_float_texel(dst, f, v);
                else if (n == 8) {
                    unsigned words[] = {v, k * 0x632be5abu + 7};
                    memcpy(dst, words, sizeof words);
                } else memcpy(dst, &v, n);
            }
            end_offset += pitch*h;
            if (!wide || w == 1) break;
            w >>= 1;
            h = h > 1 ? h >> 1 : 1;
        }
        if (layout && layout % 3 == 0) {
            q.style.stage.u = 1 | RS8_MIP_EXT | ((q.image.levels-1) << 11);
            q.style.stage.mip = 2;
        }
        assert(rs8_layer_ok(&q.image, &q.style.stage));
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
        assert(!!(rs8_queue.region.features & RS8_NEEDS_EXTENDED) == (snorm || floating || f == RS8_ABGR16));
        memset((uint8_t *)a.pixels + XPDM_HEAP, 0x5a, end_offset-XPDM_HEAP);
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
