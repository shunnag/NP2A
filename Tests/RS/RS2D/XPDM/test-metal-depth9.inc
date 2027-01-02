// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Adjacent strips use different depth sources and comparisons in the
// same batch. A ramp spans several W exponents, independently of RHW.
static void metal_glide_depth(bool compute, bool replay, bool fog, unsigned alpha)
{
    enum { W = 256, H = 256 };
    unsigned saved = state, before = submissions, draws = rendered;
    state = 913;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    RS8Packet q = {.op=RS8_DRAW, .version=RS8_VERSION, .size=sizeof q, .cards=1,
                   .width=W, .height=H, .count=2, .fvf=0x44};
    RS8Target gpu, cpu;
    assert(d.pixels && d.gpu && !rs8_pending() && rs8_target(&gpu, NULL, 1, &d, &q));
    uint16_t *original = d.gpu;
    d.gpu = calloc(1, ND2_GPU_BYTES);
    assert(d.gpu && rs8_target(&cpu, NULL, 1, &d, &q));
    compute_only = compute;
    for (unsigned i = 0; i < 32; ++i) {
        unsigned mode = 1 + i/8, level = i & 1 ? 65419 : 241;
        q.style = (RS8Style){.shade=2, .cull=1, .z=RS8_GLIDE_Z+mode, .write_z=1,
                             .compare_z=1+i%8, .bias=level, .stage={.color=1, .alpha=1}};
        for (unsigned y = i*8; y < i*8+8; ++y) for (unsigned x = 0; x < W; ++x) {
            unsigned at = y*ND2_GPU_PITCH+x;
            unsigned old = y & 1 ? level + x%3 - 1 : random_word() & 65535;
            cpu.view[0].depth[at] = gpu.view[0].depth[at] = (uint16_t)old;
        }
        RS8Vertex v[6];
        quad(v, -.5f, (float)(8*i)-.5f, W, 8, 1);
        for (unsigned j = 0; j < 6; ++j)
            v[j].z = v[j].x < 0 ? 0 : (mode & 1) ? 1.f : 1.f/65536;
        uint8_t table[64];
        if (fog) {
            unsigned kind = i % 4 == 0 ? 1 : i % 4 == 2 ? 3 : 2;
            q.fvf = 0xe4;
            q.style.fog = RS8_FOG_FBI | kind | (((i / 4) & 3) << 8);
            q.style.fog_color = 0x9464ae ^ (i * 0x41623);
            for (unsigned j = 0; j < 64; ++j) table[j] = (uint8_t)(i * 47 + j * 173);
            cpu.fog_table = gpu.fog_table = kind == 2 ? table : NULL;
            for (unsigned j = 0; j < 6; ++j) {
                v[j].fog = v[j].x < 0 ? (kind == 1 ? 256.f : kind == 3 ? 65536.f : 1.f) : 0.f;
                v[j].diffuse = 0xff8400ff;
            }
        }
        if (alpha) {
            static const unsigned src[] = {3,7,15,1,5,2,6,4}, dst[] = {7,3,4,15,1,2,6,0};
            unsigned factors = (src[i%8] << 2) | (dst[i%8] << 6) | (i/8);
            bool five = alpha == 2 || alpha == 4;
            if (five) {
                q.style.dither = RS8_GLIDE_1555 | factors | ((i % 3) << 10);
            } else {
                q.style.z = RS8_GLIDE_ALPHA;
                q.style.compare_z = 8;
                q.style.bias = factors;
                q.style.dither = i%3 == 1 ? RS8_GLIDE_2X2 : i%3 == 2 ? RS8_GLIDE_4X4 : 0;
            }
            if (alpha >= 3) {
                if (i % 8 == 2) factors = (8 << 2) | (9 << 6) | (i / 8);
                if (i % 8 == 6) factors = (9 << 2) | (8 << 6) | (i / 8);
                q.style.dither = (five ? RS8_GLIDE_1555 : RS8_GLIDE_EQ565) | factors |
                                  ((i % 3) << 10) | (((i / 3) % 3) << 12) | (((i / 9) % 3) << 14);
            }
            q.style.write_z = (i % 5) != 0;
            q.style.blend = i == 2 ? 0x39 : 1;
            q.style.test = i == 7;
            q.style.compare = 5;
            q.style.reference = 128;
            for (unsigned j = 0; j < 6; ++j) v[j].diffuse = five && (i & 1) ? 0x80be3463 : 0x71be3463;
            for (unsigned y = i*8; y < i*8+8; ++y) for (unsigned x = 0; x < W; ++x) {
                unsigned at = y*ND2_GPU_PITCH+x;
                cpu.view[0].color[at] = gpu.view[0].color[at] = (uint16_t)random_word();
            }
        }
        rs8_triangle(&cpu, v);
        rs8_triangle(&cpu, v+3);
        assert(rs8_enqueue(&gpu, v));
        // A later submission or CPU replay must own the old table.
        if (fog) memset(table, 0xac, sizeof table);
    }
    failed = false;
    fail = replay;
    rs8_flush();
    fail = compute_only = false;
    assert(failed == replay && submissions == before+1 && rendered == draws + !compute);
    assert(!memcmp(d.gpu, original, ND2_GPU_BYTES));
    free(d.pixels);
    free(d.gpu);
    free(original);
    state = saved;
}

