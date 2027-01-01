// Alpha 0 to 253 crosses the threshold exactly at the texel midpoint.
// Exercise both windings at seven interior boundaries and at offsets
// small enough for a one-ULP interpolation error to switch visibility.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
extern bool rs8_metal_alpha_supported(void);
extern unsigned rs8_metal_alpha_hits(bool);
extern void rs8_metal_alpha_disable(bool);
extern void rs8_metal_cut_limit(unsigned);

// At the exact cache limit the whole first batch must still use the
// snapped plane. Blend one more draw onto it, across the split.
static void mesh_alpha_capacity(bool replay)
{
    typedef struct { float x, y, z; uint32_t color; } Vertex;
    enum { N = 32768, DRAWS = RS8_ALPHA_LIMIT / N, W = 32 };
    _Static_assert(DRAWS * N == RS8_ALPHA_LIMIT, "fill the last slot");
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i)
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = W, .height = W,
        .vertices = 0x100000, .bytes = N*sizeof(Vertex), .indices = 0x180000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = (N+2)/3, .stride = sizeof(Vertex), .fvf = 0x42,
        .style = {.cull = 1, .shade = 2, .stage = {.color = 1, .alpha = 1},
                  .z = 1, .write_z = 1, .compare_z = 4, .source = 2, .destination = 2}};
    // The first triangle spans the full vertex range. The remaining
    // indices are zero, so padding cannot contribute to the blend.
    Vertex *v = (Vertex *)input;
    v[0] = (Vertex){-1, 1, .75f, 0};
    v[1] = (Vertex){1, 1, .75f, 0};
    v[N-1] = (Vertex){-1, -1, .75f, 0};
    uint16_t *ix = (uint16_t *)(input + 0x80000);
    ix[1] = 1;
    ix[2] = N-1;
    RS8Target r;
    assert(rs8_target(&r, NULL, 1, &d, &q));
    RS8View z = r.view[0];
    memset(z.xrgb, 0, W*z.stride*4);
    memset(z.depth, 0xff, W*z.stride*2);
    RS8Stats before = rs8_stats;
    unsigned hits = rs8_metal_alpha_hits(false);
    mesh_error = replay;
    for (unsigned i = 0; i <= DRAWS; ++i) {
        if (i == DRAWS) {
            q.style.blend = 1;
            q.style.compare_z = 3; // EQUAL
            q.style.write_z = 0;
        }
        v[0].color = v[1].color = v[N-1].color =
            i == DRAWS ? 0xff081020 : i == DRAWS-1 ? 0xff112233 : 0xff556677;
        assert(rs8_mesh_triangles(&d, &r, &t, NULL));
        assert(rs8_queue.mesh_slots == (i == DRAWS ? 1 : i+1) * N);
    }
    memset(input, 0xcc, MESH8_DATA);
    rs8_flush();
    mesh_error = false;
    assert(!rs8_queue.mesh_slots && !rs8_pending() && rs8_stats.refused == before.refused);
    assert(rs8_stats.batches == before.batches + (replay ? 0 : 2));
    assert(rs8_stats.replays == before.replays + (replay ? 2 : 0));
    if (rs8_metal_alpha_supported()) assert(rs8_metal_alpha_hits(false) == hits + DRAWS+1);
    for (unsigned y = 1; y < W; ++y) for (unsigned x = 1; x < W; ++x) {
        if (x+y == W) continue;
        unsigned i = y*z.stride+x;
        assert(z.depth[i] == (x+y < W ? rs8_z(.75f) : 65535));
        assert((z.xrgb[i] & 0xffffff) == (x+y < W ? 0x193253u : 0));
    }
    printf("RS-GPU indexed capacity: %u slots, ordered EQUAL blend on %s OK\n",
           RS8_ALPHA_LIMIT, replay ? "replay" : "Metal");
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// A one-ULP change in a normalized normal can round a vertex to the
// neighbouring byte. Also test an independent specular ramp with ties
// between bytes at every other pixel on the horizontal and vertical axes.
static void mesh_light_ramp(bool lit)
{
    if (!rs8_metal_alpha_supported()) return;
    enum { N = 32, STEP = 10, W = N*STEP, TILES = N*N };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    ND2 ref = {.pixels = d.pixels, .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && ref.gpu && !rs8_pending());
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000,
        .lighting = lit, .count = lit, .normalize = lit};
    for (unsigned i = 0; i < 4; ++i) {
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
        t.surface.diffuse[i] = t.lights[0].diffuse[i] = 0x3f800000;
    }
    t.lights[0].kind = 3;
    t.lights[0].direction[2] = 0x3f800000;
    unsigned stride = lit ? 24 : 20;
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = W, .height = W,
        .vertices = 0x100000, .bytes = 4*TILES*stride, .indices = 0x120000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 2*TILES, .stride = stride,
        .fvf = lit ? 0x12 : 0xc2, .style = {.cull = 1, .shade = 2, .specular = !lit,
            .stage = {.color = 1, .alpha = 1}, .z = 1, .write_z = 1, .compare_z = 8}};
    uint16_t *ix = (uint16_t *)(input + 0x20000);
    for (unsigned i = 0; i < TILES; ++i) {
        float z = ((i % 255) + .5f) / 255.f, r = sqrtf(1.f - z*z);
        float scale = 1.f + (i / 255)*.8125f;
        for (unsigned k = 0; k < 4; ++k) {
            float *v = (float *)(input + (4*i+k)*stride);
            v[0] = (i%N + (k&1))*(2.f/N) - 1.f;
            v[1] = 1.f - (i/N + (k>>1))*(2.f/N);
            v[2] = .25f;
            if (lit) {
                v[3] = .6f*r*scale;
                v[4] = .8f*r*scale;
                v[5] = -z*scale;
            } else {
                uint32_t colors[] = {0xff000000, 0xff000017u | (k&1 ? 0xff0000u : 0) | (k&2 ? 0xff00u : 0)};
                memcpy(v+3, colors, sizeof colors);
            }
        }
        unsigned j = 4*i;
        *ix++ = j; *ix++ = j+1; *ix++ = j+2;
        *ix++ = j+2; *ix++ = j+1; *ix++ = j+3;
    }
    RS8Target gpu, cpu;
    assert(rs8_target(&gpu, NULL, 1, &d, &q) && rs8_target(&cpu, NULL, 1, &ref, &q));
    extern unsigned rs8_metal_diffuse_hits(void);
    unsigned fast = rs8_metal_diffuse_hits();
    unsigned hits = rs8_metal_alpha_hits(false);
    RS8Stats before = rs8_stats;
    assert(rs8_mesh_triangles(&d, &gpu, &t, NULL));
    RS8Queue copy = rs8_queue;
    copy.view[0] = cpu.view[0];
    assert(rs8_mesh_recover(&copy, 0));
    rs8_flush();
    assert(rs8_metal_alpha_hits(false) == hits+1 && rs8_stats.batches == before.batches+1);
    assert(rs8_metal_diffuse_hits() == fast+1);
    unsigned wrong = 0;
    for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned i = y*cpu.view[0].stride+x;
        assert(cpu.view[0].depth[i] == rs8_z(.25f));
        assert(cpu.view[0].depth[i] == gpu.view[0].depth[i]);
        unsigned a = cpu.view[0].xrgb[i] & 0xffffff, b = gpu.view[0].xrgb[i] & 0xffffff;
        if (a != b) ++wrong;
        if (lit) {
            unsigned base = (y/STEP*N + x/STEP) % 255;
            assert(a == base*0x010101u || a == (base+1)*0x010101u);
        } else {
            assert((a & 255) == 23);
            assert(abs(10*(int)(a>>16) - 255*(int)(x%STEP)) <= 5);
            assert(abs(10*(int)((a>>8)&255) - 255*(int)(y%STEP)) <= 5);
        }
    }
    printf("RS-GPU indexed %s: %u of %u colours differ from CPU recovery\n",
           lit ? "normalized normals" : "specular ramp", wrong, W*W);
    assert(!wrong);

    // A constant-only texture stage still replaces diffuse, even with
    // no texels or UVs. It must keep using the full cached pipeline.
    if (lit) {
        q.image.format = RS8_COLOR_ONLY;
        q.style.factor = 0xff079cd4;
        q.style.stage = (RS8Stage){.color = 2, .color1 = 3, .alpha = 2, .alpha1 = 1,
                                   .u = 1, .v = 1, .mag = 1, .min = 1};
        assert(rs8_target(&gpu, NULL, 1, &d, &q) && rs8_mesh_triangles(&d, &gpu, &t, NULL));
        rs8_flush();
        assert(rs8_metal_alpha_hits(false) == hits+2 && rs8_metal_diffuse_hits() == fast+1);
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x)
            assert((gpu.view[0].xrgb[y*gpu.view[0].stride+x] & 0xffffff) == 0x079cd4);
    }
    // Common material powers put the highlight on a colour rounding boundary.
    // A directional light and a fixed eye make N.H exactly the supplied Z.
    if (lit) {
        t.normalize = 0;
        for (unsigned i = 0; i < 3; ++i) {
            t.surface.diffuse[i] = 0;
            t.surface.specular[i] = t.lights[0].specular[i] = 0x3f800000;
        }
        q.style.specular = 1;
        q.image.format = 0;
        q.style.stage = (RS8Stage){.color = 1, .alpha = 1};
        const float powers[] = {
            .25f, .5f, .75f, 1, 1.5f, 2, 3, 4, 8, 16, 24, 32, 0x1.ae89fap+5f, 64, 128
        };
        unsigned count = sizeof powers / sizeof powers[0];
        assert(!rs8_legacy_profile);
        for (unsigned e = 0; e <= 2*count; ++e) {
            if (e == count) rs8_configure_raster("legacy", "8", NULL, NULL);
            bool pair = e == 2*count;
            float power = pair ? 0x1.ae89fap+5f : powers[e % count];
            if (pair) {
                // Two directional lights. A single step in the first
                // power can move the sum from just below 73/255 to 73/255.
                t.count = 2;
                t.lights[1].kind = 3;
                t.lights[1].direction[0] = 0xbf800000;
                float intensity = 0x1.ceb124p-2f;
                for (unsigned c = 0; c < 3; ++c)
                    memcpy(&t.lights[1].specular[c], &intensity, sizeof intensity);
            }
            memcpy(&t.surface.power, &power, sizeof power);
            float bias = rs8_legacy_profile ? 0.f : .5f;
            unsigned expected[TILES];
            for (unsigned i = 0; i < TILES; ++i) {
                float z = powf(((i % 255) + 1.f - bias) / 255.f, 1.f / power);
                if (i / 255 == 1) z = nextafterf(z, 0.f);
                if (i / 255 == 2) z = nextafterf(z, 1.f);
                if (i / 255 >= 3) z = (float)(i % 255) / 254.f;
                if (i == TILES-2) z = 0x1.fffffcp-1f;
                if (i == TILES-1) z = 0x1.fffffcp-5f;
                if (pair) z = 0x1.f43b98p-1f;
                // Use binary64 as an independent reference, then round
                // to binary32 before the last scale to an 8-bit colour.
                float reference = (float)pow((double)z, (double)power);
                if (pair) {
                    reference += 0x1.ceb124p-2f * (float)pow(0x1.b8ea3ep-1, (double)power);
                    assert((unsigned)(reference * 255.f) == 72);
                }
                expected[i] = (unsigned)(reference * 255.f + bias) * 0x010101u;
                for (unsigned k = 0; k < 4; ++k) {
                    float *v = (float *)(input + (4*i+k)*stride);
                    v[3] = pair ? 0x1.ed42c6p-3f : sqrtf(1.f - z*z);
                    v[4] = 0.f;
                    v[5] = -z;
                }
            }
            assert(rs8_target(&gpu, NULL, 1, &d, &q) && rs8_mesh_triangles(&d, &gpu, &t, NULL));
            RS8Queue saved = rs8_queue;
            saved.view[0] = cpu.view[0];
            assert(rs8_mesh_recover(&saved, 0));
            rs8_flush();
            unsigned mismatches = 0;
            for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
                unsigned p = y*cpu.view[0].stride + x;
                unsigned color = expected[y/STEP*N + x/STEP];
                assert((cpu.view[0].xrgb[p] & 0xffffff) == color);
                mismatches += (gpu.view[0].xrgb[p] & 0xffffff) != color;
            }
            printf("RS-GPU specular power %g (%s, lights=%u): %u of %u colours differ\n",
                   power, rs8_legacy_profile ? "floor" : "round", t.count, mismatches, W*W);
            assert(!mismatches);
        }
        rs8_configure_raster(NULL, NULL, NULL, NULL);
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
    free(ref.gpu);
}

static void mesh_alpha_ramp(bool program, bool replay)
{
    if (!replay && !rs8_metal_alpha_supported()) return;
    unsigned hits = rs8_metal_alpha_hits(program);
    enum { N = 32, C = 16, R = 16, F = C*R, W = C*N, H = R*N };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    unsigned stride = program ? 24 : 20;
    RS8Packet q = {.op = program ? RS8_VS_DRAW : RS8_MODEL, .version = RS8_VERSION_XRGB,
        .cards = 1, .size = sizeof q, .width = W, .height = H,
        .vertices = 0x100000, .bytes = 3*F*stride, .stride = stride,
        .indices = 0x110000, .index_stride = 6, .primitive = RS8_SINGLE, .count = F,
        .fvf = program ? 3 : 0x102,
        .style = {.z = 1, .write_z = 1, .compare_z = 8, .test = 1, .compare = 7, .reference = 127,
                  .shade = 2, .cull = 1, .stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 3, .v = 3, .min = 2, .mag = 2, .mip = 1}},
        .image = {.width = 8, .height = 1, .levels = 1, .format = RS8_8888,
                  .offset = {XPDM_HEAP}, .pitch = {32}}};
    RS8VSBinding bind = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1};
    RS8Transform t = {.width = W, .height = H, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[10] = 0x3e800000;
    unsigned total = 0;
    for (unsigned k = 1; k < 8; ++k) for (unsigned slope = 0; slope < 2; ++slope) {
        // Both the general fragment program and its ARGB tint version.
        q.style.stage.color = k & 1 ? 2 : 4;
        q.style.stage.u = q.style.stage.v = k & 1 ? 3 : 1;
        q.style.stage.mip = k & 1 ? 1 : 2;
        d.pixels[XPDM_HEAP/4+k-1] = 0x00ffffff;
        d.pixels[XPDM_HEAP/4+k] = 0xfdffffff;
        for (int step = -2; step <= 2; ++step) {
            float mid = k/8.f + step*0x1p-23f;
            uint16_t *ix = (uint16_t *)(input + 0x10000);
            for (unsigned i = 0; i < F; ++i) {
                float w = 1.03125f + i*.171875f;
                for (unsigned j = 0; j < 3; ++j) {
                    float x = (i%C)*N + (j == 1 ? 2*(i%C+1) : 0);
                    float y = (i/C)*N + (j == 2 ? 2*(i/C+1) : 0);
                    float u = mid + slope*(j == 1 ? .125f : -.125f);
                    float *v = (float *)(input + (3*i+j)*stride);
                    v[0] = (x*2/W-1)*w;
                    v[1] = (1-y*2/H)*w;
                    v[2] = program ? .25f*w : w;
                    if (program) v[3] = w;
                    v[stride/4-2] = u;
                    v[stride/4-1] = .5f;
                    ix[3*i+j] = 3*i + (j && (i&1) ? 3-j : j);
                }
            }
            RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
            *vs = (RS8VSCode){.input = {4,(16<<8)+2}, .size = 6, .code = {
                1,0xc00f0000,0x90e40000, 1,0xe00f0000,0x90e40001}};
            RS8Target target;
            assert(rs8_target(&target, NULL, 1, &d, &q));
            RS8View z = target.view[0];
            memset(z.xrgb, 0, H*z.stride*4);
            memset(z.depth, 0, H*z.stride*2);
            RS8Stats before = rs8_stats;
            mesh_error = replay;
            assert(rs8_mesh_triangles(&d, &target, &t, program ? &bind : NULL));
            memset(input, 0xcc, MESH8_DATA);
            rs8_flush();
            mesh_error = false;
            assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + replay);
            assert(rs8_stats.metal == before.metal + (replay ? 0 : q.count));
            for (unsigned i = 0; i < F; ++i) for (unsigned j = 1; j <= i/C; ++j) {
                unsigned at = (i/C*N+j)*z.stride + (i%C)*N + i%C+1;
                assert(z.depth[at] == (step >= 0 ? rs8_z(.25f) : 0));
                assert((z.xrgb[at] & 0xffffff) == (step >= 0 ? 0xffffffu : 0));
                ++total;
            }
        }
    }
    assert(total == 134400);
    if (rs8_metal_alpha_supported()) assert(rs8_metal_alpha_hits(program) == hits + 70);
    printf("RS-GPU indexed alpha midpoints: %s %s %u colour and depth samples OK\n",
           program ? "vs_1_1" : "T&L", replay ? "replay" : "Metal", total);
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// Replay the same immutable draw into separate CPU planes. Comparing
// after resolve would hide depth errors and opposite colour deltas.
static void mesh_alpha_reference(RS8View view, unsigned samples)
{
    RS8Queue copy = rs8_queue;
    for (unsigned i = 0; i < samples; ++i) {
        copy.view[0] = rs8_sample_view(view, i);
        if (samples > 1) {
            unsigned position = rs8_position(copy.aa, i);
            copy.region.features = rs8_queue.region.features | (position << RS8_POSITION_SHIFT);
        }
        assert(rs8_mesh_recover(&copy, 0));
    }
}