// Mixed stencil states share a single batch. Compare the full private
// image, including the unused portions of both colour and depth rows.
// Check the untextured interpolation and fog before depth bias against
// a double-precision colour reference. Change parameters within one batch.
static void metal_pixel_fog(bool wide, bool compute, bool replay, bool glide)
{
    enum { W = 128, H = 256 };
    unsigned saved = state, before = submissions, draws = rendered;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    RS8Packet q = {.op=RS8_DRAW | (glide && !wide ? 0 : RS8_D24S8), .version=wide ? RS8_VERSION_XRGB : RS8_VERSION,
                   .size=sizeof q, .cards=1, .width=W, .height=H, .count=2, .fvf=0x44};
    RS8Target gpu, cpu;
    assert(d.pixels && d.gpu && !rs8_pending() && rs8_target(&gpu, NULL, 1, &d, &q));
    uint16_t *original = d.gpu;
    d.gpu = calloc(1, ND2_GPU_BYTES);
    assert(d.gpu && rs8_target(&cpu, NULL, 1, &d, &q));
    compute_only = compute;
    for (unsigned i = 0; i < 32; ++i) {
        bool eye = glide || ((i/3) & 1);
        unsigned mode = glide ? 3 : 1 + i%3, z = (i/6) & 1;
        unsigned density = i & 1 ? 0x3f000000 : 0x3f800000;
        q.style = (RS8Style){.shade=2, .cull=1, .z=z, .write_z=z, .compare_z=8, .bias=32767,
                             .stage={.color=1, .alpha=1}, .fog_color=0xff0000,
                             .fog=RS8_FOG_PIXEL | (eye ? RS8_FOG_W : 0) | mode};
        // The Glide Z plane slopes independently of RHW. Reversing a
        // signed bias must not move the fog transition even one pixel.
        if (glide) {
            q.style.z = RS8_GLIDE_Z + 1;
            q.style.write_z = 1;
            q.style.bias = i&1 ? (wide ? 0x1000000 : 0x10000) - 61 : 61;
        }
        cpu.pixel_fog = gpu.pixel_fog = (RS8PixelFog){q.style.fog & 7, eye ? 0x3f800000 : 0,
                                                    eye ? 0x40000000 : 0x3f800000, density};
        RS8Vertex v[6];
        quad(v, -.5f, (float)(8*i)-.5f, W, 8, 1);
        for (unsigned j = 0; j < 6; ++j) {
            v[j].z = glide ? (v[j].x < 0 ? .25f : .75f) : eye ? .25f : v[j].x < 0 ? 0 : 1;
            v[j].rw = v[j].x < 0 ? 1 : .5f;
            v[j].diffuse = 0xff0000ff;
        }
        rs8_triangle(&cpu, v);
        rs8_triangle(&cpu, v+3);
        assert(rs8_enqueue(&gpu, v));
        memset(&gpu.pixel_fog, 0xac, sizeof gpu.pixel_fog);
        for (unsigned x = 0; x < W; ++x) {
            double u = (x+.5)/W, depth = eye ? 1/(1-u/2) : u, t = depth/(i & 1 ? 2 : 1);
            double f = mode == 1 ? exp(-t) : mode == 2 ? exp(-t*t) : (eye ? 2 : 1) - depth;
            unsigned blue = (unsigned)(255*f+.5), rgb = ((255-blue) << 16) | blue;
            for (unsigned y = i*8; y < i*8+8; ++y) {
                unsigned at = ND2_GPU_PITCH*y+x;
                if (wide) assert((cpu.view[0].xrgb[at] & 0xffffff) == rgb);
                else assert(d.gpu[at] == v2_rgb(rgb));
                if (glide) {
                    int expected = (int)((.25 + u*.5)*(wide ? 16777216 : 65536)) + (i&1 ? -61 : 61);
                    if (wide) assert(cpu.view[0].d24s8[at] == (unsigned)expected << 8);
                    else assert(cpu.view[0].depth[at] == expected);
                }
            }
        }
    }
    failed = false;
    fail = replay;
    rs8_flush();
    fail = compute_only = false;
    assert(failed == replay && submissions == before+1 && rendered == draws + !compute);
    assert(!memcmp(d.gpu, original, ND2_GPU_BYTES));
    free(d.pixels);
    free(d.gpu);
    free(original);
    state = saved;
}