enum MeshPS { MESH_PS_NONE, MESH_PS_SAMPLE, MESH_PS_KILL, MESH_PS_KILL_NO_Z };

// At x=16 the screen weights of the left and right vertices are
// equal. With twice the W on the right, U=1/4 and U=1 project to
// U=1/2. Vary the texture coordinate around that boundary and vary
// depth independently so two forms of rounding are observable.
static void mesh_alpha_perspective(bool program, bool replay, bool packed, bool test, enum MeshPS pixel,
                                   unsigned samples)
{
    if (!replay && !rs8_metal_alpha_supported()) return;
    enum { N = 32, C = 16, F = C*C, W = C*N };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(samples, ND2_GPU_BYTES)};
    ND2 ref = {.pixels = d.pixels, .gpu = calloc(samples, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && ref.gpu && !rs8_pending());
    bool kill = pixel == MESH_PS_KILL || pixel == MESH_PS_KILL_NO_Z;
    unsigned stride = kill ? 40 : program ? 24 : 20;
    RS8Packet q = {.op = program ? RS8_VS_DRAW : RS8_MODEL, .version = RS8_VERSION_XRGB,
        .cards = 1, .size = sizeof q, .width = W, .height = W,
        .vertices = 0x100000, .bytes = 3*F*stride, .stride = stride,
        .indices = 0x110000, .index_stride = 6, .primitive = RS8_SINGLE, .count = F,
        .fvf = kill ? 7 : program ? 3 : 0x102,
        .style = {.z = 1, .write_z = 1, .compare_z = 8, .test = 1, .compare = 7, .reference = 127,
                  .shade = 2, .cull = 1, .stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 3, .v = 3, .min = 2, .mag = 2, .mip = 1}},
        .image = {.width = 2, .height = 1, .levels = 1, .format = RS8_8888,
                  .offset = {XPDM_HEAP}, .pitch = {8}}};
    // With no alpha test, make one ULP in U visible in the RGB result
    // instead. At the midpoint linear filtering gives 126.5 exactly.
    d.pixels[XPDM_HEAP/4] = test ? 0x00ffffff : 0xff000000;
    d.pixels[XPDM_HEAP/4+1] = test ? 0xfdffffff : 0xfffdfdfd;
    RS8VSBinding bind = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[10] = t.projection[11] = 0x3f800000;
    t.projection[14] = 0xbc000000; // Z = W - 1/128
    RS8PSState ps = {0};
    if (pixel) {
        // TEX t0, MOV r0,t0. Alpha runs from 0 to 253. In the D24
        // opaque case use red on the left and blue on the right so
        // the colour also straddles an 8-bit rounding threshold.
        assert(program);
        RS8PSCode fn = {.size = 5, .code = {66, 0xb00f0000, 1, 0x800f0000, 0xb0e40000}};
        if (kill) fn = (RS8PSCode){.size = 7, .code = {
            66, 0xb00f0000, 65, 0xb00f0001, 1, 0x800f0000, 0xb0e40000}};
        assert(rs8_ps_decode(&ps.program, &fn));
        ps.map[0].face[0] = (RS8Image){.width = 4, .height = 4, .levels = 1,
            .format = RS8_DXT5, .offset = {XPDM_HEAP}, .pitch = {16}};
        ps.map[0].stage = (RS8Stage){.u = 1, .v = 1, .min = 2, .mag = 2, .mip = 2};
        // Exercise both the general interpreter and the DXT5 fast path.
        if (kill && !packed) ps.map[0].stage.u = 3;
        uint64_t a = 0xfd00;
        for (unsigned i = 0; i < 16; ++i)
            if (i & 2) a |= UINT64_C(1) << (16 + i*3);
        memcpy(d.pixels + XPDM_HEAP/4, &a, 8);
        d.pixels[XPDM_HEAP/4 + 2] = test || !packed || kill ? 0xffffffff : 0x001ff800;
        d.pixels[XPDM_HEAP/4 + 3] = test || !packed || kill ? 0 : 0x50505050;
        q.image = (RS8Image){0};
    }
    if (packed) q.op |= RS8_D24S8;
    // Single-level textures with no cutout still need precise D24.
    q.style.test = test;
    if (pixel == MESH_PS_KILL_NO_Z) q.style.z = q.style.write_z = 0;
    RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
    *vs = (RS8VSCode){.input = {4,(16<<8)+2}, .size = 6, .code = {
        1,0xc00f0000,0x90e40000, 1,0xe00f0000,0x90e40001}};
    if (kill) {
        vs->input[2] = (24<<8) + 4;
        vs->size = 9;
        vs->code[6] = 1; vs->code[7] = 0xe00f0001; vs->code[8] = 0x90e40002;
    }
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned i = 0; i < F; ++i) for (unsigned j = 0; j < 3; ++j) {
        float w = (1.f + i/128.f) * (j == 1 ? 2.f : 1.f);
        float x = (i%C)*N + (j == 1 ? 31 : 1);
        float y = (i/C)*N + (j == 2 ? 31 : 1);
        float *v = (float *)(input + (3*i+j)*stride);
        v[0] = (x*2/W-1)*w;
        v[1] = (1-y*2/W)*w;
        v[2] = program ? w - 1.f/128 : w;
        if (program) v[3] = w;
        // 2*U(left) + U(right) = 1.5 in both cases. Use non-powers
        // of two for the opaque DXT5 case to distinguish w*(u*rw)
        // from (w*rw)*u in a one-instruction pixel shader.
        float u = pixel && packed && !test ? (j == 1 ? .875f : .3125f) : (j == 1 ? 1.f : .25f);
        if (kill) {
            // No texture on t1. Only Z crosses zero, with a negative
            // W to catch accidental inclusion of the fourth component.
            v[4] = v[5] = .5f;
            v[6] = v[7] = 1.f;
            static const float offset[] = {-0x1p-18f, -0x1p-22f, 0.f, 0x1p-22f, 0x1p-18f};
            v[8] = j == 1 ? 2.f + offset[i%5] : -1.f;
            v[9] = -1.f;
        } else {
            v[stride/4-2] = u + ((int)(i%5)-2)*0x1p-23f;
            v[stride/4-1] = .5f;
        }
        ix[3*i+j] = 3*i + (j && (i&1) ? 3-j : j);
    }
    RS8Target gpu, cpu;
    assert(rs8_target(&gpu,NULL,1,&d,&q) && rs8_target(&cpu,NULL,1,&ref,&q));
    if (samples > 1) gpu.aa = (samples == 2 ? RS8_AA2 : RS8_AA4) |
                              (((1u << samples) - 1) << RS8_AA_SHIFT);
    unsigned cached = rs8_metal_alpha_hits(program);
    if (pixel) {
        assert(rs8_mesh_program(&d, &gpu, &t, &bind, &ps));
        unsigned path = !kill ? RS8_DXT5_XY : packed ? RS8_DXT5_DIRECT : 0;
        assert(rs8_queue.map.materials[0].direct_dxt5 == path);
    } else assert(rs8_mesh_triangles(&d,&gpu,&t,program ? &bind : NULL));
    assert(rs8_queue.materials == 1 && rs8_queue.mesh_bytes);
    mesh_alpha_reference(cpu.view[0], samples);
    RS8Stats before = rs8_stats;
    mesh_error = replay;
    rs8_flush();
    mesh_error = false;
    assert(rs8_stats.replays == before.replays + samples * replay && rs8_stats.refused == before.refused);
    assert(!memcmp(d.gpu,ref.gpu,samples*ND2_GPU_BYTES));
    if ((pixel || samples > 1) && rs8_metal_alpha_supported())
        assert(rs8_metal_alpha_hits(program) == cached + samples);
    unsigned hits = 0, low = 0, high = 0;
    for (unsigned i = 0; i < F; ++i) for (unsigned y = 2; y <= 14; ++y) {
        unsigned at = (i/C*N+y)*cpu.view[0].stride + i%C*N + 16;
        bool hit = packed ? cpu.view[0].d24s8[at] != 0 : cpu.view[0].depth[at] != 0;
        if (kill) {
            bool visible = (cpu.view[0].xrgb[at] & 0xffffff) != 0;
            assert(hit == (q.style.write_z && visible));
            hit = visible;
        }
        hits += hit;
        if (kill && (i%5 == 0 || i%5 == 4)) assert(hit == (i%5 == 4));
        if (packed && !test && !kill) {
            unsigned blue = cpu.view[0].xrgb[at] & 255;
            low += blue == (pixel ? 127u : 126u);
            high += blue == (pixel ? 128u : 127u);
        }
    }
    if (packed && !test && !kill) assert(low && high && low + high == 13*F);
    if (test || kill) assert(hits > 1000 && hits < 2400);
    else assert(hits == 13*F);
    free(input);
    free(d.pixels);
    free(d.gpu);
    free(ref.gpu);
}

// The right-hand clipping plane crosses two edges of each thin strip.
// Exercise the last coordinate in both ps_1_4 and ps_2_0.
enum ClipProgram { CLIP_PS14, CLIP_PS20, CLIP_QUAD, CLIP_COLOR };
static void mesh_clipped_program(enum ClipProgram shader, bool replay, bool disabled, unsigned draws, bool depth,
                                 unsigned samples)
{
    if (!rs8_metal_alpha_supported()) return;
    bool sm2 = shader == CLIP_PS20 || shader == CLIP_QUAD;
    enum { W = 256, F = 64, STRIDE = 24 };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(samples, ND2_GPU_BYTES)};
    ND2 ref = {.pixels = d.pixels, .gpu = calloc(samples, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && ref.gpu && !rs8_pending());
    RS8Packet q = {.op = (sm2 ? RS8_PS20_DRAW : RS8_PS14_DRAW) | RS8_D24S8, .version = RS8_VERSION_XRGB,
        .cards = 1, .size = sizeof q, .width = W, .height = W,
        .vertices = 0x100000, .bytes = 3*F*STRIDE, .stride = STRIDE,
        .indices = 0x110000, .index_stride = 6, .primitive = RS8_SINGLE, .count = F, .fvf = 3,
        .style = {.z = depth, .write_z = depth, .compare_z = 8, .shade = 2, .cull = 1}};
    RS8VSBinding bind = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
    *vs = (RS8VSCode){.input = {4,(16<<8)+2}, .size = 6, .code = {
        1,0xc00f0000,0x90e40000, 1,0xe00f0005,0x90e40001}};
    RS8PS20State wide = {0};
    RS8PSState *ps = &wide.base;
    if (sm2) {
        vs->code[4] = 0xe00f0007;
        RS8PS20Info info;
        if (shader == CLIP_QUAD) {
            // Scale |DSY(DSX(U))| to expose the fourth lane. Add a
            // nonzero floor to distinguish an uncovered sample. As in
            // the D3D9 runtime, only MOV writes the SM2 output register.
            const unsigned code[] = {
                0x0200001f, 0x80000000, 0xb00f0007,
                0x0200005b, 0x800f0000, 0xb0e40007,
                0x0200005c, 0x800f0001, 0x80e40000,
                0x02000023, 0x800f0001, 0x80e40001,
                0x04000004, 0x800f0002, 0x80e40001, 0xa0000000, 0xa0550000,
                0x02000001, 0x800f0800, 0x80e40002};
            assert(rs8_ps20_stream(&info, wide.inst, code, sizeof code / 4, 2));
            assert(info.dependent == RS8_PS2A_QUAD);
            wide.constants[0] = (RS8Color){24.f, .125f, 0.f, 0.f};
        } else {
            RS8PS20Code fn = {.size = 13, .code = {
                0x0200001f, 0x80000000, 0xb00f0007, 0x0200001f, 0x90000000, 0xa00f0800,
                0x03000042, 0x800f0000, 0xb0e40007, 0xa0e40800, 0x02000001, 0x800f0800, 0x80e40000}};
            assert(rs8_ps20_decode(&info, wide.inst, &fn));
        }
        assert(info.coords == (1u << 7));
        wide.helpers = info.dependent;
        wide.outputs = info.outputs;
        ps->model20 = 1;
        ps->program.count = info.count;
        ps->program.coords = info.coords;
        ps->program.samples = info.samples;
    } else if (shader == CLIP_COLOR) {
        // No addresses or textures. Even when Z is disabled, all taps
        // of each thin triangle use a single interpolated colour.
        vs->code[4] = 0xd00f0000;
        if (!depth) q.style.shade = RS8_SHADE_PERSPECTIVE;
        RS8PS14Code fn = {.size=4, .code={RS8_PS14,1,0x800f0000,0x90e40000}};
        assert(rs8_ps14_decode(&ps->program, &fn));
    } else {
        RS8PS14Code fn = {.size = 4, .code = {RS8_PS14, 66, 0x800f0000, 0xb0e40005}};
        assert(rs8_ps14_decode(&ps->program, &fn));
    }
    ps->map[0].face[0] = (RS8Image){.width = 64, .height = 1, .levels = 1, .format = RS8_8888,
                                  .offset = {XPDM_HEAP}, .pitch = {256}};
    ps->map[0].stage = (RS8Stage){.u = 1, .v = 1, .min = 1, .mag = 1, .mip = 1};
    for (unsigned i = 0; i < 64; ++i) d.pixels[XPDM_HEAP/4+i] = 0xff000000u | (i+1) * 0x030203u;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned i = 0; i < F; ++i) for (unsigned j = 0; j < 3; ++j) {
        float x = j == 0 ? 31.316f : j == 1 ? 401.781f : 525.25f;
        float y = 4*i + (j == 0 ? .75f : j == 1 ? .34f : 6.306f);
        float w = (1.f + i/128.f) * (j == 0 ? 4.f : j == 1 ? 2.f : 1.f);
        float *v = (float *)(input + (3*i+j)*STRIDE);
        v[0] = (x*2/W-1) * w;
        v[1] = (1-y*2/W) * w;
        v[2] = w - .45f;
        v[3] = w;
        v[4] = shader == CLIP_COLOR ? (j == 0 ? .05f : j == 1 ? .95f : .4f) :
               8.f * ((j == 0 ? .07f : j == 1 ? 1.82f : 1.43f) + i/512.f);
        v[5] = .5f;
        ix[3*i+j] = 3*i + (j && (i&1) ? 3-j : j);
    }
    RS8Target gpu, cpu;
    assert(rs8_target(&gpu,NULL,1,&d,&q) && rs8_target(&cpu,NULL,1,&ref,&q));
    if (samples > 1) gpu.aa = (samples == 2 ? RS8_AA2 : RS8_AA4) |
                              (((1u << samples) - 1) << RS8_AA_SHIFT);
    unsigned cached = rs8_metal_alpha_hits(true);
    rs8_metal_alpha_disable(disabled);
    for (unsigned i = 0; i < draws; ++i) assert(rs8_mesh_program(&d, &gpu, &t, &bind, ps));
    assert(rs8_queue.materials == draws && rs8_queue.mesh_bytes);
    assert(rs8_queue.mesh_slots == 3u * F * RS8_ALPHA_PROGRAM_SLOTS * draws);
    mesh_alpha_reference(cpu.view[0], samples);
    RS8Stats before = rs8_stats;
    mesh_error = replay;
    rs8_flush();
    mesh_error = false;
    rs8_metal_alpha_disable(false);
    assert(rs8_stats.replays == before.replays + samples * replay && rs8_stats.refused == before.refused);
    if (disabled) {
        assert(rs8_metal_alpha_hits(true) == cached);
    } else {
        assert(!memcmp(d.gpu,ref.gpu,samples*ND2_GPU_BYTES));
        assert(rs8_metal_alpha_hits(true) == cached + draws * samples);
    }
    // With caching disabled the device may interpolate across a
    // different diagonal. Still require coverage and successful output.
    // In 1/256 pixel units each strip starts at (8017,192) and
    // meets the right guard plane x=81920 at y=110 and 1023.
    // Count the covered pixels for the centre, diagonal and rotated grid.
    static const unsigned covered[] = {21696, 17472, 25920, 20096, 23936, 19520, 15936};
    unsigned colors = 0;
    for (unsigned i = 0; i < samples; ++i) {
        RS8View v = rs8_sample_view(cpu.view[0], i);
        unsigned hits = 0;
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
            unsigned at = y * v.stride + x;
            bool visible = (v.xrgb[at] & 0xffffff) != 0;
            assert((v.d24s8[at] != 0) == (depth && visible));
            if (visible) {
                ++hits;
                colors |= 1u << ((v.xrgb[at] >> 16) & 31u);
                if (disabled) assert((!depth || gpu.view[0].d24s8[at]) && gpu.view[0].xrgb[at]);
            }
        }
        unsigned position = samples == 1 ? 0 : rs8_position(gpu.aa, i) & 7u;
        assert(hits == covered[position]);
    }
    if (shader == CLIP_QUAD) assert(__builtin_popcount(colors) >= 4);
    else assert(colors == UINT32_MAX);
    free(input);
    free(d.pixels);
    free(d.gpu);
    free(ref.gpu);
}