// The first column of each pair has the exact nearest D16 value.
// The second holds the adjacent value. Only the first passes EQUAL.
static void metal_d16_equal(bool compute, bool replay)
{
    enum { W = 128, H = 128, ROWS = 64 };
    unsigned saved = state, before = submissions, draws = rendered;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = calloc(1, ND2_GPU_BYTES)};
    RS8Packet q = {.op = RS8_DRAW, .version = RS8_VERSION_XRGB, .size = sizeof q, .cards = 1,
                   .width = W, .height = H, .count = 2, .fvf = 0x44,
                   .style = {.shade = 2, .cull = 1, .z = 1, .write_z = 1, .compare_z = 3,
                             .stage = {.color = 1, .alpha = 1}}};
    RS8Target target;
    assert(d.pixels && d.gpu && !rs8_pending() && rs8_target(&target, NULL, 1, &d, &q));
    RS8View view = target.view[0];
    compute_only = compute;
    unsigned expected[ROWS];
    for (unsigned i = 0; i < ROWS; ++i) {
        unsigned k = (i * 1031u) % 65535;
        float z = (float)((k + .5) / 65535.);
        expected[i] = (unsigned)((double)z * 65535 + .5);
        for (unsigned y = i*2; y < i*2+2; ++y) for (unsigned x = 0; x < W; ++x)
            view.depth[y*view.stride+x] = expected[i] ^ (x & 1);
        RS8Vertex v[6];
        quad(v, -.5f, (float)(2*i)-.5f, W, 2, 1);
        for (unsigned j = 0; j < 6; ++j) {
            v[j].z = z;
            v[j].diffuse = 0xff123456;
        }
        assert(rs8_enqueue(&target, v));
    }
    failed = false;
    fail = replay;
    rs8_flush();
    fail = compute_only = false;
    assert(failed == replay && submissions == before+1 && rendered == draws + !compute);
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned i = y*view.stride+x;
        assert(view.depth[i] == (expected[y/2] ^ (x & 1)));
        assert(view.xrgb[i] == (x & 1 ? 0 : 0x123456));
    }
    state = saved;
    free(d.gpu);
    free(d.pixels);
}