static RS8View mesh_check_clipped_colour(ND2 *d, ND2 *ref, RS8Packet *q, RS8Transform *t,
                                         unsigned pass, bool replay, unsigned samples)
{
    RS8Target gpu, cpu;
    assert(rs8_target(&gpu,NULL,1,d,q) && rs8_target(&cpu,NULL,1,ref,q));
    if (samples > 1)
        gpu.aa = (samples == 2 ? RS8_AA2 : RS8_AA4) | (((1u << samples)-1) << RS8_AA_SHIFT);
    memset(d->gpu, 0xff, samples*ND2_GPU_BYTES);
    memset(ref->gpu, 0xff, samples*ND2_GPU_BYTES);
    unsigned cached = rs8_metal_alpha_hits(false);
    assert(rs8_mesh_triangles(d, &gpu, t, NULL));
    mesh_alpha_reference(cpu.view[0], samples);
    RS8Stats before = rs8_stats;
    mesh_error = replay;
    rs8_flush();
    mesh_error = false;
    assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + samples*replay);
    if (rs8_metal_alpha_supported()) assert(rs8_metal_alpha_hits(false) == cached + samples);
    unsigned center = q->height/2 * gpu.view[0].stride + q->width/2;
    assert(gpu.view[0].d24s8[center] == 0x800000ff && gpu.view[0].xrgb[center] != UINT32_MAX);
    if (memcmp(ref->gpu, d->gpu, samples*ND2_GPU_BYTES)) {
        unsigned rgb = 0, depth = 0;
        for (unsigned k = 0; k < samples; ++k) {
            RS8View g = rs8_sample_view(gpu.view[0],k), c = rs8_sample_view(cpu.view[0],k);
            for (unsigned y = 0; y < q->height; ++y) for (unsigned x = 0; x < q->width; ++x) {
                unsigned i = y*g.stride+x;
                rgb += g.xrgb[i] != c.xrgb[i];
                depth += g.d24s8[i] != c.d24s8[i];
            }
        }
        fprintf(stderr, "Clipped colours %u %ux replay %u differences %u RGB, %u D24S8\n",
                pass, samples, replay, rgb, depth);
        abort();
    }
    return cpu.view[0];
}