static void metal_depth9(bool wide, bool compute, bool replay, bool glide, unsigned bits, bool z20e4)
{
    unsigned saved = state, before = submissions, draws = rendered;
    state = 37;
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .gpu = malloc(ND2_GPU_BYTES)};
    assert(d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_DRAW | (bits == 1 ? RS8_D15S1 : RS8_D24S8),
                   .version = wide ? RS8_VERSION_XRGB : RS8_VERSION,
                   .size = sizeof q, .width = 131, .height = 97, .cards = 1, .count = 2};
    RS8Target gpu, cpu;
    assert(rs8_target(&gpu, NULL, 1, &d, &q));
    memset(d.gpu, 0xac, ND2_GPU_BYTES);
    for (unsigned y = 0; y < q.height; ++y) for (unsigned x = 0; x < q.width; ++x)
        if (bits == 1) gpu.view[0].depth[y*ND2_GPU_PITCH+x] = (uint16_t)random_word();
        else if (!bits || bits == 32) gpu.view[0].d24s8[y*ND2_GPU_PITCH+x] = random_word();
        else gpu.view[0].d24s8[y*ND2_GPU_PITCH+x] = (random_word() & ~255u) | ((x + y*131) & 255);
    uint16_t *original = d.gpu;
    d.gpu = malloc(ND2_GPU_BYTES);
    assert(d.gpu && rs8_target(&cpu, NULL, 1, &d, &q));
    memcpy(d.gpu, original, ND2_GPU_BYTES);
    cpu.scissor = gpu.scissor = (RS8Rect){1, 3, 130, 96};
    cpu.counting = gpu.counting = compute;
    for (unsigned i = 0; i < 32; ++i) {
        RS8Vertex v[6];
        quad(v, 0, 0, 131, 97, 1);
        q.style = (RS8Style){.shade = 2, .cull = 1, .z = !!(i % 5), .write_z = i & 1,
                             .compare_z = 1+i%8, .test = !!(i%3), .compare = 7, .reference = 113,
                             .stage = {.color = 1, .alpha = 1}};
        cpu.depth = gpu.depth = (RS8Depth9){1, 1+(i/4), 1+i%8, 1+(i+2)%8, 1+(i+5)%8,
                                            7*i, i & 2 ? 0x33 : 255, i & 4 ? 0x5a : 255};
        if (i & 2) {
            cpu.depth.d24s8 = gpu.depth.d24s8 = rs8_two_sided(8-i/4, 8-i%8, 8-(i+2)%8, 8-(i+5)%8);
            rs8_reverse(i & 1 ? v : v+3, NULL);
        }
        if (glide) {
            q.style.z = RS8_GLIDE_Z + 1 + i/8;
            q.style.bias = i & 2 ? 0xff7812 : 0x21403a;
            if (i & 4) {
                q.fvf = 0xe4;
                q.style.fog = RS8_FOG_FBI | RS8_FOG_PREFOG | 1;
                q.style.fog_color = 0x63bf1d;
                q.style.blend = RS8_DEST_ALPHA | rs8_alpha_channels(1, 2, 1) | (1 + i%3);
                q.style.source = 2;
                q.style.destination = 14;
                for (unsigned k = 0; k < 6; ++k) {
                    v[k].diffuse = 0x7100ff82;
                    v[k].fog = v[k].x < 64.f ? 0.f : 255.f;
                }
            } else q.fvf = 0;
            if ((q.style.z & 1) == 0)
                for (unsigned k = 0; k < 6; ++k) v[k].z *= 0x1p-24f;
        }
        if (bits == 4) cpu.depth = gpu.depth = rs8_stencil4(cpu.depth);
        if (i == 31) cpu.depth = gpu.depth = (RS8Depth9){.d24s8=1};
        if (!bits || bits == 32) {
            // No stencil bits. Include adjacent floats near zero and one.
            unsigned tag = bits == 32 ? RS8_UNORM_Z : RS8_FLOAT_Z;
            cpu.depth = gpu.depth = (RS8Depth9){.d24s8=1, .write_mask=tag};
            if (bits == 32) {
                float offset = (i & 2 ? -1.f : 1.f) * 0x1p-32f;
                memcpy(&cpu.output.bias, &offset, sizeof offset);
                gpu.output.bias = cpu.output.bias;
            }
            if (i & 4) for (unsigned k = 0; k < 6; ++k)
                v[k].z = i & 8 ? 0x1.fffffep-1f : 0x1.000002p-12f;
        }
        if (z20e4) {
            assert(bits == 8 && !glide);
            cpu.depth.write_mask |= RS8_Z20E4;
            gpu.depth = cpu.depth;
            if (i & 1) for (unsigned k = 0; k < 6; ++k)
                v[k].z = i & 4 ? (i & 2 ? 0x1.4p-33f : 0x1.fffffep-1f) :
                         (i & 2 ? 0x1.000008p-3f : 0x1.00000ap-3f);
        }
        if (bits == 1) {
            cpu.depth.reference &= 1;
            cpu.depth.read_mask = !!(i & 2);
            cpu.depth.write_mask = RS8_STENCIL1 | !!(i & 4);
            gpu.depth = cpu.depth;
        }
        rs8_triangle(&cpu, v);
        rs8_triangle(&cpu, v+3);
        assert(rs8_enqueue(&gpu, v));
    }
    failed = false;
    fail = replay;
    rs8_drain(compute ? &gpu : NULL);
    if (compute) assert(cpu.samples && gpu.samples == cpu.samples);
    fail = compute_only = false;
    assert(failed == replay && submissions == before+1 && rendered == draws + !compute);
    assert(!memcmp(d.gpu, original, ND2_GPU_BYTES));
    free(d.pixels);
    free(d.gpu);
    free(original);
    state = saved;
}