// Unequal W, screen-space Gouraud colours, specular RGB and vertex fog
// across guard-plane cuts. Only the first triangle is non-degenerate.
static void mesh_clipped_colour(bool replay)
{
    if (!replay && !rs8_metal_alpha_supported()) return;
    enum { W = 128 };
    typedef struct { float x, y, w; uint32_t diffuse, secondary; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(4, ND2_GPU_BYTES), .gpu_capacity=4};
    ND2 ref = {.pixels = d.pixels, .gpu = calloc(4, ND2_GPU_BYTES), .gpu_capacity=4};
    assert(input && d.pixels && d.gpu && ref.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB,
        .cards = 1, .size = sizeof q, .width = W, .height = W, .vertices = 0x100000,
        .bytes = 3*sizeof(Vertex), .stride = sizeof(Vertex), .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 192, .fvf = 0xc2,
        .style = {.z = 1, .write_z = 1, .compare_z = 2, .shade = 2, .cull = 1,
                  .fog_color = 0x214578, .stage = {.color = 1, .alpha = 1}}};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[10] = 0x3f000000;
    const Vertex triangles[][3] = {
        {{-4.321f, -2.791f, 1, 0xff224380, 0x19251510},
         {3.925f, -3.211f, 2.5f, 0xffe29119, 0xab0d0321},
         {.314f, 4.621f, 1.375f, 0xff439ed2, 0x4704231b}},
        {{-2.153f, -1.397f, 1.25f, 0xff192c28, 0xc1122201},
         {2.167f, -1.341f, .875f, 0xffc9412b, 0x212f0c17},
         {.123f, 2.132f, 3.5f, 0xff426ace, 0x7b0b1931}},
    };
    for (unsigned pass = 0; pass < 8; ++pass) {
        Vertex *v = (Vertex *)input;
        uint16_t *index = (uint16_t *)(input + 0x10000);
        for (unsigned j = 0; j < 3; ++j) {
            v[j] = triangles[pass/4][j];
            v[j].x *= v[j].w;
            v[j].y *= v[j].w;
            index[j] = (pass + (pass & 1 ? 3-j : j)) % 3;
        }
        q.style.fog = pass & 1;
        q.style.specular = (pass >> 1) & 1;
        if (rs8_metal_alpha_supported()) {
            RS8Packet ms = q;
            if (pass & 2) ms.style.shade = RS8_SHADE_PERSPECTIVE;
            rs8_metal_cut_limit(pass & 4 ? 0 : ~0u);
            mesh_check_clipped_colour(&d, &ref, &ms, &t, pass, replay, pass & 1 ? 4 : 2);
            // The single-sample perspective path must use the snapped
            // colour plane too, even where the fog factor stays linear.
            ms.style.shade = RS8_SHADE_PERSPECTIVE;
            mesh_check_clipped_colour(&d, &ref, &ms, &t, pass, replay, 1);
            if (ms.style.fog) {
                ms.style.fog = RS8_FOG_COLOR;
                mesh_check_clipped_colour(&d, &ref, &ms, &t, pass, replay, 1);
                mesh_check_clipped_colour(&d, &ref, &ms, &t, pass, replay, pass & 2 ? 4 : 2);
            }
            rs8_metal_cut_limit(~0u);
        }
        mesh_check_clipped_colour(&d, &ref, &q, &t, pass, replay, 1);

        // A short draw uses the projected path even on systems with
        // mesh support. Match the unclamped mesh corner colours on
        // the CPU, in the queue, and after a failed GPU submission.
        RS8Packet small = q;
        small.count = 1;
        RS8ClipBatch colors = {0};
        RS8Vertex *out = rs8_model_vertices(&d, &small, &t, NULL, NULL, &colors);
        assert(out && colors.used && colors.used == small.count);
        RS8PSBatch batch = {.position = out, .visible = small.count, .colors = colors};
        RS8Target projected;
        assert(rs8_target(&projected, NULL, 1, &d, &small));
        assert(rs8_limit_viewport(&projected, &t));
        memset(d.gpu, 0xff, ND2_GPU_BYTES);
        v2_unavailable = true;
        rs8_submit_expanded(&projected, &small, NULL, &batch);
        v2_unavailable = false;
        assert(!rs8_pending() && !memcmp(ref.gpu, d.gpu, ND2_GPU_BYTES));

        memset(d.gpu, 0xff, ND2_GPU_BYTES);
        RS8Stats before = rs8_stats;
        unsigned sent = submissions;
        compute_only = pass & 2;
        rs8_submit_expanded(&projected, &small, NULL, &batch);
        assert(rs8_pending() && rs8_queue.materials == 1 && before.direct == rs8_stats.direct);
        for (unsigned i = 0; i < colors.used; ++i) {
            unsigned offset = rs8_queue.map.faces[i].colors;
            assert(offset == 16 + i*sizeof(RS8ClipColors));
        }
        memset(colors.data, 0, colors.used*sizeof *colors.data);
        memset(out, 0, 3*small.count*sizeof *out);
        free(colors.data);
        free(out);
        failed = false;
        fail = replay;
        rs8_flush();
        fail = compute_only = false;
        assert(failed == replay && submissions == sent + 1 && rs8_stats.replays == before.replays + replay);
        assert(!memcmp(ref.gpu, d.gpu, ND2_GPU_BYTES));

        // A pass-through pixel shader should preserve the same diffuse
        // ramp, vertex fog and depth for cuts with all three W positive.
        if (!q.style.specular) {
            small = q;
            small.op = RS8_PS_DRAW | RS8_D24S8;
            small.count = 1;
            RS8PSDraw call = {0};
            call.vertex.triple.env.dual.model.tl = t;
            RS8PSState ps = {0};
            RS8PSCode mov = {.size = 3, .code = {1, 0x800f0000, 0x90e40000}};
            assert(rs8_ps_decode(&ps.program, &mov));
            batch = (RS8PSBatch){.budget = RS8_AREA_LIMIT};
            assert(rs8_ps_geometry(&d, &small, &call, &ps, &batch, NULL));
            assert(batch.visible == colors.used && batch.colors.used == batch.visible);
            memset(d.gpu, 0xff, ND2_GPU_BYTES);
            assert(rs8_target(&projected, NULL, 1, &d, &small));
            assert(rs8_limit_viewport(&projected, &t));
            rs8_submit_expanded(&projected, &small, &ps, &batch);
            assert(rs8_pending());
            free(batch.colors.data);
            free(batch.face);
            free(batch.position);
            failed = false;
            fail = replay;
            rs8_flush();
            fail = false;
            assert(failed == replay);
            assert(!memcmp(ref.gpu, d.gpu, ND2_GPU_BYTES));

            // Clipped overlays in Nature have identical vertex colours.
            // A one-step change in the fog factor still needs a plane.
            for (unsigned k = 0; k < 3; ++k) {
                v[k].diffuse = 0xffffffff;
                v[k].secondary = 0x81104020;
            }
            small = q;
            small.count = 1;
            colors = (RS8ClipBatch){0};
            out = rs8_model_vertices(&d, &small, &t, NULL, NULL, &colors);
            assert(out && small.count && !colors.data && !colors.used);
            for (unsigned k = 0; k < 3*small.count; ++k)
                assert(out[k].diffuse == 0xffffffff && out[k].secondary == 0x81104020);
            free(out);
            small.op = RS8_PS_DRAW | RS8_D24S8;
            small.count = 1;
            for (unsigned k = 0; k <= q.style.fog; ++k) {
                v[0].secondary += k << 24;
                batch = (RS8PSBatch){.budget = RS8_AREA_LIMIT};
                assert(rs8_ps_geometry(&d, &small, &call, &ps, &batch, NULL));
                assert(batch.visible && batch.colors.used == k*batch.visible);
                free(batch.colors.data);
                free(batch.face);
                free(batch.position);
            }
        }
    }
    // Uniform white and a full fog factor must stay exact through both
    // W divisions. Sample halfway between 0 and 253 so a one-ULP loss
    // moves 126.5 below the 8-bit rounding threshold. Keep a control
    // where a single fog byte differs and the colour plane is required.
    typedef struct { Vertex p; float u, v; } Textured;
    Textured *v = (Textured *)input;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned j = 0; j < 3; ++j) {
        v[j] = (Textured){triangles[0][j], .5f, .5f};
        v[j].p.x *= v[j].p.w;
        v[j].p.y *= v[j].p.w;
        v[j].p.diffuse = ~0u;
        v[j].p.secondary = 0xff000000;
        ix[j] = j;
    }
    q.fvf = 0x1c2;
    q.bytes = 3 * sizeof(Textured);
    q.stride = sizeof(Textured);
    q.image = (RS8Image){.width = 2, .height = 1, .levels = 1, .format = RS8_8888,
                         .offset = {XPDM_HEAP}, .pitch = {8}};
    q.style.stage = (RS8Stage){.color = 4, .color1 = 2, .color2 = 0, .alpha = 2, .alpha1 = 2,
                               .u = 3, .v = 3, .min = 2, .mag = 2, .mip = 1};
    q.style.specular = 0;
    q.style.fog = 1;
    q.style.fog_color = 0;
    d.pixels[XPDM_HEAP/4] = 0xff000000;
    d.pixels[XPDM_HEAP/4+1] = 0xfffdfdfd;
    for (unsigned pass = 0; pass < 4; ++pass) {
        v[0].p.secondary = pass & 1 ? 0xfe000000 : 0xff000000;
        rs8_metal_cut_limit(pass & 2 ? 0 : ~0u);
        RS8View view = mesh_check_clipped_colour(&d, &ref, &q, &t, 8+pass, replay, 1);
        unsigned dimmer = 0;
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
            unsigned i = y*view.stride+x;
            assert(view.d24s8[i] == 0x800000ff);
            unsigned rgb = view.xrgb[i] & 0xffffff;
            assert(rgb == 0x7f7f7f || rgb == 0x7e7e7e);
            dimmer += rgb == 0x7e7e7e;
        }
        assert((pass & 1) ? dimmer > 0 : dimmer == 0);
    }
    rs8_metal_cut_limit(~0u);
    puts("RS-GPU clipped white, one-step fog ramp and 126.5 texel midpoint OK");
    free(input);
    free(d.pixels);
    free(d.gpu);
    free(ref.gpu);
}

// Shallow Gouraud ramps vary across both axes. Alternate between a
// visible draw and fully occluded draws with and without stencil. Even
// a failed depth comparison can modify stencil after the alpha test.
static void mesh_hidden_colour(bool replay)
{
    if (!replay && !rs8_metal_alpha_supported()) return;
    enum { N = 32, C = 16, F = C*C, W = C*N };
    typedef struct { float x, y, w; uint32_t diffuse, secondary; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    ND2 ref = {.pixels = d.pixels, .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && ref.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB,
        .cards = 1, .size = sizeof q, .width = W, .height = W, .vertices = 0x100000,
        .bytes = 3*F*sizeof(Vertex), .stride = sizeof(Vertex), .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = F, .fvf = 0xc2,
        .style = {.z = 1, .write_z = 1, .compare_z = 2, .compare = 7, .reference = 127,
                  .shade = 2, .cull = 1, .fog_color = 0x214578, .stage = {.color=1, .alpha=1}}};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[10] = 0x3f000000;
    Vertex *vertex = (Vertex *)input;
    uint16_t *index = (uint16_t *)(input + 0x10000);
    for (unsigned i = 0; i < F; ++i) for (unsigned j = 0; j < 3; ++j) {
        float x = (i%C)*N + (j == 1 ? 31 : 1);
        float y = (i/C)*N + (j == 2 ? 31 : 1);
        float w = (1.f + i/128.f) * (j == 1 ? 2.f : 1.f);
        unsigned rgb = j == 0 ? 0x244770 : j == 1 ? 0xf37921 : 0x63a9fe;
        unsigned fog = (i + j*79) & 255;
        vertex[3*i+j] = (Vertex){(x*2/W-1)*w, (1-y*2/W)*w, w,
                                 rgb | (i & 1 ? 0xff000000 : 0), fog<<24};
        index[3*i+j] = 3*i + (j && (i&2) ? 3-j : j);
    }
    for (unsigned pass = 0; pass < 5; ++pass) {
        bool hidden = pass >= 2;
        q.style.test = hidden;
        q.style.fog = pass == 1;
        RS8Target gpu, cpu;
        assert(rs8_target(&gpu,NULL,1,&d,&q) && rs8_target(&cpu,NULL,1,&ref,&q));
        if (pass >= 3) gpu.depth = (RS8Depth9){1, pass == 3 ? 8 : 1, 6, 3, 2, 0x63, 255, 255};
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
            unsigned at = y * gpu.view[0].stride + x;
            gpu.view[0].d24s8[at] = hidden ? 0x5a : 0xffffff5a;
            gpu.view[0].xrgb[at] = 0x123456;
        }
        memcpy(ref.gpu, d.gpu, ND2_GPU_BYTES);
        unsigned cached = rs8_metal_alpha_hits(false);
        assert(rs8_mesh_triangles(&d, &gpu, &t, NULL));
        assert(rs8_queue.materials == 1 && rs8_queue.mesh_bytes);
        RS8Queue copy = rs8_queue;
        copy.view[0] = cpu.view[0];
        assert(rs8_mesh_recover(&copy, 0));
        RS8Stats before = rs8_stats;
        mesh_error = replay;
        rs8_flush();
        mesh_error = false;
        assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + replay);
        if (rs8_metal_alpha_supported()) assert(rs8_metal_alpha_hits(false) == cached + 1);
        assert(!memcmp(ref.gpu, d.gpu, ND2_GPU_BYTES));
        for (unsigned i = 0; i < F; ++i) {
            unsigned at = (N*(i/C)+5)*gpu.view[0].stride + N*(i%C)+6;
            unsigned ds = gpu.view[0].d24s8[at];
            unsigned stencil = pass < 3 || !(i & 1) ? 0x5a : pass == 3 ? 0x63 : 0xa5;
            assert((ds & 255) == stencil && (ds >> 8) == (hidden ? 0 : 0x800000));
            assert((gpu.view[0].xrgb[at] == 0x123456) == hidden);
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
    free(ref.gpu);
}

// Two textures share the same blend state and depth. Neither writes
// depth, so sorting by texture or by vertex path changes the result.
// Poison both guest inputs before the batch is submitted or replayed.
static void mesh_blend_order(unsigned n, unsigned indexed, bool reverse, bool replay, bool reuse)
{
    enum { W = 32, F = 192 };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(n, ND2_GPU_BYTES), .gpu_capacity = n};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB,
        .cards = 1, .size = sizeof q, .width = W, .height = W,
        .vertices = 0x100000, .indices = 0x110000, .index_stride = 6, .primitive = RS8_SINGLE,
        .stride = 20, .bytes = 4*20, .fvf = 0x102,
        .style = {.z = 1, .compare_z = 4, .blend = 1, .source = 5, .destination = 6,
                  .shade = 2, .cull = 1, .stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 3, .v = 3, .min = 1, .mag = 1, .mip = 1}},
        .image = {.width = 1, .height = 1, .levels = 1, .format = RS8_8888, .pitch = {4}}};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i)
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    const uint16_t ix[] = {0, 1, 2, 2, 1, 3};
    memcpy(input + 0x10000, ix, sizeof ix); // remaining indices form degenerate triangles
    for (unsigned j = 0; j < 4; ++j) {
        float v[] = {j&1 ? 1.f : -1.f, j<2 ? 1.f : -1.f, .5f, .5f, .5f};
        memcpy(input + j*sizeof v, v, sizeof v);
    }
    const uint32_t ink[] = {0x58ca7a28, 0x63423992};
    RS8Target r;
    assert(rs8_target(&r, NULL, 1, &d, &q));
    r.aa = n == 1 ? 0 : sample_bits8(n, (1u<<n)-1);
    for (unsigned k = 0; k < n; ++k) {
        RS8View p = rs8_sample_view(r.view[0], k);
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
            p.xrgb[y*p.stride+x] = 0x556a84;
            p.d24s8[y*p.stride+x] = (x <= k+1 ? 0x40000000u : 0x80000000u) | (0x60+k);
        }
    }
    RS8Stats before = rs8_stats;
    for (unsigned i = 0; i < 2; ++i) {
        // With no texture epoch the same address can have new contents.
        unsigned layer = i ^ reverse;
        q.image.offset[0] = XPDM_HEAP + (reuse ? 0 : 4*layer);
        d.pixels[q.image.offset[0]/4] = ink[layer];
        if (indexed & (1u << i)) {
            q.count = F;
            assert(rs8_mesh_triangles(&d, &r, &t, NULL));
        } else {
            q.count = 2;
            RS8Vertex v[6];
            for (unsigned j = 0; j < 6; ++j)
                v[j] = (RS8Vertex){(ix[j]&1)*W, (ix[j]>>1)*W, .5f, 1.f, ~0u, 0, .5f, .5f, .fog = 0.f};
            assert(rs8_enqueue(&r, v));
        }
    }
    assert(rs8_queue.materials == 2 && rs8_queue.mesh_bytes);
    memset(input, 0xcc, MESH8_DATA);
    memset(d.pixels + XPDM_HEAP/4, 0, 8);
    mesh_error = replay;
    rs8_flush();
    mesh_error = false;
    assert(!rs8_pending() && rs8_stats.refused == before.refused);
    assert(rs8_stats.replays == before.replays + (replay ? n : 0));
    assert(rs8_stats.batches == before.batches + (replay ? 0 : n));
    // Round (source*a + destination*(255-a))/255 after each pass.
    // The first layer yields 0x7d7064 in forward order and 0x4e5789 in reverse.
    unsigned color = reverse ? 0x796368 : 0x665b76;
    for (unsigned k = 0; k < n; ++k) {
        RS8View p = rs8_sample_view(r.view[0], k);
        for (unsigned y = 1; y < W; ++y) for (unsigned x = 1; x < W; ++x) {
            assert(p.xrgb[y*p.stride+x] == (x <= k+1 ? 0x556a84 : color));
            assert(p.d24s8[y*p.stride+x] == ((x <= k+1 ? 0x40000000u : 0x80000000u) | (0x60+k)));
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// One command stream switches between prepared T&L, an ordinary
// projected quad, prepared VS, ordinary and sparse T&L, varying W and
// a clipped VS quad. The four sample positions straddle each cutout.
// Alpha testing a texture is a per-pixel decision, even at 4x MSAA.
static void mesh_alpha_batch(bool disabled, bool replay)
{
    enum { N = 32, W = 7*N, H = N, F = 192 };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(4, ND2_GPU_BYTES), .gpu_capacity = 4};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB,
        .cards = 1, .size = sizeof q, .width = W, .height = H,
        .vertices = 0x100000, .indices = 0x110000, .index_stride = 6, .primitive = RS8_SINGLE,
        .style = {.z = 1, .write_z = 1, .compare_z = 8, .compare = 7, .reference = 127,
                  .shade = 2, .cull = 1, .stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                      .u = 3, .v = 3, .min = 2, .mag = 2, .mip = 1}},
        .image = {.width = 2, .height = 1, .levels = 1, .format = RS8_8888,
                  .offset = {XPDM_HEAP}, .pitch = {8}}};
    RS8VSBinding bind = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1};
    RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
    *vs = (RS8VSCode){.input = {4,(16<<8)+2}, .size = 6, .code = {
        1,0xc00f0000,0x90e40000, 1,0xe00f0000,0x90e40001}};
    RS8Transform t = {.width = N, .height = N, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[10] = 0x3e800000;
    d.pixels[XPDM_HEAP/4] = 0x00ffffff;
    d.pixels[XPDM_HEAP/4 + 1] = 0xfdffffff;
    RS8Stats before = rs8_stats;
    unsigned fixed = rs8_metal_alpha_hits(false), program = rs8_metal_alpha_hits(true);
    RS8Target target;
    for (unsigned i = 0; i < 7; ++i) {
        bool shader = i == 2 || i == 6;
        unsigned last = (i == 4 || i == 6) ? 3*F + 10 : 10;
        t.x = i*N;
        q.op = (shader ? RS8_VS_DRAW : RS8_MODEL) | RS8_D24S8;
        q.stride = shader ? 24 : 20;
        q.bytes = (last+1)*q.stride;
        q.count = i == 1 ? 2 : F;
        q.fvf = shader ? 3 : 0x102;
        q.style.test = i != 1 && i != 3;
        assert(rs8_target(&target, NULL, 1, &d, &q));
        target.aa = RS8_AA4 | RS8_AA_MASK;
        uint16_t *ix = (uint16_t *)(input + 0x10000);
        const uint16_t corners[] = {7, 8, 9, 9, 8, last};
        memcpy(ix, corners, sizeof corners);
        for (unsigned j = 6; j < 3*F; ++j) ix[j] = 7;
        if (i == 1) {
            RS8Vertex v[6] = {};
            for (unsigned j = 0; j < 6; ++j) {
                unsigned corner = ix[j] - 7;
                v[j] = (RS8Vertex){t.x + (corner&1)*N, (corner>>1)*N, .25f, 1.f, ~0u, 0, .25f, .5f, .fog = 0.f};
            }
            assert(rs8_enqueue(&target, v));
            continue;
        }
        for (unsigned j = 0; j < 4; ++j) {
            float w = i == 5 && (j&1) ? 2.f : 1.f;
            float *v = (float *)(input + (j == 3 ? last : 7+j)*q.stride);
            v[0] = (j&1 ? w : -w) * (i == 6 ? 2.f : 1.f);
            v[1] = j < 2 ? w : -w;
            v[2] = shader ? .25f*w : w;
            if (shader) v[3] = w;
            v[q.stride/4-2] = ((j&1) ^ (i == 2)) ? .75f : .25f;
            v[q.stride/4-1] = .5f;
        }
        assert(rs8_mesh_triangles(&d, &target, &t, shader ? &bind : NULL));
        if (last > 10) {
            const RS8MeshDraw *draw = rs8_mesh_draws + i;
            const uint32_t *out = (const uint32_t *)(rs8_mesh_arena.bytes + draw->indices);
            assert(draw->vertices == 4 && rs8_mesh_backup[i].packet.bytes == 4*q.stride);
            for (unsigned j = 0; j < 6; ++j) assert(out[j] == (j == 5 ? 3 : (unsigned)corners[j]-7));
        }
    }
    assert(rs8_queue.materials == 7 && rs8_queue.region.faces == 2);
    memset(input, 0xcc, MESH8_DATA);
    memset(d.pixels + XPDM_HEAP/4, 0, 8);
    mesh_error = replay;
    rs8_metal_alpha_disable(disabled);
    rs8_flush();
    rs8_metal_alpha_disable(false);
    mesh_error = false;
    assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + 4*replay);
    unsigned passes = !disabled && rs8_metal_alpha_supported() ? 4 : 0;
    // Fixed draws 0, 3, 4 and 5 all use the snapped depth plane.
    // Draw 3 skips alpha testing but needs the same sample positions.
    assert(rs8_metal_alpha_hits(false) == fixed + 4*passes);
    assert(rs8_metal_alpha_hits(true) == program + 2*passes);
    for (unsigned k = 0; k < 4; ++k) {
        RS8View view = rs8_sample_view(target.view[0], k);
        for (unsigned i = 0; i < 7; ++i) for (int y = 1; y < N; ++y) for (int x = 1; x < N; ++x) {
            int u = x*256;
            bool hit = i == 1 || i == 3 || (i == 2 ? 2*u <= N*256 :
                       i == 5 ? 3*u >= 2*N*256 : 2*u >= N*256);
            unsigned at = y*view.stride + i*N+x;
            if (view.xrgb[at] != (hit ? 0xffffffu : 0))
                fprintf(stderr, "MSAA cutout draw %u at %d,%d sample %u: %06x expected %06x\n",
                        i,x,y,k,view.xrgb[at],hit ? 0xffffffu : 0);
            assert(view.xrgb[at] == (hit ? 0xffffffu : 0));
            assert(view.d24s8[at] == (hit ? 0x40000000u : 0));
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}