// Each pair of triangles has constant W and Z. Use ordinary projection
// matrices, including a translation in Z, and a subrange of the D24 plane.
// The expected depth comes from the input coordinates, not a second draw.
static void metal_constant_w(bool replay)
{
#pragma clang fp contract(off)
    enum { COLS = 12, ROWS = 8, SIDE = 32, W = COLS*SIDE, H = ROWS*SIDE, N = COLS*ROWS };
    typedef struct { float x, y, w; uint32_t diffuse; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = W, .height = H, .vertices = 0x100000, .bytes = 4*N*sizeof(Vertex),
        .indices = 0x110000, .index_stride = 6, .primitive = RS8_SINGLE, .count = 2*N,
        .stride = sizeof(Vertex), .fvf = 0x42, .style = {.cull = 1, .shade = 2,
            .stage = {.color = 1, .alpha = 1}, .z = 1, .write_z = 1, .compare_z = 8}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    RS8Transform t = {.width = W, .height = H};
    for (unsigned j = 0; j < 4; ++j) t.world[5*j] = t.view[5*j] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    const float offset = -.1f, scale[] = {1.000333f, .5125f, .11427f};
    const float range[][2] = {{0,1}, {.125f,.75f}, {.752f,.9f}};
    memcpy(&t.projection[14], &offset, 4);
    for (unsigned m = 0; m < 3; ++m) for (unsigned r = 0; r < 3; ++r) {
        memcpy(&t.projection[10], &scale[m], 4);
        memcpy(&t.near_z, &range[r][0], 4);
        memcpy(&t.far_z, &range[r][1], 4);
        Vertex *v = (Vertex *)input;
        uint16_t *ix = (uint16_t *)(input + 0x10000);
        unsigned expected[N];
        for (unsigned n = 0; n < N; ++n) {
            float w = 1.03125f + n * .171875f;
            for (unsigned j = 0; j < 4; ++j) {
                float x = (n%COLS + j%2) * SIDE - .5f, y = (n/COLS + j/2) * SIDE - .5f;
                v[4*n+j] = (Vertex){(2*x/W-1)*w, (1-2*y/H)*w, w, ~0u};
            }
            static const unsigned order[] = {0,1,2,2,1,3};
            for (unsigned j = 0; j < 6; ++j) ix[6*n+j] = 4*n + order[j];
            // Project in double, round once to a float clip coordinate,
            // then perform the separate perspective divide and viewport map.
            float clip = (float)((double)w * scale[m] + offset);
            float ndc = clip / w;
            float ref = fmaf(range[r][1] - range[r][0], ndc, range[r][0]);
            expected[n] = (unsigned)round(ref * 16777215.);
        }
        memset(target.view[0].xrgb, 0, H*target.view[0].stride*4);
        RS8View z = mesh_ramp_draw(&d, &q, &t, replay);
        for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
            unsigned at = y*z.stride + x;
            assert(z.xrgb[at] && (z.d24s8[at] >> 8) == expected[y/SIDE*COLS + x/SIDE]);
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// In clip space the two base corners have W=1, z=3/4 (or 1/4).
// The top corner crosses the eye and the near (or far) plane. The
// surviving edge lies at W=1/4. Its Y and the depth at every row can
// be computed without using either rasterizer.
static void metal_eye_depth(bool replay)
{
    enum { W = 224, H = 280 };
    typedef struct { float x, y, w; uint32_t diffuse; } Vertex;
    static const float eye[] = {-.375f, -.25f, -.125f, -.03125f, -.001f, -0x1p-16f, -0x1p-32f,
                                0.f, 0x1p-32f, 0x1p-16f, .001f, .0625f, .125f, .1875f, .23f};
    static const float range[][2] = {{0,1}, {.125f,.75f}, {.752f,.9f}};
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = W, .height = H, .vertices = 0x100000, .bytes = 3*sizeof(Vertex),
        .indices = 0x110000, .index_stride = 6, .primitive = RS8_SINGLE, .count = 192,
        .stride = sizeof(Vertex), .fvf = 0x42, .style = {.cull = 1, .shade = 2,
            .stage = {.color = 1, .alpha = 1}, .z = 1, .write_z = 1, .compare_z = 8}};
    RS8Transform t = {.width = W, .height = H};
    for (unsigned j = 0; j < 4; ++j) t.world[5*j] = t.view[5*j] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    unsigned checked = 0, total = 0;
    for (unsigned r = 0; r < sizeof range / sizeof *range; ++r) for (unsigned far = 0; far < 2; ++far)
    for (unsigned k = 0; k < sizeof eye / sizeof *eye; ++k) {
        memcpy(&t.near_z, &range[r][0], 4);
        memcpy(&t.far_z, &range[r][1], 4);
        t.projection[10] = far ? 0 : 0x3f800000;
        t.projection[14] = far ? 0x3e800000 : 0xbe800000;
        Vertex v[] = {{0,.25f,eye[k],~0u}, {-.5f,-.5f,1,~0u}, {.5f,-.5f,1,~0u}};
        memcpy(input, v, sizeof v);
        uint16_t ix[192*3] = {0,1,2};
        memcpy(input+0x10000, ix, sizeof ix);
        memset(target.view[0].xrgb, 0, H*target.view[0].stride*4);
        RS8View z = mesh_ramp_draw(&d, &q, &t, replay);
        double cut = (-.5 + .75*.75/(1.-eye[k]))/.25;
        double start = round((1.-cut)*(.5*H)*256)/256, end = .75*H;
        for (unsigned y = (unsigned)ceil(start)+1; y < end; ++y) {
            unsigned at = y*z.stride + W/2;
            double depth = .75*(y-start)/(end-start);
            double ref = range[r][0] + ((double)range[r][1]-range[r][0])*(far ? 1.-depth : depth);
            unsigned error = (unsigned)abs((int)(z.d24s8[at] >> 8) - (int)round(ref*16777215.));
            assert(z.xrgb[at] && error <= 4);
            total += error;
            ++checked;
        }
    }
    assert(checked == 9576 && 2*total <= checked);
    // A flat surface with varying W must not dither by one depth code.
    // This ratio drifted by one step when reconstructed per fragment.
    q.bytes = 4*sizeof(Vertex);
    t.near_z = t.projection[14] = 0;
    t.far_z = 0x3f800000;
    const float plane = .33387f;
    memcpy(&t.projection[10], &plane, 4);
    const Vertex quad[] = {{-.5f,.5f,.5f,~0u}, {1,1,1,~0u}, {-2,-2,2,~0u}, {4,-4,4,~0u}};
    uint16_t ix[192*3] = {0,1,2,2,1,3};
    memcpy(input, quad, sizeof quad);
    memcpy(input+0x10000, ix, sizeof ix);
    memset(target.view[0].xrgb, 0, H*target.view[0].stride*4);
    RS8View z = mesh_ramp_draw(&d, &q, &t, replay);
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned at = y*z.stride + x;
        assert(z.xrgb[at] && (z.d24s8[at] >> 8) == (unsigned)round(plane*16777215.));
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}
