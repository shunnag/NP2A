// Native indexed T&L on a real Apple GPU. No Windows media or DDK.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { GRID8 = 128, MESH8_VERTS = (GRID8 + 1) * (GRID8 + 1), MESH8_FACES = 2*GRID8*GRID8,
       MESH8_DATA = 1024 * 1024 };
static uint8_t *mesh_page(void *ptr, uint32_t linear, bool write)
{
    assert(!write && !(linear & 4095));
    if (linear < 0x100000 || linear >= 0x100000 + MESH8_DATA) return NULL;
    return (uint8_t *)ptr + (linear - 0x100000);
}

// A single shared edge separates a bad XYZ input from a valid face.
// Test both a 2D texture and a direction-dependent cube. Only the
// first triangle should change its texture coordinates.
static void mesh_screen_fixed_axes(bool cube)
{
    enum { SIDE = 64 };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels=calloc(1, XPDM_BYTES), .gpu=calloc(1, ND2_GPU_BYTES),
             .context=input, .page=mesh_page};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    const uint32_t colors[4] = {0xff224466, 0xff884422, 0xff448822, 0xff228844};
    memcpy((uint8_t *)d.pixels + XPDM_HEAP, colors, sizeof colors);
    const uint16_t ix[] = {0,1,2, 0,2,3};
    memcpy(input + 0x10000, ix, sizeof ix);
    RS8PSState ps = {0};
    ps.program.addressing = ps.program.samples = ps.program.coords = 1;
    ps.map[0].stage = (RS8Stage){.color=2, .color1=2, .alpha=2, .alpha1=2,
                                 .u=3, .v=3, .min=1, .mag=1, .mip=1};
    const uint32_t faces[6] = {0xff226688, 0xff8833cc, 0xffccee77, 0xff4444ff, 0xff55eeee, 0xffff6699};
    if (cube) {
        ps.cubes = 1;
        for (unsigned i = 0; i < 6; ++i) {
            unsigned base = XPDM_HEAP + 64*i;
            ps.map[0].face[i] = (RS8Image){3,3,RS8_8888,1,.pitch={12},.offset={base}};
            for (unsigned k = 0; k < 9; ++k)
                d.pixels[base/4+k] = !i && k != 4 ? 0xff112233 : faces[i];
        }
    } else ps.map[0].face[0] = (RS8Image){2,2,RS8_8888,1,.pitch={8},.offset={XPDM_HEAP}};
    RS8PSDraw call = {0};
    const float direction[3] = {-.875f,.5f,-.25f};
    for (unsigned path = 0; path < 4; ++path) for (unsigned mask = 1; mask < 8; ++mask) {
        float p[4][7] = {{0,0,.5f,1}, {SIDE,0,.5f,.5f}, {SIDE,SIDE,.5f,.25f}, {0,SIDE,.5f,1}};
        for (unsigned i = 0; i < 4; ++i) for (unsigned j = 0; j < 3; ++j)
            p[i][4+j] = i == 1 && (mask & (1u << j)) ? NAN : cube ? direction[j] : .75f;
        memcpy(input+1, p, sizeof p);
        memset(d.gpu, 0, ND2_GPU_BYTES);
        RS8Packet q = {.op=RS8_PS_CASCADE, .version=RS8_VERSION_XRGB, .cards=1, .size=sizeof q,
            .width=SIDE, .height=SIDE, .fvf=0x10104, .stride=sizeof p[0], .vertices=0x100001,
            .bytes=sizeof p, .indices=0x110000, .index_stride=6, .primitive=RS8_SINGLE, .count=2,
            .style={.cull=1, .shade=2, .stage={.color=1, .alpha=1}}};
        RS8Target target;
        assert(rs8_target(&target, NULL, 1, &d, &q));
        RS8PSBatch batch = {.budget=RS8_AREA_LIMIT};
        assert(rs8_ps_geometry(&d, &q, &call, &ps, &batch, NULL) && batch.visible == 2);
        unsigned before = submissions;
        v2_unavailable = path == 0;
        compute_only = path == 2;
        rs8_submit_expanded(&target, &q, &ps, &batch);
        v2_unavailable = false;
        free(batch.face);
        free(batch.position);
        assert(!memcmp(input+1, p, sizeof p));
        memset(input+1, 0, sizeof p);
        failed = false;
        fail = path == 3;
        rs8_flush();
        assert(submissions == before + (path != 0) && failed == fail);
        fail = compute_only = false;
        RS8View v = target.view[0];
        for (unsigned y = 0; y < SIDE; ++y) for (unsigned x = 0; x < SIDE; ++x) {
            unsigned clear = x >= y ? mask : 0;
            // -X wins until X is cleared, then +Y, then -Z.
            // All three zero select the middle of +X in the RS sampler.
            unsigned side = !(clear & 1) ? 1 : !(clear & 2) ? 2 : !(clear & 4) ? 5 : 0;
            unsigned expected = (cube ? faces[side] : colors[3u & ~clear]) & 0xffffff;
            unsigned got = v.xrgb[y*v.stride+x] & 0xffffff;
            if (got != expected) {
                fprintf(stderr, "fixed axes cube=%d mask=%u path=%u (%u,%u): %06x vs %06x\n",
                        cube, mask, path, x, y, got, expected);
                assert(0);
            }
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// Omit a page between used vertices. Vertex 341 crosses a page and
// vertex 65535 must stay addressable in both single and split streams.
static uint8_t *mesh_sparse_page(void *ptr, uint32_t linear, bool write)
{
    if (linear == 0x80000000) return (uint8_t *)ptr + 0xf0000;
    if (linear == 0x102000) return NULL;
    return mesh_page(ptr, linear, write);
}

static void mesh_sparse_snapshot(void)
{
    uint8_t *input = malloc(MESH8_DATA);
    uint16_t *remap = malloc(RS8_MAX_VERTICES * sizeof *remap);
    ND2 d = {.page = mesh_sparse_page, .context = input, .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && remap && d.gpu);
    for (unsigned i = 0; i < 65536; ++i) {
        uint32_t data[3] = {i, i+1, 2*i};
        memcpy(input + i*12, data, 12);
    }
    const RS8Gather layout = {.count=2, .source={{0x100000, 65536*12, 12}, {0x100000, 65536*12, 12}},
                              .field={{1,0,4}, {0,4,8}}};
    memcpy(input+0xf0000, &layout, sizeof layout);
    for (unsigned split = 0; split <= 1; ++split) {
        RS8Packet q = {.vertices = split ? 0x80000000 : 0x100000, .stride = 12, .bytes = 65536*12,
                       .primitive = RS8_SINGLE, .count = 2, .indices = 0x1e0000, .index_stride = 6};
        uint16_t ix[6] = {65535, 341, 0, 341, 65535, 341};
        const uint32_t expected[] = {0, 1, 2, 1, 0, 1};
        uint32_t indices[6];
        unsigned base, length;
        assert(rs8_mesh_indices(&q, (uint8_t *)ix, indices, &base, &length) && !base && length == q.bytes);
        uint8_t packed[6*12];
        memset(packed, 0x5a, sizeof packed);
        assert(rs8_mesh_snapshot(&d, packed, &q, base, &length, indices, remap));
        assert(length == 36 && packed[length] == 0x5a && !memcmp(indices, expected, sizeof expected));
        for (unsigned i = 0; i < 6; ++i)
            assert(!memcmp(packed + 12*indices[i], input + 12*ix[i], 12));
        ix[5] = 700;
        assert(rs8_mesh_indices(&q, (uint8_t *)ix, indices, &base, &length));
        assert(!rs8_mesh_snapshot(&d, packed, &q, base, &length, indices, remap));
    }
    // A tween may use just three vertices of a large source buffer.
    // Do not read its unused gap or fold the repeated second key frame
    // into a different index after the sparse remap.
    const RS8Gather tween = {.count=1 | RS8_TWEEN_POSITION,
        .source={{0x100000,65536*12,12}, {0x1e0ffb,12,0}}, .field={{0,0,12},{1,0,12}}};
    memcpy(input+0xf0000, &tween, sizeof tween);
    const float to[3] = {32,-16,8};
    memcpy(input+0xe0ffb, to, sizeof to);
    RS8Packet q = {.vertices=0x80000000, .stride=12, .bytes=65536*12, .fvf=2, .tween_factor=0x3e800000,
                   .primitive=RS8_SINGLE, .count=2, .indices=0x1e0000, .index_stride=6};
    uint16_t ix[6] = {65535,341,0,341,65535,341};
    uint32_t indices[6];
    unsigned base, length;
    float snapshot[6][3];
    for (unsigned i = 0; i < 6; ++i) {
        float from[3] = {ix[i],-2.f*ix[i],4};
        memcpy(input + 12*ix[i], from, sizeof from);
    }
    assert(rs8_mesh_indices(&q, (uint8_t *)ix, indices, &base, &length));
    assert(rs8_mesh_snapshot(&d, (uint8_t *)snapshot, &q, base, &length, indices, remap));
    assert(length == 36);
    memset(input, 0, MESH8_DATA);
    for (unsigned i = 0; i < 6; ++i) {
        assert(indices[i] < 3);
        const float *v = snapshot[indices[i]];
        assert(v[0] == .75f*ix[i] + 8 && v[1] == -1.5f*ix[i] - 4 && v[2] == 5);
    }
    free(input);
    free(remap);
    free(d.gpu);
}

// A whole draw between two meshes overlaps both at equal depth.
// Treating it as a separate pass, skipping it, or replaying all
// expanded draws last will change the colour or the packet counts.
static void mesh_overlay(const RS8Target *target, unsigned stage, bool reference)
{
    RS8Packet q = *target->q;
    q.count = 10;
    q.style.compare_z = 4;
    q.style.cull = 1;
    RS8Target r = *target;
    r.q = &q;
    RS8Vertex v[30];
    for (unsigned i = 0; i < 5; ++i) {
        RS8Vertex *p = v + 6*i;
        quad(p, (float)(8*i+stage*96), 16.f, 8.f, 32.f, 1.f);
        for (unsigned k = 0; k < 6; ++k) {
            p[k].z = .25f;
            p[k].rw = 1.f;
            p[k].diffuse = stage == 2 ? 0xff0000ffu : 0xffff0000u;
            p[k].secondary = 0;
        }
        if (reference) {
            rs8_triangle(&r, p);
            rs8_triangle(&r, p + 3);
        }
    }
    if (!reference) assert(rs8_enqueue(&r, v));
}

// Finish an indexed draw and an overlay with points crossing both
// edges of the scissor. Use an unused span ahead of the index array.
static void scissor_points(ND2 *d, const RS8Target *test, const RS8Target *reference)
{
    uint8_t *input = d->context;
    d->state.address = 0x100001;
    RS8PointDraw call = {.state = {.size=0x40800000, .minimum=0x3f800000, .maximum=0x43800000}};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.op=RS8_MODEL, .version=test->q->version, .cards=1, .size=sizeof(*q),
        .width=512, .height=256, .primitive=RS8_POINTS, .vertices=0x190000, .count=256,
        .stride=16, .fvf=0x42, .bytes=256*16,
        .style={.z=1, .write_z=1, .compare_z=4, .cull=3, .shade=2}};
    model->tl = (RS8Transform){.width=512, .height=256, .far_z=0x3f800000};
    for (unsigned i = 0; i < 4; ++i)
        model->tl.world[5*i] = model->tl.view[5*i] = model->tl.projection[5*i] = 0x3f800000;
    assert(sizeof call + 1 < 4092);
    memcpy(input + 1, &call, sizeof call);
    for (unsigned i = 0; i < q->count; ++i) {
        float v[] = {i / 128.f - 1, (i & 1) ? -.5f : .75f, .125f};
        uint32_t color = 0xffff00ff;
        memcpy(input + 0x90000 + 16*i, v, 12);
        memcpy(input + 0x90000 + 16*i + 12, &color, 4);
    }
    RS8Target gpu = *test, cpu = *reference;
    gpu.q = q;
    assert(rs8_mesh_points(d, &gpu));
    RS8PSBatch batch = {.budget=RS8_AREA_LIMIT};
    cpu.q = q;
    assert(rs8_points(d, q, &batch, NULL, false, false, false) && batch.visible);
    for (unsigned i = 0; i < batch.visible; ++i) rs8_triangle(&cpu, batch.position + 3*i);
    free(batch.position);
}

// One reflection target contains two viewports, intervening screen
// draws and points. Changing only the scissor must not reorder draws
// or allow neighbouring projected materials to use the wrong rectangle.
static void mesh_rectangles(bool wide, bool replay)
{
    enum { W = 512, H = 256 };
    static const struct { RS8Rect clip; unsigned mesh, color; } draws[] = {
        {{9, 8, 218, 241}, 0, 0xffb0c030},
        {{0}, 1, 0xff531172},
        {{101, 29, 252, 139}, 0, 0xff2f7138},
        {{213, 95, 397, 155}, 0, 0xffdf1102},
        {{441, 0, W, H}, 1, 0xffffffff}, // empty viewport intersection
        {{284, 87, W, H}, 2, 0xff3092df},
        {{10, 196, 205, 245}, 0, 0xff802020}
    };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels=calloc(1, XPDM_BYTES), .page=mesh_page, .context=input, .gpu=malloc(ND2_GPU_BYTES)};
    ND2 cpu = {.pixels=d.pixels, .gpu=malloc(ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && cpu.gpu && !rs8_pending());
    unsigned saved = state;
    memset(d.gpu, 0xff, ND2_GPU_BYTES);
    memset(cpu.gpu, 0xff, ND2_GPU_BYTES);
    typedef struct { float x, y, z; uint32_t color; } Vertex;
    RS8Packet q = {.op=RS8_MODEL, .version=wide ? RS8_VERSION_XRGB : RS8_VERSION,
        .size=sizeof q, .cards=1, .width=W, .height=H, .vertices=0x100000, .bytes=4*sizeof(Vertex),
        .indices=0x110000, .index_stride=6, .primitive=RS8_SINGLE, .stride=sizeof(Vertex), .fvf=0x42,
        .style={.cull=1, .shade=2, .z=1, .write_z=1, .compare_z=4, .stage={.color=1, .alpha=1}}};
    const uint16_t indices[6] = {0,1,2,2,1,3};
    memcpy(input+0x10000, indices, sizeof indices);
    RS8Target test, ref;
    assert(rs8_target(&test, NULL, 1, &d, &q) && rs8_target(&ref, NULL, 1, &cpu, &q));
    RS8Stats before = rs8_stats;
    for (unsigned i = 0; i < sizeof draws / sizeof *draws; ++i) {
        test.scissor = ref.scissor = draws[i].clip;
        RS8Vertex v[6];
        quad(v, -.5f, -.5f, W, H, 1);
        for (unsigned j = 0; j < 6; ++j) {
            v[j].z = .25f;
            v[j].rw = 1;
            v[j].diffuse = draws[i].color;
            v[j].secondary = 0;
        }
        if (draws[i].mesh) {
            q.count = 192; // two triangles followed by degenerates
            RS8Transform t = {.x=(draws[i].mesh-1)*W/2, .y=16, .width=W/2, .height=H-32, .far_z=0x3f800000};
            for (unsigned k = 0; k < 4; ++k) {
                t.world[k*5] = t.view[k*5] = t.projection[k*5] = 0x3f800000;
                ((Vertex *)input)[k] = (Vertex){k&1 ? 1 : -1, k&2 ? -1 : 1, .25f, draws[i].color};
            }
            assert(rs8_mesh_triangles(&d, &test, &t, NULL));
            if (!rs8_limit_viewport(&ref, &t)) continue;
        } else {
            q.count = 2;
            assert(rs8_enqueue(&test, v));
        }
        rs8_triangle(&ref, v);
        rs8_triangle(&ref, v+3);
    }
    test.scissor = ref.scissor = (RS8Rect){16, 23, 476, 191};
    scissor_points(&d, &test, &ref);
    assert(rs8_queue.materials == 8 && rs8_queue.region.faces == 8 && rs8_queue.mesh_primitives == 832);
    memset(input, 0xdb, MESH8_DATA);
    mesh_error = replay;
    rs8_flush();
    mesh_error = false;
    assert(rs8_stats.replays == before.replays + replay && rs8_stats.batches == before.batches + !replay);
    assert(!memcmp(cpu.gpu, d.gpu, ND2_GPU_BYTES));
    free(cpu.gpu);
    free(d.gpu);
    free(d.pixels);
    free(input);
    state = saved;
}

static void mesh_pass(bool wide, bool recovery, unsigned draws, unsigned program, bool clipped)
{
    bool direct = program == 22;
    bool gradient = program == 29;
    bool sm2 = program == 27 || program == 28 || gradient;
    bool depth = program == 23 || program == 24 || program == 27;
    bool dependent = program == 25 || program == 28 || gradient;
    bool cascade = program == 26;
    bool phase = program == 24 || program == 25 || cascade;
    if (direct || depth || phase || sm2) program = 2;
    // The last legal WORD index must not be mistaken for strip restart.
    const unsigned bias = 65536 - MESH8_VERTS;
    uint8_t *input = calloc(1, MESH8_DATA);
    uint8_t *ram = calloc(1, XPDM_BYTES);
    uint16_t *cpu = malloc(ND2_GPU_BYTES);
    ND2 d = {.pixels = (uint32_t *)ram, .page = mesh_page, .context = input,
             .gpu = malloc(ND2_GPU_BYTES)};
    assert(input && ram && cpu && d.gpu);
    memset(d.gpu, 0xff, ND2_GPU_BYTES);
    memset(cpu, 0xff, ND2_GPU_BYTES);
    RS8Packet q = {.op = RS8_MODEL, .version = wide ? RS8_VERSION_XRGB : RS8_VERSION,
        .cards = 1, .size = sizeof q, .width = 512, .height = 256,
        .vertices = 0x100000 + 4092, .indices = 0x100000 + 768 * 1024,
        .index_stride = 6, .start = 0u - bias, .bytes = MESH8_VERTS * 32,
        .count = MESH8_FACES, .primitive = RS8_SINGLE, .stride = 32, .fvf = 0x112,
        .style = {.z = 1, .write_z = 1, .compare_z = 4, .cull = 3, .shade = 2,
                  .stage = {.color = 4, .color1 = 2, .color2 = 1, .alpha = 2,
                            .alpha1 = 2, .u = 1, .v = 1, .min = 1, .mag = 1, .mip = 1}},
        .image = {.width = 1, .height = 1, .levels = 1, .format = RS8_565,
                  .offset = {XPDM_HEAP}, .pitch = {4}}};
    memset(ram + XPDM_HEAP, 0xff, 2);
    // A single surviving lane per 2x2 quad must still sample the
    // second mip (white). Both neighbours disagreeing in Z must
    // not force a bogus derivative and pick black instead.
    unsigned format = program >= 12 ? program - 11 : 0;
    if (format) {
        // One DXT block, native ARGB, both together, or a third
        // 565 image that must force the general sampler.
        program = format == 4 ? 4 : format == 3 ? 3 : format == 2 ? 1 : 0;
        q.image.pitch[0] = 8;
        if (format >= 5) {
            program = (format - 5) & 1;
            q.style.stage.color2 = format >= 7;
            q.style.stage.alpha = format >= 7 ? 2 : 4;
            q.style.stage.alpha2 = format >= 9;
            q.style.stage.min = q.style.stage.mag = q.style.stage.mip = 2;
            q.image.format = RS8_8888;
            q.image.width = 2;
            assert(rs8_append_level(&q.image, XPDM_HEAP + 8, 4));
            const uint32_t pixels[] = {0xff228800, 0xff448822, 0xff6622ee};
            memcpy(ram + XPDM_HEAP, pixels, sizeof pixels);
        } else if (format == 2) {
            q.image.format = RS8_8888;
            q.image.width = 2;
            const uint32_t pixels[] = {0xffffffff, 0xffff00ff};
            memcpy(ram + XPDM_HEAP, pixels, sizeof pixels);
        } else {
            q.image.format = RS8_DXT1;
            q.image.width = q.image.height = 4;
            const uint32_t blocks[] = {0x0000ffff, 0x55550000};
            memcpy(ram + XPDM_HEAP, blocks, sizeof blocks);
        }
    }
    unsigned change = program >= 7 ? program - 6 : 0;
    if (change) program = 1;
    bool sparse = program == 5 || program == 6 || cascade;
    if (sparse) {
        program = program == 5 || cascade ? 2 : 0;
        q.style.stage.mip = 2;
        q.image = (RS8Image){.width = 4, .height = 4, .levels = 2, .format = RS8_565,
            .offset = {XPDM_HEAP, XPDM_HEAP + 32}, .pitch = {8, 4}};
        memset(ram + XPDM_HEAP, 0, 32);
        memset(ram + XPDM_HEAP + 32, 0xff, 8);
        for (unsigned y = 0; y < q.height; ++y)
            for (unsigned x = 0; x < q.width; ++x)
                if ((y & 1) || !(x & 1)) {
                    unsigned i = ND2_GPU_WORDS + y * ND2_GPU_PITCH + x;
                    cpu[i] = d.gpu[i] = 0;
                }
    }
    RS8Target test, reference;
    assert(rs8_target(&test, NULL, 1, &d, &q));
    if (clipped) test.scissor = (RS8Rect){7, 0, 217, 191};
    reference = test;
    reference.view[0].color = cpu;
    reference.view[0].depth = cpu + ND2_GPU_WORDS;
    reference.view[0].xrgb = wide ? (uint32_t *)cpu + ND2_GPU_WORDS : NULL;
    RS8Transform t = {.width = q.width, .height = q.height, .far_z = 0x3f800000,
                        .lighting = 1, .count = 8, .normalize = 1};
    for (unsigned i = 0; i < 4; ++i) {
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
        t.surface.diffuse[i] = 0x3f800000;
    }
    for (unsigned i = 0; i < t.count; ++i) {
        t.lights[i].kind = 3;
        t.lights[i].direction[2] = 0x3f800000;
        t.lights[i].diffuse[1] = 0x3e000000; // 1/8
    }
    uint16_t *ix = (uint16_t *)(input + (q.indices - 0x100000));
    unsigned n = 0;
    for (unsigned y = 0; y <= GRID8; ++y) for (unsigned x = 0; x <= GRID8; ++x) {
        unsigned i = y * (GRID8+1) + x;
        float v[] = {(float)x/64 - 1, 1 - (float)y/64, .25f, 0,0,-1, x/128.f, y/128.f};
        if (dependent) v[6] += .5f / q.width;
        if (sparse) {
            v[6] = x * 2.f;
            v[7] = (float)y;
        } else if (format >= 7) {
            // Minification, wrapped negative coordinates and large
            // offsets. Derivatives still select the second level.
            v[6] = (format >= 9 ? -8192.f : 0.f) - x * 4.f;
            v[7] = (format >= 9 ? 4096.f : 0.f) + y * 2.f;
        }
        memcpy(input + 4092 + i * 32, v, 32);
        if (x == GRID8 || y == GRID8) continue;
        unsigned a = i + bias, b = a + GRID8 + 1;
        ix[n++] = a; ix[n++] = a+1; ix[n++] = b;
        ix[n++] = b; ix[n++] = a+1; ix[n++] = b+1;
    }
    assert(n == 3*q.count && ix[n-1] == 65535);
    unsigned layers = program >= 3 ? program - 1 : 1;
    if (layers > 1) program = 0;
    RS8Second next = {0}, third = {0};
    if (layers > 1) {
        q.op = layers == 3 ? RS8_TRIPLE_MODEL : RS8_DUAL_MODEL;
        next.layer = (RS8Layer){.image = q.image, .stage = q.style.stage};
        next.layer.image.offset[0] = XPDM_HEAP + 4;
        next.layer.image.width = 2;
        next.layer.stage.color = 2;
        next.transform = 2;
        // Transform actual UVs and select a two-colour strip. Use a
        // generated eye-space position on a separate third sampler.
        for (unsigned k = 0; k < 4; ++k) next.texture[5*k] = 0x3f800000;
        next.texture[8] = 0x3e800000; // +0.25 by homogeneous promotion
        uint16_t strip[] = {0x07e0, 0xf800, 0, 0x001f};
        if (format) {
            next.layer.image.format = RS8_8888;
            next.layer.image.offset[0] = XPDM_HEAP + 8;
            next.layer.image.height = 1;
            const uint32_t pair[] = {0xff00ff00, 0xffff0000};
            memcpy(ram + XPDM_HEAP + 8, pair, sizeof pair);
        } else memcpy(ram + XPDM_HEAP + 4, strip, sizeof strip);
        reference.next = test.next = next.layer;
        if (layers == 3) {
            third = next;
            if (format) {
                third.layer.image.format = RS8_565;
                third.layer.image.pitch[0] = 4;
                third.layer.image.offset[0] = XPDM_HEAP + 16;
                memcpy(ram + XPDM_HEAP + 16, strip + 2, 4);
            } else third.layer.image.offset[0] += 4;
            third.layer.stage.color = 7;
            third.layer.stage.coord = 2u << 16;
            third.transform = 0;
            reference.third = test.third = third.layer;
        }
    }
    RS8VSDraw call = {.binding = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1}};
    call.triple.env.dual.model.tl = t;
    RS8VSCode *code = (RS8VSCode *)(input + 0xf0000);
    if (program) {
        // m4x4, relative constant read, masked multiply-add, swizzle and UV.
        q.op = program == 2 ? RS8_PS_DRAW : RS8_VS_DRAW;
        if (phase) q.op = cascade ? RS8_CASCADE6 : RS8_PS14_DRAW;
        if (sm2) q.op = RS8_PS20_DRAW;
        *code = (RS8VSCode){.input = {3, (24 << 8) | 2}, .size = 21, .code = {
            20, 0xc00f0000, 0x90e40000, 0xa0e40000,
            1,  0xb0010000, 0xa0000004,
            1,  0x800f0000, 0xa0e42004,
            4,  0x80060000, 0x80e40000, 0xa0e40006, 0xa0e40007,
            1,  0xd00f0000, 0x80e10000,
            1,  0xe00f0000, 0x90e40001
        }};
        RS8Vec *k = (RS8Vec *)(input + 0xf1000);
        for (unsigned i = 0; i < 4; ++i) k[i][i] = 1.f;
        k[4].x = 1.f;
        k[5] = (RS8Vec){1, .5f, 1, 1};
        k[6] = (RS8Vec){0, 1, 0, 0};
        k[7] = (RS8Vec){0, -.5f, 0, 0};
        if (sm2) {
            code->code[19] = 0xe00f0007; // oT7
            code->code[20] = 0x90ec0001;
        } else if (phase) {
            // oT5 = (u, 1, 0, 1) for texdepth and the dependent
            // lookup. The fixed cascade needs both u and v.
            code->code[19] = 0xe00f0005;
            if (!cascade) code->code[20] = 0x90ec0001;
        } else if (depth) {
            // oT0 = (u, 1, 0, 1), oT1 and oT2 select the numerator
            // and denominator. Vertex Z=1/4 would fail everywhere.
            code->code[20] = 0x90ec0001;
            const uint32_t rows[] = {1, 0xe00f0001, 0xa0e40000, 1, 0xe00f0002, 0xa0e40001};
            memcpy(code->code + code->size, rows, sizeof rows);
            code->size += 6;
        }
        if (depth) {
            for (unsigned y = 0; y < q.height; ++y) for (unsigned x = 0; x < q.width; ++x) {
                unsigned i = ND2_GPU_WORDS + y * ND2_GPU_PITCH + x;
                cpu[i] = d.gpu[i] = 8192;
            }
        }
        if (change == 1) { // same program, different constants
            k[5].x = 0;
            k[7].z = 1.f;
        }
        if (change == 2) code->code[17] = 0x80e40000; // replace the colour swizzle
        if (change == 3) code->input[1] = (16 << 8) | 2;
        if (change >= 4) {
            // The last instruction changes the colour, including at the
            // specialization boundary and one instruction beyond it.
            unsigned n = change == 4 ? 64 : 65;
            for (unsigned i = 6; i < n; ++i) {
                code->code[code->size++] = 1;
                code->code[code->size++] = i+1 == n ? 0xd00f0000 : 0x800f0001;
                code->code[code->size++] = 0x80e40000;
            }
        }
    }
    RS8PSState ps = {0};
    RS8PS20State storage = {0};
    const RS8PSState *state = sm2 ? &storage.base : &ps;
    bool pixel = program == 2;
    if (pixel) {
        RS8PSCode fn = {.size = 6, .code = {66, 0xb00f0000, 5, 0x800f0000, 0xb0e40000, 0x90e40000}};
        if (depth)
            fn = (RS8PSCode){.size = 12, .code = {RS8_PS13, 64, 0xb00f0000,
                71, 0xb00f0001, 0xb0e40000, 84, 0xb00f0002, 0xb0e40000,
                1, 0x800f0000, 0x90e40000}};
        assert(rs8_ps_decode(&ps.program, &fn));
        ps.map[0].face[0] = q.image;
        ps.map[0].stage = q.style.stage;
        if (cascade) {
            ps.program = (RS8PSProgram){.addressing = 6, .phase14 = 1, .samples = 63, .coords = 63};
            ps.map[5] = ps.map[0];
            for (unsigned i = 0; i < 5; ++i) {
                ps.map[i].stage = q.style.stage;
                ps.map[i].face[0] = (RS8Image){.width = 1, .height = 1, .levels = 1,
                    .format = RS8_565, .offset = {XPDM_HEAP + 32}, .pitch = {4}};
            }
        } else if (phase && depth) {
            RS8PS14Code z = {.size = 10, .code = {RS8_PS14, 64, 0x80070005, 0xb0e40005,
                RS8_PHASE, 87, 0x800f0005, 1, 0x800f0000, 0x90e40000}};
            assert(rs8_ps14_decode(&ps.program, &z));
        } else if (dependent) {
            // Even and odd pixels sample 0 and 1. This footprint must
            // select white at mip 1, never black at mip 0, including
            // pairs that span an internal triangle edge.
            RS8PS14Code pair = {.size = 12, .code = {RS8_PS14, 66, 0x800f0005, 0xb0e40005,
                RS8_PHASE, 66, 0x800f0004, 0x80e40005, 5, 0x800f0000, 0x80e40004, 0x90e40000}};
            assert(rs8_ps14_decode(&ps.program, &pair));
            ps.map[5].stage = ps.map[4].stage = q.style.stage;
            ps.map[5].face[0] = (RS8Image){.width = q.width, .height = 1, .format = RS8_8888};
            assert(rs8_append_level(&ps.map[5].face[0], XPDM_HEAP + 16, q.width * 4));
            for (unsigned i = 0; i < q.width; ++i)
                d.pixels[XPDM_HEAP/4 + 4 + i] = i & 1 ? 0xffffffff : 0xff000000;
            ps.map[4].stage.mip = 2;
            ps.map[4].face[0] = (RS8Image){.width = 2, .height = 1, .levels = 2,
                .format = RS8_8888, .offset = {XPDM_HEAP, XPDM_HEAP + 8}, .pitch = {8, 4}};
            memset(ram + XPDM_HEAP, 0, 8);
            d.pixels[XPDM_HEAP/4 + 2] = 0xffffffff;
        }
        if (sm2) {
            // t7 drives either oDepth or a dependent read. r11 is
            // both the coordinate source and the second destination.
            RS8PS20Code z = {.size = 12, .code = {
                0x0200001f, 0x80000000, 0xb00f0007,
                0x0200001f, 0x80000000, 0x900f0000,
                0x02000001, 0x900f0800, 0xb0000007,
                0x02000001, 0x800f0800, 0x90e40000
            }};
            RS8PS20Code pair = {.size = 24, .code = {
                0x0200001f, 0x80000000, 0xb00f0007,
                0x0200001f, 0x80000000, 0x900f0000,
                0x0200001f, 0x90000000, 0xa00f080f,
                0x0200001f, 0x90000000, 0xa00f0806,
                0x03010042, 0x800f000b, 0xb0e40007, 0xa0e4080f,
                0x03000042, 0x800f000b, 0x80e4000b, 0xa0e40806,
                0x03000005, 0x800f0800, 0x80e4000b, 0x90e40000
            }};
            RS8PS20Info info;
            if (gradient) {
                // Read a high frequency texture, take its derivatives
                // within the current quad, and reuse the source register
                // for a predicated sample of the second texture.
                const unsigned op[] = {
                    0x0200005b, 0x800f001e, 0x80e4000b,
                    0x0200005c, 0x800f001f, 0x80e4000b,
                    0x0305005e, 0xb00f1000, 0x8000001e, 0xa0000000,
                    0x1600005d, 0x800f000b, 0xb0001000, 0x80e4000b, 0xa0e40806, 0x80e4001e, 0x80e4001f
                };
                memcpy(pair.code + 16 + sizeof op/4, pair.code + 20, 16);
                memcpy(pair.code + 16, op, sizeof op);
                assert(rs8_ps20_stream(&info, storage.inst, pair.code, 20 + sizeof op/4, 2));
            } else assert(rs8_ps20_decode(&info, storage.inst, depth ? &z : &pair));
            storage.base.model20 = 1;
            storage.base.program.count = info.count;
            storage.base.program.coords = info.coords;
            storage.base.program.samples = info.samples;
            storage.base.program.writes_depth = info.writes_depth;
            storage.helpers = info.dependent;
            if (dependent) {
                assert(info.dependent == (gradient ? RS8_PS2A_QUAD : 64));
                storage.extra[9] = ps.map[5];
                storage.extra[0] = ps.map[4];
            }
        }
        if (direct) {
            RS8PSMap *m = ps.map;
            m->face[0] = (RS8Image){.width=4, .height=4, .levels=1, .format=RS8_DXT5,
                                    .offset={XPDM_HEAP}, .pitch={16}};
            // The same opaque green used by the uncompressed reference.
            const uint32_t bc3[4] = {0xff, 0, 0x07e007e0, 0};
            memcpy(ram + XPDM_HEAP, bc3, sizeof bc3);
            m->stage.min = m->stage.mag = m->stage.mip = 2;
            assert(rs8_ps_direct_dxt5(&ps));
        }
        q.image = (RS8Image){0};
    }
    RS8Packet check = q;
    reference.q = &check;
    if (pixel) {
        RS8PSBatch batch = {.budget = RS8_AREA_LIMIT};
        RS8PSDraw full = {.vertex = call};
        assert(rs8_ps_geometry(&d, &check, &full, state, &batch, NULL));
        assert(batch.visible == q.count);
        for (unsigned i = 0; i < batch.visible; ++i)
            rs8_raster(&reference, batch.position + 3*i, state, batch.face + i);
        free(batch.position);
        free(batch.face);
    } else {
        RS8Vertex *v = program ? rs8_vs_vertices(&d, &check, &call, NULL, NULL) :
                                 rs8_model_vertices(&d, &check, &t,
                                      layers > 1 ? &next : NULL, layers == 3 ? &third : NULL, NULL);
        assert(v && check.count == q.count);
        for (unsigned i = 0; i < check.count; ++i) rs8_triangle(&reference, v + i*3);
        free(v);
    }
    if (depth) {
        for (unsigned y = 0; y < q.height; ++y) for (unsigned x = 0; x < q.width; ++x) {
            unsigned i = y * ND2_GPU_PITCH + x;
            assert(reference.view[0].depth[i] == (x <= 64 ? x * 128 : 8192));
            if (wide) assert(reference.view[0].xrgb[i] == (x <= 64 ? 0x00ff00 : 0xffffffff));
            else assert(cpu[i] == (x <= 64 ? 0x07e0 : 0xffff));
        }
    } else assert(cpu[ND2_GPU_WORDS + 11] == 16384);
    if (change) {
        unsigned expected = change == 1 ? 0x0000ff : change == 3 ? 0x00ff00 : 0xff0000;
        assert(wide && reference.view[0].xrgb[11] == expected);
    } else if (format >= 5) {
        // Both base texels have G = 136. The second mip has G = 34.
        if (wide) assert(reference.view[0].xrgb[11] == (format >= 7 ? 0x002200 : 0x008800));
        else assert(cpu[11] == (format >= 7 ? 0x0100 : 0x0440));
    } else if (wide) assert(reference.view[0].xrgb[11] == 0x00ff00);
    else assert(cpu[11] == 0x07e0);
    if (layers > 1) {
        if (wide) assert(reference.view[0].xrgb[220] == (layers == 3 ? 0xff00ffu : 0xff0000u));
        else assert(cpu[220] == (layers == 3 ? 0xf81fu : 0xf800u));
    }
    ix[0] = bias - 1;
    const RS8VSBinding *binding = program ? &call.binding : NULL;
    assert(!rs8_mesh_triangles(&d, &test, &t, binding) && !rs8_pending());
    if (program) {
        ix[0] = bias;
        code->code[3] += 93; // matrix would exceed c95
        assert(!rs8_mesh_triangles(&d, &test, &t, binding) && !rs8_pending());
        code->code[3] -= 93;
        code->input[0] += 256; // unaligned declaration uses the interpreter
        assert(!rs8_mesh_triangles(&d, &test, &t, binding) && !rs8_pending());
        code->input[0] -= 256;
    }
    ix[0] = bias;
    mesh_error = recovery;
    RS8Stats before = rs8_stats;
    uint64_t start = now();
    bool mixed = draws == 2;
    for (unsigned j = 0; j < draws; ++j) {
        if (mixed) mesh_overlay(&test, j, false);
        if (layers > 1) {
            RS8Second bad = next;
            bad.layer.stage.coord = 9;
            assert(!rs8_mesh_batch(&d, &test, &t, NULL, NULL, &bad, NULL));
            assert(rs8_mesh_batch(&d, &test, &t, NULL, NULL, &next, layers == 3 ? &third : NULL));
        } else assert(rs8_mesh_program(&d, &test, &t, binding, pixel ? state : NULL));
    }
    if (mixed) {
        mesh_overlay(&test, 2, false);
        reference.q = &q;
        mesh_overlay(&reference, 2, true);
        assert(rs8_queue.materials == 5 && rs8_queue.region.faces == 30);
        assert(rs8_queue.mesh_primitives == 2*q.count);
        if (clipped) {
            scissor_points(&d, &test, &reference);
            assert(rs8_queue.materials == 6);
            assert(cpu[ND2_GPU_WORDS + 32*1024 + 8] == 8192);
            assert(cpu[ND2_GPU_WORDS + 32*1024 + 6] == 65535);
            assert(cpu[ND2_GPU_WORDS + 32*1024 + 217] == 65535);
            assert(cpu[ND2_GPU_WORDS + 191*1024 + 8] == 65535);
        }
        assert(rs8_stats.batches == before.batches && rs8_stats.replays == before.replays);
    }
    uint64_t mid = now();
    // Neither path can refer back to guest allocations.
    memset(input, 0xcc, MESH8_DATA);
    memset(&ps, 0, sizeof ps);
    memset(&storage, 0, sizeof storage);
    memset(ram + XPDM_HEAP, 0, 40);
    if (dependent) memset(ram + XPDM_HEAP + 16, 0, 2048);
    memset(&next, 0, sizeof next);
    memset(&third, 0, sizeof third);
    if (mixed && !program) {
        d.gpu_finish = rs8_flush;
        d.state.active = wide ? ND2_XRGB : ND2_RGB565;
        late_error = recovery;
        assert(rs8_submit_end(&d) && d.fence);
        nd2_sync(&d);
        assert(!d.fence);
        late_error = false;
    } else rs8_flush();
    uint64_t end = now();
    mesh_error = false;
    assert(rs8_stats.refused == before.refused);
    assert(rs8_stats.replays == before.replays + recovery);
    assert(rs8_stats.metal == before.metal + (recovery ? 0 : draws*q.count + (mixed ? 30 : 0) + (clipped ? 256 : 0)));
    assert(rs8_stats.batches == before.batches + !recovery);
    assert(rs8_stats.object_draws == before.object_draws + (recovery ? 0 : draws + clipped));
    if (memcmp(cpu, d.gpu, ND2_GPU_BYTES)) {
        for (unsigned i = 0; i < ND2_GPU_BYTES / 2; ++i)
            if (cpu[i] != d.gpu[i]) {
                fprintf(stderr, "Indexed draw: wide=%u recovery=%u at %u: CPU=%04x Metal=%04x\n",
                        wide, recovery, i, cpu[i], d.gpu[i]);
                abort();
            }
    }
    printf("RS-GPU indexed %s: %u triangles, %u-bit, %s, %.3f ms staging, %.3f ms rendering\n",
           gradient ? "VS + PS 2.a conditional TEXLDD" :
           sm2 ? (depth ? "VS + PS 2.0 depth" : "VS + PS 2.0 mip") :
           cascade ? "VS + six stages" : dependent ? "VS + PS 1.4 mip" :
           phase ? "VS + PS 1.4 depth" : depth ? "VS + PS 1.3" :
           pixel ? "VS + PS 1.1" : program ? "VS 1.1" : layers == 3 ? "T&L, triple" :
           layers == 2 ? "T&L, dual" : "T&L, 8 lights",
           q.count * draws, wide ? 32 : 16, recovery ? "recovery" : "native",
           (mid - start) * 1.e-6, (end - mid) * 1.e-6);
    free(input);
    free(ram);
    free(cpu);
    free(d.gpu);
}

static void mesh_grid(bool wide, bool recovery, unsigned draws, unsigned program)
{
    mesh_pass(wide, recovery, draws, program, false);
}

// Independent screen-space check. A perspective grid exactly covers an
// offset viewport. Adjacent columns alternate between w = 1 and w = 2.
// Depth varies linearly across each strip, u varies as a ratio. Choose
// coordinates away from texel boundaries to distinguish the
// right perspective divide from either affine or double correction.
static void mesh_perspective(unsigned cell, bool recovery, unsigned shade, bool legacy,
                             unsigned fog, bool missing)
{
    enum { W = 256, H = 128, LEFT = 9, TOP = 13 };
    assert(cell == 4 || cell == 16);
    unsigned cols = W / cell, rows = H / cell;
    uint8_t *input = calloc(1, MESH8_DATA), *ram = calloc(1, XPDM_BYTES);
    ND2 d = {.pixels = (uint32_t *)ram, .page = mesh_page, .context = input,
             .gpu = malloc(ND2_GPU_BYTES)};
    assert(input && ram && d.gpu);
    memset(d.gpu, 0xff, ND2_GPU_BYTES);
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = 320, .height = 160,
        .vertices = 0x100ffc, .indices = 0x180000, .index_stride = 6,
        .bytes = (cols+1)*(rows+1)*20, .count = cols*rows*2,
        .primitive = RS8_SINGLE, .stride = 20, .fvf = 0x102,
        .style = {.z = 1, .write_z = 1, .compare_z = 4, .cull = 3, .shade = 2,
                  .stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                            .u = 1, .v = 1, .min = 1, .mag = 1, .mip = 1}},
        .image = {.width = 8, .height = 1, .levels = 1, .format = RS8_8888,
                  .offset = {XPDM_HEAP}, .pitch = {32}}};
    if (shade) {
        q.fvf = 0xc2; // untextured XYZ, diffuse and specular
        q.style.shade = shade;
        q.style.specular = 1;
        q.style.stage = (RS8Stage){.color=1, .alpha=1};
        q.image = (RS8Image){0};
    }
    RS8Transform t = {.x = LEFT, .y = TOP, .width = W, .height = H, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    // (x,y,z,1) -> (x,y,0.5,z)
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[14] = 0x3f000000;
    if (missing) {
        // Set zero varies across the grid, set seven is absent. Translate
        // the implicit FLOAT2(0,0) to the centre of the fourth texel.
        q.style.stage.coord = 7;
        t.transform = 2;
        t.texture[0] = 0x3f800000;
        t.texture[8] = 0x3ee00000; // 7/16
    }
    if (fog) {
        q.style.fog = 1;
        q.style.specular = 0;
        if (fog == 3) q.style.z = q.style.write_z = 0;
        if (fog >= 2) {
            t.fog_mode = 3; // Z of 1 is clear, 2 is fully fogged
            t.fog_start = 0x3f800000;
            t.fog_end = 0x40000000;
        }
    }
    const uint32_t colors[] = {0xff1122ee,0xff44cc22,0xffcc3311,0xff8800ee,
                               0xff776633,0xff44aa77,0xff009922,0xff00bbdd};
    memcpy(ram + XPDM_HEAP, colors, sizeof colors);
    uint16_t *ix = (uint16_t *)(input + 0x80000);
    unsigned n = 0;
    for (unsigned y = 0; y <= rows; ++y) for (unsigned x = 0; x <= cols; ++x) {
        unsigned i = y*(cols+1)+x;
        float w = 1+(x&1);
        float v[] = {(x*2.f/cols - 1.f)*w, (1.f - y*2.f/rows)*w, w,
                     (x&1) ? 31.f/32 : 1.f/32, .5f};
        if (shade) {
            uint32_t a[] = {x&1 ? 0xffff0000u : 0xff000000u,
                            x&1 ? 0xff000000u : 0xff00ff00u};
            if (fog) {
                a[0] = ~0u;
                a[1] = fog == 1 && !(x & 1) ? 0xff000000u : 0;
            }
            memcpy(v+3, a, sizeof a);
        }
        memcpy(input + 4092 + i*20, v, sizeof v);
        if (x == cols || y == rows) continue;
        unsigned b = i + cols + 1;
        ix[n++] = i; ix[n++] = i+1; ix[n++] = b;
        ix[n++] = b; ix[n++] = i+1; ix[n++] = b+1;
    }
    RS8Target target;
    assert(n == 3*q.count && rs8_target(&target, NULL, 1, &d, &q));
    RS8Stats before = rs8_stats;
    mesh_error = recovery;
    if (legacy) {
        // A DDI 8 packet still says Gouraud. Both the indexed draw and
        // a replay after buffer reuse must honour the host profile.
        assert(shade == RS8_SHADE_PERSPECTIVE && sizeof(RS8Model) < 4092);
        RS8Model draw = {.packet = q, .tl = t};
        draw.packet.style.shade = 2;
        memcpy(input + 1, &draw, sizeof draw);
        d.state.address = 0x100001;
        d.state.active = ND2_XRGB;
        rs8_configure_raster("legacy", NULL, NULL, NULL);
        assert(rs8_issue(&d, NULL, 1) == ND2_OK && rs8_pending());
    } else assert(rs8_mesh_triangles(&d, &target, &t, NULL));
    memset(input, 0xcc, MESH8_DATA);
    memset(ram + XPDM_HEAP, 0, sizeof colors);
    rs8_flush();
    if (legacy) rs8_configure_raster(NULL, NULL, NULL, NULL);
    mesh_error = false;
    assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + recovery);
    assert(rs8_stats.metal == before.metal + (recovery ? 0 : q.count));
    assert(rs8_stats.object_draws == before.object_draws + !recovery);
    for (unsigned y = 0; y < q.height; ++y) for (unsigned x = 0; x < q.width; ++x) {
        uint32_t color = 0xffffff, z = 65535;
        if (x - LEFT < W && y - TOP < H) {
            unsigned u = x - LEFT;
            unsigned i = u/cell & 1 ? cell - u%cell : u%cell;
            // w=1 weight (cell-i), w=2 weight i/2. All inputs are exact.
            unsigned texel = (2*(cell-i) + 31*i) / (4*(2*cell-i));
            assert(texel < sizeof colors / sizeof *colors);
            color = colors[missing ? 3 : texel] & 0xffffff;
            if (shade) {
                unsigned den = shade == 2 ? cell : 2*cell-i;
                unsigned red = (255*i + den/2)/den;
                unsigned green = (255*(den-i) + den/2)/den;
                color = (red << 16) | (green << 8);
                if (fog) {
                    unsigned factor = legacy ? green : (255*(cell-i) + cell/2)/cell;
                    color = 0x010101 * factor;
                }
            }
            if (q.style.z) z = ((2*cell-i)*65535u + 2*cell)/(4*cell);
        }
        unsigned at = y*ND2_GPU_PITCH + x;
        uint32_t got = target.view[0].xrgb[at] & 0xffffff;
        if (got != color || target.view[0].depth[at] != z) {
            fprintf(stderr, "perspective %u (%u,%u): expected %06x/%u, got %06x/%u\n",
                    cell, x, y, color, z, got, target.view[0].depth[at]);
            abort();
        }
    }
    printf("RS-GPU perspective: %u triangles, %s, viewport, %s and depth OK\n",
           q.count, recovery ? "recovery" : "Metal",
           fog ? (legacy ? "perspective fog" : "screen fog") :
           legacy ? "legacy Gouraud" : missing ? "default UV" : !shade ? "texture" : shade == 2 ? "affine colours" : "perspective colours");
    free(input);
    free(ram);
    free(d.gpu);
}

// Half-byte colours from fixed lighting, a VS 1.1 constant or vertex fog.
// The four original vertices are shared by both triangles. Recovery
// must reproduce the same endpoints after the input has been reused.
static void mesh_vertex_bytes(bool legacy, bool replay)
{
    enum { W = 64 };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    rs8_configure_raster(legacy ? "legacy" : "standard", NULL, NULL, NULL);
    RS8Packet q = {.version = RS8_VERSION_XRGB, .cards = 1, .size = sizeof q,
        .width = W, .height = W, .vertices = 0x100000, .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 192, .stride = 24, .bytes = 96,
        .style = {.cull = 1, .shade = 2, .stage = {.color = 1, .alpha = 1}}};
    RS8VSBinding bind = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000, .lighting = 1,
                      .fog_mode = 3, .fog_end = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    for (unsigned mode = 0; mode < 4; ++mode) {
        bool vs = mode & 1, fog = mode & 2;
        q.op = vs ? RS8_VS_DRAW : RS8_MODEL;
        q.fvf = vs ? 3 : 0x12;
        q.style.fog = fog;
        for (unsigned j = 0; j < 4; ++j) {
            float pos[] = {j & 1 ? 1 : -1, j & 2 ? -1 : 1, .5f, 0, 0, -1};
            memcpy(input + j*q.stride, pos, sizeof pos);
        }
        uint16_t ix[192*3] = {0,1,2,2,1,3};
        memcpy(input + 0x10000, ix, sizeof ix);
        RS8Vec color = fog ? (RS8Vec)1.f : (RS8Vec){.5f,.25f,.75f,1};
        memcpy(t.surface.emissive, &color, sizeof color);
        t.surface.diffuse[3] = 0x3f800000;
        RS8VSCode *p = (RS8VSCode *)(input + 0xf0000);
        *p = (RS8VSCode){.input = {3}, .size = 9, .code = {
            1, 0xc00f0000, 0x90e40000, 1, 0xd00f0000, 0xa0e40000, 1, 0xc0010001, 0x90aa0000}};
        memcpy(input + 0xf1000, &color, sizeof color);
        RS8Target r;
        assert(rs8_target(&r, NULL, 1, &d, &q));
        RS8View v = r.view[0];
        memset(v.xrgb, 0, W*v.stride*4);
        RS8Stats before = rs8_stats;
        mesh_error = replay;
        assert(rs8_mesh_triangles(&d, &r, &t, vs ? &bind : NULL));
        memset(input, 0xcc, MESH8_DATA);
        rs8_flush();
        mesh_error = false;
        assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + replay);
        assert(rs8_stats.metal == before.metal + (replay ? 0 : q.count));
        unsigned expected = fog ? (legacy ? 0x7f7f7f : 0x808080) : (legacy ? 0x7f3fbf : 0x8040bf);
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x)
            assert(v.xrgb[y*v.stride + x] == expected);
    }
    rs8_configure_raster(NULL, NULL, NULL, NULL);
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// Keep the last packed field flush with the end of the vertex. Force
// the indexed Metal path and overwrite the guest bytes before recovery.
static void mesh_packed_inputs(bool replay)
{
    static const struct {
        unsigned type, lo, hi, rgb;
        float x, y, z;
    } cases[] = {
        {8,  0x77c88109, 0,          0x0981c8, 1, 1, 1},
        {9,  0x20008000, 0,          0xff4000,-1, 1, 1},
        {10, 0x20008001, 0x0000a000, 0xff40bf,-1, 1,-1},
        {11, 0xffffffff, 0,          0xffff00, 1, 1, 1},
        {12, 0x1234ffff, 0x00004040, 0xff1240, 1, 1, 1},
        {13, 0xfffc0100, 0,          0x40bfff, 1.f/1024, 1.f/1024, 1.f/1024},
        {14, 0xe005ff80, 0,          0x40bfff,-1, 1,-1},
        {15, 0x3a008001, 0,          0xffbf00,-0x1p24f, 1, 1},
        {16, 0x80017bff, 0x3400be00, 0xffffbf, 1.f/65504, -0x1p24f,-.5f}
    };
    enum { W = 64 };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_VS_DRAW, .version = RS8_VERSION_XRGB, .cards = 1, .size = sizeof q,
        .width = W, .height = W, .vertices = 0x100000, .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 64, .fvf = 3,
        .style = {.cull = 1, .shade = 2, .stage = {.color = 1, .alpha = 1}}};
    RS8VSBinding bind = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        unsigned type = cases[i].type;
        q.stride = 12 + rs8_vs_width9(type);
        q.bytes = 4 * q.stride;
        for (unsigned j = 0; j < 4; ++j) {
            struct { float x, y, z; uint32_t lo, hi; } v =
                {j & 1 ? 1 : -1, j & 2 ? -1 : 1, .5f, cases[i].lo, cases[i].hi};
            memcpy(input + j*q.stride, &v, q.stride);
        }
        uint16_t ix[64*3] = {0,1,2,2,1,3};
        memcpy(input + 0x10000, ix, sizeof ix);
        RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
        *vs = (RS8VSCode){.input = {3, (12 << 8) + type + 1}, .size = 7, .code = {
            1, 0xc00f0000, 0x90e40000, 5, 0xd00f0000, 0x90e40001, 0xa0e40000}};
        *(RS8Vec *)(input + 0xf1000) = (RS8Vec){cases[i].x, cases[i].y, cases[i].z, 1};
        RS8Target r;
        assert(rs8_target(&r, NULL, 1, &d, &q));
        RS8View v = r.view[0];
        memset(v.xrgb, 0, W*v.stride*4);
        RS8Stats before = rs8_stats;
        mesh_error = replay;
        assert(rs8_mesh_triangles(&d, &r, &t, &bind));
        memset(input, 0xcc, MESH8_DATA);
        rs8_flush();
        mesh_error = false;
        assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + replay);
        assert(rs8_stats.metal == before.metal + (replay ? 0 : q.count));
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x)
            assert(v.xrgb[y*v.stride + x] == cases[i].rgb);
    }
    printf("RS-GPU packed vertex formats: %s, nine inputs OK\n", replay ? "recovery" : "Metal");
    free(input);
    free(d.pixels);
    free(d.gpu);
}

static RS8View mesh_ramp_draw(ND2 *d, RS8Packet *q, const RS8Transform *t, bool recovery)
{
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, d, q));
    if (q->style.fog & RS8_FOG_PIXEL)
        target.pixel_fog = (RS8PixelFog){q->style.fog & 7, t->fog_start, t->fog_end, t->density};
    RS8Stats before = rs8_stats;
    if (q->style.shade == 1 || q->style.fog == RS8_FOG_FACTOR) {
        // The projected path preserves the first colour of a flat
        // face and carries unclamped fog independently of specular.
        RS8Vertex *v = rs8_model_vertices(d, q, t, NULL, NULL, NULL);
        assert(v && rs8_enqueue(&target, v));
        free(v);
        fail = recovery;
    } else {
        mesh_error = recovery;
        assert(rs8_mesh_triangles(d, &target, t, NULL));
    }
    memset(d->context, 0xcc, MESH8_DATA);
    rs8_flush();
    fail = mesh_error = false;
    assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + recovery);
    assert(rs8_stats.metal == before.metal + (recovery ? 0 : q->count));
    return target.view[0];
}

// Only the first and last vertex pages are mapped. Each quad spans
// both pages. The DWORD index list starts across a page boundary.
static uint8_t *mesh_index32_page(void *ptr, uint32_t linear, bool write)
{
    assert(!write && !(linear & (ND2_PAGE - 1)));
    uint8_t *input = ptr;
    if (linear == 0x100000) return input;
    if (linear == 0x4ff000) return input + ND2_PAGE;
    if (linear == 0x600000 || linear == 0x601000) return input + 2*ND2_PAGE + (linear - 0x600000);
    if (linear == 0x80000000) return input + 4*ND2_PAGE;
    return NULL;
}

static void mesh_index32(bool gather, bool projected, bool replay)
{
    typedef struct { float x, y, z; uint32_t diffuse; } Vertex;
    enum { N = 128, W = 4*N, H = 32, BYTES = RS8_INDEX32_VERTICES * sizeof(Vertex) };
    _Static_assert(BYTES == 0x400000 && 2*N*sizeof(Vertex) == ND2_PAGE, "sparse vertex pages");
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_index32_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op=RS8_MODEL, .version=RS8_VERSION_XRGB, .cards=1, .size=sizeof q,
        .width=W, .height=H, .vertices=gather ? 0x80000000 : 0x100000, .bytes=BYTES,
        .stride=sizeof(Vertex), .indices=0x600fff, .index_stride=12, .count=2*N,
        .primitive=RS8_SINGLE, .fvf=0x42,
        .style={.cull=1, .shade=projected ? 1 : 2, .stage={.color=1,.alpha=1}}};
    RS8Transform t = {.width=W, .height=H, .far_z=0x3f800000};
    for (unsigned i = 0; i < 4; ++i)
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    RS8Gather layout = {.count=2, .source={{0x100000,BYTES,16},{0x100000,BYTES,16}},
                        .field={{1,0,12},{0,12,4}}};
    memcpy(input + 4*ND2_PAGE, &layout, sizeof layout);
    for (unsigned i = 0; i < N; ++i) {
        for (unsigned k = 0; k < 4; ++k) {
            unsigned j = 2*i + (k&1) + (k&2)*N;
            float x = (i + (k&1)) * (2.f/N) - 1;
            ((Vertex *)input)[j] = (Vertex){x, k&2 ? -1 : 1, .25f, 0xff000000 | (i+1)*0x010101};
        }
        unsigned a = 2*i, b = RS8_INDEX32_VERTICES-2*N+a;
        uint32_t ix[] = {a,a+1,b, b,a+1,b+1};
        memcpy(input + 3*ND2_PAGE - 1 + i*sizeof ix, ix, sizeof ix);
    }
    RS8View v = mesh_ramp_draw(&d, &q, &t, replay);
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x)
        assert((v.xrgb[y*v.stride+x] & 0xffffff) == (x/4+1)*0x010101);
    free(d.gpu);
    free(d.pixels);
    free(input);
}

// A 1/64 pixel shift decides which edge includes an integer centre.
// Add the horizontal coordinate to -4096 before cancelling that offset.
// The Z gradient is below one ULP of the intermediate translation.
// For projection use Q = 1 + 2^-13, Z' = Q * Z - 1, W' = Z.
// The first of five repeating rows falls just outside the near plane
// (Z' = -2^-26). The others straddle D16 thresholds in both directions.
static void mesh_camera_edges(bool recovery, bool projection)
{
    enum { N = 16, W = 16*N };
    typedef struct { float x, y, z; uint32_t diffuse; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = W, .height = W, .vertices = 0x100000,
        .bytes = 4*N*N*sizeof(Vertex), .indices = 0x110000, .index_stride = 6,
        .primitive = RS8_SINGLE, .count = 2*N*N, .stride = sizeof(Vertex), .fvf = 0x42,
        .style = {.cull = 1, .shade = 2, .stage = {.color = 1, .alpha = 1},
                  .z = 1, .write_z = 1, .compare_z = 8}};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned j = 0; j < 4; ++j) t.view[5*j] = t.projection[5*j] = 0x3f800000;
    const float world[] = {1,0,0x1p-13f,0, 1,0,1,0, 0,1,0,0, -4096,0,-4095.5f,1};
    memcpy(t.world, world, sizeof world);
    static const int offset[] = {-8, 2337, 4314, 83533, 88893};
    enum { rows = sizeof offset / sizeof *offset };
    const float qz = 1.f + 0x1p-13f;
    if (projection) {
        memcpy(t.world, t.view, sizeof t.world);
        memcpy(&t.projection[10], &qz, sizeof qz);
        t.projection[11] = 0x3f800000;
        t.projection[14] = 0xbf800000;
        t.projection[15] = 0;
    }
    Vertex *v = (Vertex *)input;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned i = 0; i < N*N; ++i) {
        float shift = (i & 1) ? 0x1p-13f : -0x1p-13f;
        for (unsigned k = 0; k < 4; ++k) {
            float x = (16*(i%N) + 4 + 8*(k&1)) / 128.f - 1.f;
            float y = 1.f - (16*(i/N) + 4 + 8*(k>>1)) / 128.f;
            float z = 1.f + offset[(i/N) % rows] * 0x1p-16f;
            *v++ = projection ? (Vertex){(x + shift)*z, y*z, z, ~0u}
                              : (Vertex){x + shift, 4096, y, ~0u};
        }
        unsigned j = 4*i;
        *ix++ = j; *ix++ = j+1; *ix++ = j+2;
        *ix++ = j+2; *ix++ = j+1; *ix++ = j+3;
    }
    RS8View view = mesh_ramp_draw(&d, &q, &t, recovery);
    for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned i = y*view.stride + x;
        unsigned first = 4 + ((x/16) & 1);
        bool inside = x%16 >= first && x%16 < first+8 && y%16 >= 4 && y%16 < 12;
        double depth = .5 + (x/128. - 1.) / 8192.;
        if (projection) {
            double z = 1. + offset[(y/16) % rows] * 0x1p-16;
            depth = (qz*z - 1.) / z;
            inside = inside && depth >= 0.;
        }
        assert((view.xrgb[i] & 0xffffff) == (inside ? 0xffffff : 0));
        assert(view.depth[i] == (inside ? (unsigned)(depth*65535 + .5) : 0));
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// Approach every 8-bit fog transition from both sides. The camera
// distance determines fog while projection fits all tiles in [0,1].
static void mesh_exp_fog(bool pixel, bool recovery)
{
    enum { N = 32, STEP = 4, W = N*STEP };
    typedef struct { float x, y, z; unsigned diffuse; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = W, .height = W, .vertices = 0x100000,
        .bytes = 4*N*N*sizeof(Vertex), .indices = 0x110000, .index_stride = 6,
        .primitive = RS8_SINGLE, .count = 2*N*N, .stride = sizeof(Vertex), .fvf = 0x42,
        .style = {.cull = 1, .shade = 2, .stage = {.color = 1, .alpha = 1}, .fog = 1}};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000, .density = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    if (!pixel) t.projection[10] = 0x3e000000;
    for (unsigned mode = 1; mode <= 2; ++mode) {
        q.style.fog = pixel ? RS8_FOG_PIXEL | mode : 1;
        t.fog_mode = pixel ? 0 : mode;
        unsigned expected[N*N];
        Vertex *v = (Vertex *)input;
        uint16_t *ix = (uint16_t *)(input + 0x10000);
        for (unsigned i = 0; i < N*N; ++i) {
            double x = -log(((i % 255) + .5) / 255.);
            float z = (float)(mode == 1 ? x : sqrt(x));
            if (i / 255 == 1) z = nextafterf(z, 0.f);
            if (i / 255 == 2) z = nextafterf(z, 8.f);
            if (i / 255 >= 3) z = (i % 255) * (1.f/32);
            if (pixel && z >= 1.f) z = (i % 255) / 255.f;
            float arg = mode == 1 ? z : z*z;
            float fog = (float)exp(-(double)arg);
            expected[i] = (unsigned)(fog*255.f + .5f) * 0x010101u;
            for (unsigned k = 0; k < 4; ++k) {
                float px = (i%N + (k&1)) * (2.f/N) - 1.f;
                float py = 1.f - (i/N + (k>>1)) * (2.f/N);
                *v++ = (Vertex){px, py, z, ~0u};
            }
            unsigned j = 4*i;
            *ix++ = j; *ix++ = j+1; *ix++ = j+2;
            *ix++ = j+2; *ix++ = j+1; *ix++ = j+3;
        }
        RS8View view = mesh_ramp_draw(&d, &q, &t, recovery);
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
            unsigned p = y*view.stride + x;
            assert((view.xrgb[p] & 0xffffff) == expected[y/STEP*N + x/STEP]);
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// With Z disabled, a half-byte on the fog ramp still rounds up.
static void mesh_fog_ramp(bool recovery)
{
    enum { N = 32, STEP = 4, W = N*STEP };
    typedef struct { float x, y, z; unsigned diffuse, specular; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = W, .height = W, .vertices = 0x100000,
        .bytes = 4*N*N*sizeof(Vertex), .indices = 0x120000, .index_stride = 6,
        .primitive = RS8_SINGLE, .count = 2*N*N, .stride = sizeof(Vertex), .fvf = 0xc2,
        .style = {.cull = 1, .shade = 2, .stage = {.color = 1, .alpha = 1}, .fog = 1}};
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    for (unsigned axis = 0; axis < 2; ++axis) {
        Vertex *v = (Vertex *)input;
        uint16_t *ix = (uint16_t *)(input + 0x20000);
        for (unsigned i = 0; i < N*N; ++i) {
            for (unsigned k = 0; k < 4; ++k) {
                float px = (i%N + (k&1)) * (2.f/N) - 1.f;
                float py = 1.f - (i/N + (k>>1)) * (2.f/N);
                unsigned fog = (i % 255) + ((k >> axis) & 1);
                *v++ = (Vertex){px, py, .5f, ~0u, fog << 24};
            }
            unsigned j = 4*i;
            *ix++ = j; *ix++ = j+1; *ix++ = j+2;
            *ix++ = j+2; *ix++ = j+1; *ix++ = j+3;
        }
        RS8View view = mesh_ramp_draw(&d, &q, &t, recovery);
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
            unsigned p = y*view.stride + x;
            unsigned fog = (y/STEP*N + x/STEP) % 255 + ((axis ? y : x) % STEP >= STEP/2);
            assert((view.xrgb[p] & 0xffffff) == fog * 0x010101u);
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}


// The long edge crosses the sample at the midpoint of AB. B is on
// the subpixel grid and A is close to a rounding boundary. A single
// 1/256 px step can change coverage despite identical clip coordinates.
static void mesh_coverage_grid(bool replay)
{
#pragma clang fp contract(off)
    enum { N = 192, SPAN = 4*N };
    typedef struct { float x, y, w; uint32_t diffuse; } Vertex;
    static const int sizes[][3] = {
        {1024,0,0}, {800,0,0}, {640,0,0}, {639,47,0},
        {768,0,1}, {600,0,1}, {480,0,1}, {479,33,1}
    };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = 1024, .height = 768, .vertices = 0x100000, .bytes = 3*N*sizeof(Vertex),
        .indices = 0x110000, .index_stride = 6, .primitive = RS8_SINGLE, .count = N,
        .stride = sizeof(Vertex), .fvf = 0x42, .style = {.cull = 1, .shade = 2,
            .stage = {.color = 1, .alpha = 1}, .z = 1, .write_z = 1, .compare_z = 8}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    RS8Transform t = {0};
    for (unsigned j = 0; j < 4; ++j) t.world[5*j] = t.view[5*j] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = t.far_z = 0x3f800000;
    t.projection[10] = 0x3f000000;
    unsigned seed = 711, hits = 0;
    for (unsigned k = 0; k < sizeof sizes / sizeof *sizes; ++k) {
        int size = sizes[k][0], origin = sizes[k][1];
        bool y = sizes[k][2];
        float scale = size * .5f;
        t.width = y ? SPAN : size;
        t.height = y ? size : SPAN;
        t.x = y ? 0 : origin;
        t.y = y ? origin : 0;
        Vertex *v = (Vertex *)input;
        uint16_t *ix = (uint16_t *)(input + 0x10000);
        unsigned probe[N];
        bool expected[N];
        for (unsigned i = 0; i < N; ++i) {
            seed = seed*1664525u + 1013904223u;
            // Include the guard band. Reflect A around a visible integer
            // sample to place B. The third vertex is right of/below AB.
            int lo = (int)(seed % (size * 356)) - size * 50;
            int at = lo < 0 ? 0 : lo/256 >= size ? size-1 : lo/256;
            seed = seed*1664525u + 1013904223u;
            float w = i & 3 ? 1.f + (seed & 0x7fffff) * 0x1p-23f : 1.f;
            float a = ((lo + .5f) / (scale*256) - 1.f) * w;
            float b = (2*at - lo/256.f) / scale - 1.f;
            float c = (at + 8.f) / scale - 1.f;
            float p = (4*i + 1) / (SPAN*.5f) - 1.f, h = 2.f / SPAN;
            float along[] = {a, b, c}, across[] = {(p-h)*w, p+h, p};
            for (unsigned j = 0; j < 3; ++j) {
                v[3*i+j] = (Vertex){y ? across[j] : along[j], y ? -along[j] : -across[j],
                                    j ? 1.f : w, ~0u};
                ix[3*i+j] = 3*i + j;
            }
            float projected = fmaf(a * (1.f/w), scale, origin + scale);
            // A descending edge with the interior below it is a right
            // edge. Only left and horizontal top edges include equality.
            bool right = y && lo < at * 256;
            expected[i] = (int)roundf(projected * 256.f) <= lo + origin*256 - right;
            hits += expected[i];
            unsigned stride = target.view[0].stride;
            probe[i] = y ? (origin + at)*stride + 4*i+1 : (4*i+1)*stride + origin + at;
        }
        memset(target.view[0].xrgb, 0, q.height*target.view[0].stride*4);
        RS8View z = mesh_ramp_draw(&d, &q, &t, replay);
        for (unsigned i = 0; i < N; ++i)
            assert((z.xrgb[probe[i]] != 0) == expected[i]);
    }
    // Use the Y and W from model_viewport_tie on a synthetic top
    // edge. Even triangles snap A to 204 + 76/256 and B to 204 - 76/256.
    // Odd triangles move A down one step, excluding the centre at y=204.
    t.width = SPAN;
    t.height = 480;
    t.x = t.y = 0;
    Vertex *v = (Vertex *)input;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned i = 0; i < N; ++i) {
        float x = (4*i) / (SPAN*.5f) - 1.f;
        float w = i & 1 ? 1.f : 0x1.b7b1ep3f;
        float y = i & 1 ? (36.f - 77.f/256)/240 : 0x1.05a08ap1f;
        v[3*i] = (Vertex){x*w, y, w, ~0u};
        v[3*i+1] = (Vertex){x + 4.f/SPAN, (36.f + 76.f/256)/240, 1, ~0u};
        v[3*i+2] = (Vertex){x + 2.f/SPAN, 28.f/240, 1, ~0u};
        for (unsigned j = 0; j < 3; ++j) ix[3*i+j] = 3*i+j;
    }
    memset(target.view[0].xrgb, 0, q.height*target.view[0].stride*4);
    RS8View z = mesh_ramp_draw(&d, &q, &t, replay);
    for (unsigned i = 0; i < N; ++i) {
        unsigned p = 204*z.stride + 4*i+1;
        assert(!z.xrgb[p-z.stride] && z.xrgb[p+z.stride]);
        assert((z.xrgb[p] != 0) == !(i & 1));
    }
    assert(hits && hits < N * (sizeof sizes / sizeof *sizes));
    printf("RS-GPU subpixel edges: %s, %u hits, both axes OK\n", replay ? "recovery" : "Metal", hits);
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// In units of 1/256 pixel to the right of x=512, A and C start
// at 15/16 and 9/16. Snapping before clipping puts both at 1.
// At the upper guard y=-192 the two edges are at 5/8 and 9/20.
// They snap to 1 and 0 respectively, reversing the winding. The
// vertical left edge then includes (512,96) under the top-left rule.
static void mesh_cut_winding(bool replay)
{
    typedef struct { float x, y, w; uint32_t color; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB,
        .cards = 1, .size = sizeof q, .width = 1024, .height = 768, .vertices = 0x100000,
        .bytes = 6*sizeof(Vertex), .stride = sizeof(Vertex), .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 192, .fvf = 0x42,
        .style = {.z = 1, .write_z = 1, .compare_z = 8, .shade = 2, .cull = 1,
                  .stage = {.color = 1, .alpha = 1}}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    RS8Transform t = {.width = 1024, .height = 768, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[10] = 0x3f000000;
    Vertex *v = (Vertex *)input;
    uint16_t *index = (uint16_t *)(input + 0x10000);
    v[0] = (Vertex){15.f / (16*256*512), 2.25f, 1, ~0u};
    v[1] = (Vertex){0, 0, 1, ~0u};
    v[2] = (Vertex){9.f / (16*256*512), 1.875f, 1, ~0u};
    // Include an ordinary face with the opposite winding in the
    // same call. Its colour and depth must keep their primitive ID.
    v[3] = (Vertex){.0625f, .75f, 1, 0xff3366cc};
    v[4] = (Vertex){.1875f, .75f, 1, 0xff3366cc};
    v[5] = (Vertex){.125f,  .50f, 1, 0xff3366cc};
    unsigned at = 96 * target.view[0].stride + 512;
    unsigned other = 144 * target.view[0].stride + 576;
    uint16_t *end = index + 3 * (q.count - 1);
    for (unsigned reverse = 0; reverse < 2; ++reverse) {
        index[0] = reverse ? 2 : 0;
        index[1] = 1;
        index[2] = reverse ? 0 : 2;
        end[0] = reverse ? 3 : 5;
        end[1] = 4;
        end[2] = reverse ? 5 : 3;
        for (unsigned cull = 1; cull <= 3; ++cull) {
            q.style.cull = cull;
            target.view[0].xrgb[at] = 0;
            target.view[0].d24s8[at] = 0xffffff5a;
            target.view[0].xrgb[other] = 0;
            target.view[0].d24s8[other] = 0xffffff5a;
            RS8Stats before = rs8_stats;
            mesh_error = replay;
            assert(rs8_mesh_triangles(&d, &target, &t, NULL));
            rs8_flush();
            mesh_error = false;
            assert(rs8_stats.replays == before.replays + replay && rs8_stats.refused == before.refused);
            bool drawn = cull != (reverse ? 3u : 2u);
            assert((target.view[0].xrgb[at] & 0xffffff) == (drawn ? 0xffffffu : 0u));
            assert(target.view[0].d24s8[at] == (drawn ? 0x8000005au : 0xffffff5au));
            bool ordinary = cull != (reverse ? 2u : 3u);
            assert((target.view[0].xrgb[other] & 0xffffff) == (ordinary ? 0x3366ccu : 0u));
            assert(target.view[0].d24s8[other] == (ordinary ? 0x8000005au : 0xffffff5au));
        }
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// In screen pixels each AB edge goes through the indicated sample.
// Decide inclusion from its direction, without using the clipper or
// the rasterizer. Cut at the guard band, the near plane, or both.
static void mesh_cut_edge(bool replay, unsigned limit)
{
    extern bool rs8_metal_alpha_supported(void);
    extern void rs8_metal_cut_limit(unsigned);
    extern unsigned rs8_metal_cut_count(void);
    rs8_metal_cut_limit(limit);
    typedef struct { int x, y; float w; } Corner;
    static const struct { int x, y; bool near_z; Corner a, b, c; } cases[] = {
        {732, 260, false, {1789,1023,7.125f}, {581,151,7.75f}, {623,411,3.875f}},
        {732, 260, false, {647,57,10.75f}, {1582,2290,15.5f}, {935,175,12.5f}},
        {410, 647, true, {716,855,1.375f}, {104,439,13.625f}, {202,953,8.125f}},
        {410, 647, true, {90,544,12.125f}, {730,750,1.5625f}, {513,327,13.125f}},
        {297, 218, true, {1997,448,1.125f}, {-43,172,15.25f}, {251,558,16.375f}},
        {297, 218, true, {2061,862,1.75f}, {45,126,6.25f}, {389,-34,13.25f}},
        {332, 216, false, {-1729,-567,7}, {561,303,15}, {419,-13,15.25f}},
        {332, 216, false, {486,331,7.875f}, {-1208,-934,16.75f}, {217,370,4.5f}},
        {448, 118, true, {112,-110,1.1875f}, {784,346,9.75f}, {676,-218,7.125f}},
        {448, 118, true, {786,239,11.125f}, {110,-3,1.4375f}, {327,456,9.75f}},
        {703, 190, true, {957,206,16.625f}, {-1075,78,1.25f}, {687,444,12.5f}},
        {703, 190, true, {789,228,17.375f}, {273,0,1.1875f}, {741,104,15.875f}},
        // Each pair shares A and B and exchanges the side of C.
        // Exercise repeated X/Y/Z cuts, constant W, and equal W on
        // the edge alone. Every input position is exactly representable.
        {705, 252, true, {-1095,1674,1.875f}, {1605,-459,13.6875f}, {468,-48,12.0625f}},
        {705, 252, true, {-1095,1674,1.875f}, {1605,-459,13.6875f}, {942,552,12.0625f}},
        {721, 273, false, {343,-111,17.125f}, {1477,1041,17.125f}, {913,84,17.125f}},
        {721, 273, false, {343,-111,17.125f}, {1477,1041,17.125f}, {529,462,17.125f}},
        {214, 534, true, {-422,270,1.0625f}, {373,600,4.0625f}, {280,375,6.4375f}},
        {214, 534, true, {-422,270,1.0625f}, {373,600,4.0625f}, {148,693,6.4375f}},
        {410, 186, false, {-1795,-1683,11.3125f}, {1670,1254,11.3125f}, {677,-129,4.625f}},
        {410, 186, false, {-1795,-1683,11.3125f}, {1670,1254,11.3125f}, {143,501,4.625f}},
        {297, 510, true, {1062,390,1.125f}, {-9,558,8}, {321,663,10.625f}},
        {297, 510, true, {1062,390,1.125f}, {-9,558,8}, {273,357,10.625f}},
        {805, 201, false, {976,-294,8.875f}, {634,696,4.25f}, {970,258,8.4375f}},
        {805, 201, false, {976,-294,8.875f}, {634,696,4.25f}, {640,144,8.4375f}},
        // Opposite guards can cut the same edge. A negative W
        // puts the projected A on the other side of the eye.
        {236, 291, false, {212,3423,7.25f}, {248,-1275,7.25f}, {-547,285,8.0625f}},
        {236, 291, false, {212,3423,7.25f}, {248,-1275,7.25f}, {1019,297,8.0625f}},
        {649, 195, false, {355,735,-1.375f}, {502,465,46}, {379,48,10.1875f}},
        {649, 195, false, {355,735,-1.375f}, {502,465,46}, {919,342,10.1875f}},
        {201, 552, false, {-141,702,-1.125f}, {30,627,45.5f}, {126,381,6}},
        {201, 552, false, {-141,702,-1.125f}, {30,627,45.5f}, {276,723,6}},
        {212, 552, false, {6152,534,6.9375f}, {-778,555,6.9375f}, {215,1542,6.9375f}},
        {212, 552, false, {6152,534,6.9375f}, {-778,555,6.9375f}, {209,-438,6.9375f}},
    };
    typedef struct { float x, y, w; uint32_t color; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB,
        .cards = 1, .size = sizeof q, .width = 1024, .height = 768, .vertices = 0x100000,
        .bytes = 3*sizeof(Vertex), .stride = sizeof(Vertex), .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 192, .fvf = 0x42,
        .style = {.z = 1, .write_z = 1, .compare_z = 8, .shade = 2, .cull = 1,
                  .stage = {.color = 1, .alpha = 1}}};
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    RS8Transform t = {.width = 1024, .height = 768, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[10] = 0x3f000000;
    Vertex *v = (Vertex *)input;
    uint16_t *index = (uint16_t *)(input + 0x10000);
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        int x = cases[i].x, y = cases[i].y;
        Corner a = cases[i].a, b = cases[i].b, c = cases[i].c;
        int dx = b.x - a.x, dy = b.y - a.y, area = dx*(c.y-a.y) - dy*(c.x-a.x);
        assert(area && dy && dx*(y-a.y) == dy*(x-a.x));
        bool left = (area > 0) == (dy < 0);
        t.projection[14] = cases[i].near_z ? 0xbf800000 : 0; // Z = W/2 - 1 or W/2
        Corner p[] = {a, b, c};
        for (unsigned j = 0; j < 3; ++j)
            v[j] = (Vertex){(p[j].x-512)/512.f*p[j].w, (384-p[j].y)/384.f*p[j].w, p[j].w, ~0u};
        target.scissor = (RS8Rect){x-1, y-1, x+2, y+2};
        unsigned at = y*target.view[0].stride + x;
        for (unsigned reverse = 0; reverse < 2; ++reverse) {
            // Exercise both the first and the last group of faces.
            uint16_t *face = index + (i & 1 ? 3 * (q.count - 1) : 0);
            face[0] = reverse;
            face[1] = 1-reverse;
            face[2] = 2;
            target.view[0].xrgb[at] = 0;
            target.view[0].d24s8[at] = 0xffffff5a;
            RS8Stats before = rs8_stats;
            mesh_error = replay;
            assert(rs8_mesh_triangles(&d, &target, &t, NULL));
            rs8_flush();
            mesh_error = false;
            assert(rs8_stats.replays == before.replays + replay && rs8_stats.refused == before.refused);
            if (rs8_metal_alpha_supported()) {
                unsigned corners = rs8_metal_cut_count();
                if (limit) assert(corners >= 3 && corners <= 10);
                else assert(!corners);
            }
            face[0] = face[1] = face[2] = 0;
            unsigned rgb = target.view[0].xrgb[at] & 0xffffff;
            if (rgb != (left ? 0xffffffu : 0u))
                fprintf(stderr, "Cut edge %u winding %u replay %u at %d,%d RGB %06x left %u\n",
                        i, reverse, replay, x, y, rgb, left);
            assert(rgb == (left ? 0xffffffu : 0u));
            assert((target.view[0].d24s8[at] != 0xffffff5a) == left);
        }
    }
    // All three clip X values are equal, or only the two on AB.
    // B projects to (50,256). At y=-128, preserving X puts the
    // intersection at 88 + 0.49609375/256. Weighting X puts it at
    // 88 + 0.50390625/256. The midpoint (69,64) belongs to the
    // left edge only in the first case. Repeat with X/Y transposed.
    t.width = t.height = 512;
    t.projection[14] = 0;
    index[0] = 0;
    index[1] = 1;
    index[2] = 2;
    for (unsigned axis = 0; axis < 2; ++axis) {
        unsigned x = axis ? 64 : 69, y = axis ? 69 : 64;
        target.scissor = (RS8Rect){x-1, y-1, x+2, y+2};
        unsigned at = y*target.view[0].stride + x;
        for (unsigned vary = 0; vary < 2; ++vary) {
            float a = -206.f/256.f, b = 0x1.04327ep+3f;
            v[0] = (Vertex){a,b,2,~0u};
            v[1] = (Vertex){a,0,1,~0u};
            v[2] = (Vertex){a + .5f*vary,0,4,~0u};
            if (axis) for (unsigned j = 0; j < 3; ++j)
                v[j] = (Vertex){-v[j].y,-v[j].x,v[j].w,~0u};
            target.view[0].xrgb[at] = 0;
            target.view[0].d24s8[at] = 0xffffff5a;
            RS8Stats before = rs8_stats;
            mesh_error = replay;
            assert(rs8_mesh_triangles(&d, &target, &t, NULL));
            rs8_flush();
            mesh_error = false;
            assert(rs8_stats.replays == before.replays + replay && rs8_stats.refused == before.refused);
            assert((target.view[0].xrgb[at] & 0xffffff) == (vary ? 0u : 0xffffffu));
            assert(target.view[0].d24s8[at] == (vary ? 0xffffff5au : 0x8000005au));
        }
    }
    rs8_metal_cut_limit(~0u);
    free(d.gpu);
    free(d.pixels);
    free(input);
}

// One vertex behind the eye projects onto x = -3. The others project
// onto x = -1. After clipping they cover the viewport. At pixel x the
// screen-linear color is B + (B-A)*x/W, which may lie outside [0,1].
// The perspective-correct interpolation instead uses the homogeneous
// edge parameter x/(W+2*x). Fog remains linear on the screen.
static unsigned eye_color(unsigned a, unsigned b, unsigned x, bool perspective)
{
    double value = b + ((double)b-a) * (perspective ? -(double)x/(64+2*x) : x/64.);
    return (unsigned)floor(fmax(0., fmin(255., value))+.5);
}

static void mesh_eye_plane(unsigned mode, unsigned side, unsigned path)
{
    enum { W = 64, H = 32, COUNT = 192 };
    typedef struct { float x, y, w; uint32_t diffuse, secondary; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width = W, .height = H, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[14] = 0x3e800000; // (x,y,w,1) -> (x,y,.25,w)
    bool perspective = mode & 4, fog = mode & 2, specular = mode & 1;
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = W, .height = H, .preserve_winding = side >> 1,
        .vertices = 0x100000, .bytes = 3*sizeof(Vertex), .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = COUNT, .stride = sizeof(Vertex), .fvf = 0xc2,
        .style = {.cull = 1, .shade = perspective ? RS8_SHADE_PERSPECTIVE : 2,
                  .specular = specular, .fog = fog, .stage = {.color = 1, .alpha = 1}}};
    Vertex *p = (Vertex *)input;
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t c = i ? 0xc06068 : 0x00e028;
        uint32_t f = i ? 64 : 192;
        p[i] = (Vertex){i ? -1 : 3, i ? (i == 1 ? 1 : -1) : 0, i ? 1 : -1,
            0xff000000 | (specular ? 0 : fog ? 0xffffff : c),
            (f << 24) | (specular ? (fog ? 0xffffff : c) : 0)};
    }
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    ix[1] = 1 + (side & 1);
    ix[2] = 2 - (side & 1);
    RS8View v;
    if (path < 2) {
        v = mesh_ramp_draw(&d, &q, &t, path == 1);
    } else if (path == 2) {
        RS8Target target;
        assert(rs8_target(&target, NULL, 1, &d, &q));
        RS8PSBatch batch = {0};
        batch.position = rs8_model_vertices(&d, &q, &t, NULL, NULL, &batch.colors);
        assert(batch.position && q.count && batch.colors.used == q.count);
        batch.visible = q.count;
        target.counting = side & 2;
        rs8_submit_expanded(&target, &q, NULL, &batch);
        rs8_flush();
        if (target.counting) assert(target.samples == W*H);
        free(batch.colors.data);
        free(batch.position);
        v = target.view[0];
    } else {
        // MOV r0, v0 or v1. Keep clipped, extrapolated colors through
        // reversed winding and a failed submission after the draw dies.
        q.op = RS8_PS_DRAW;
        q.style.specular = 0;
        RS8PSCode mov = {.size = 3, .code = {1, 0x800f0000, 0x90e40000u + specular}};
        RS8PSState ps = {0};
        assert(rs8_ps_decode(&ps.program, &mov));
        RS8PSDraw call = {0};
        call.vertex.triple.env.dual.model.tl = t;
        RS8Target target;
        assert(rs8_target(&target, NULL, 1, &d, &q));
        RS8PSBatch batch = {.budget = RS8_AREA_LIMIT};
        assert(rs8_ps_geometry(&d, &q, &call, &ps, &batch, NULL));
        assert(batch.visible && batch.colors.used == batch.visible);
        unsigned before = submissions;
        rs8_submit_expanded(&target, &q, &ps, &batch);
        assert(rs8_pending() && submissions == before && rs8_queue.region.faces == batch.visible);
        memset(batch.colors.data, 0x5a, batch.colors.used * sizeof *batch.colors.data);
        free(batch.colors.data);
        free(batch.face);
        free(batch.position);
        fail = path == 4;
        failed = false;
        rs8_flush();
        assert(submissions == before + 1 && failed == fail);
        fail = false;
        v = target.view[0];
    }
    unsigned errors = 0;
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned want = fog ? 0x010101 * eye_color(192,64,x,false) :
            (eye_color(0,192,x,perspective) << 16) | (eye_color(224,96,x,perspective) << 8) |
            eye_color(40,104,x,perspective);
        unsigned got = v.xrgb[y*v.stride+x] & 0xffffff;
        if (got != want && !errors++)
            fprintf(stderr, "eye (%u,%u) mode=%u side=%u path=%u: expected %06x, got %06x\n",
                    x, y, mode, side, path, want, got);
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
    assert(!errors);
}

// Each strip is twice as wide as the viewport. Its endpoints have
// different W, so clipping in homogeneous coordinates divides the
// edge at t=1/4, but the framebuffer boundary is at the midpoint.
// The two halves should tile one exact 128-step colour or fog ramp.
static void mesh_clipped_ramp(bool second_half, bool vertical, unsigned fog, bool recovery, bool flat)
{
    enum { W = 64, N = 128, NV = 2*(N+1) };
    typedef struct { float x, y, w; uint32_t diffuse, secondary; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width = vertical ? N : W, .height = vertical ? W : N, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[14] = 0x3f000000; // (x,y,w,1) -> (x,y,0.5,w)
    if (fog & RS8_FOG_PIXEL) {
        // Keep an incompatible vertex mode active to check precedence.
        t.fog_mode = 2;
        t.fog_start = 0x3f800000;
        t.fog_end = 0x40480000; // 3.125
        t.density = 0x3e800000; // .25
    }
    if (fog == RS8_FOG_FACTOR) {
        // At W=1 and 3 the endpoint factors are 1.5 and -0.5.
        // Saturation before either clipping or interpolation is visible.
        t.fog_mode = 3;
        t.fog_start = 0x3fc00000;
        t.fog_end = 0x40200000;
    }
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = t.width, .height = t.height,
        .vertices = 0x100000, .bytes = NV*sizeof(Vertex), .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 2*N, .stride = sizeof(Vertex), .fvf = 0xc2,
        .style = {.cull = 1, .shade = flat ? 1 : 2, .fog = fog, .specular = flat,
                  .stage = {.color = 1, .alpha = 1}}};
    Vertex *p = (Vertex *)input;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned n = 0; n <= N; ++n) {
        float across = 2.f*n/N - 1.f;
        for (unsigned i = 0; i != 2; ++i) {
            float w = 1 + 2*i;
            float along = 4.f*i - (second_half ? 3 : 1);
            unsigned color = fog ? 0xffffffff : i ? 0xff807f40 : 0xff00ff40;
            unsigned second = i << 31;
            if (flat) {
                color = i ? 0xff00ff00 : 0xffff0000;
                second |= i ? 0x00ff00 : 0x0000ff;
            }
            if (fog == RS8_FOG_FACTOR) {
                color = flat ? (i ? 0xff008000 : 0xff800000) : 0xff808080;
                second = flat && !i ? 0x000080 : 0x40000000;
            }
            *p++ = (Vertex){(vertical ? across : along)*w, -(vertical ? along : across)*w, w,
                            color, second};
        }
        if (n == N) break;
        unsigned j = 2*n;
        *ix++ = j; *ix++ = j+1; *ix++ = j+2;
        *ix++ = j+2; *ix++ = j+1; *ix++ = j+3;
    }
    RS8View view = mesh_ramp_draw(&d, &q, &t, recovery);
    unsigned errors = 0;
    for (unsigned y = 0; y < t.height; ++y) for (unsigned x = 0; x < t.width; ++x) {
        unsigned k = (vertical ? y : x) + (second_half ? W : 0);
        unsigned want = fog ? 0x010101*k : (k << 16) | ((255-k) << 8) | 64;
        if (flat) want = fog ? 0x010001*k : 0xff00ff;
        if (fog == RS8_FOG_FACTOR) {
            unsigned level = k <= 32 ? 128 : k >= 96 ? 0 : 192 - 2*k;
            want = (flat ? 0x010001 : 0x010101) * level;
        }
        if (fog & RS8_FOG_PIXEL) {
            // RHW is 1 at k=0 and 1/3 at k=128. Check both halves
            // including the edges made by clipping to the viewport.
            double rw = 1-k/192., f = rs8_eye_fog(fog) ? (3.125-1/rw)/2.125 : exp(-.125*rw);
            want = (flat ? 0x010001 : 0x010101) * (unsigned)(f*255+.5);
        }
        unsigned got = view.xrgb[y*view.stride+x] & 0xffffff;
        if (got == want) continue;
        if (errors == 0)
            fprintf(stderr, "clipped ramp (%u,%u) half=%d vertical=%d fog=%d recovery=%d flat=%d: expected %06x, got %06x\n",
                    x, y, second_half, vertical, fog, recovery, flat, want, got);
        ++errors;
    }
    if (errors) fprintf(stderr, "%u of %u clipped ramp pixels disagree\n", errors, W*N);
    assert(!errors);
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// One quad per tile. The destination starts at alpha 64. Drawing
// (255,128,0,128) with DESTALPHA/ZERO yields (64,32,0,32).
static void mesh_target_alpha(void)
{
    enum { N = 16, W = 8*N, P = N+1 };
    typedef struct { float x, y, z; uint32_t color; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width=W, .height=W, .far_z=0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[i*5] = t.view[i*5] = t.projection[i*5] = 0x3f800000;
    RS8Packet q = {.op=RS8_MODEL, .version=RS8_VERSION_XRGB, .size=sizeof q, .cards=1, .width=W, .height=W,
                   .vertices=0x100000, .bytes=P*P*sizeof(Vertex), .indices=0x110000, .index_stride=6,
                   .primitive=RS8_SINGLE, .count=2*N*N, .stride=sizeof(Vertex), .fvf=0x42,
                   .style={.cull=1, .source=7, .destination=1, .stage={.color=1, .alpha=1}}};
    // RGBA uses destination alpha as the color weight. Override only
    // the alpha equation and then protect alpha again on odd passes.
    static const struct { unsigned op, src, dst, result; } alpha[] = {
        {0,0,0,32}, {1,2,2,192}, {2,2,2,64}, {3,1,2,64}, {4,1,1,64}, {5,1,1,128}
    };
    for (unsigned k = 0; k < 12 * (sizeof alpha/sizeof *alpha); ++k) {
        bool mask = k & 1, replay = k & 2;
        compute_only = k % 12 >= 8;
        q.style.shade = k % 12 >= 4 ? 1 : 2;
        unsigned n = k / 12;
        q.style.blend = RS8_DEST_ALPHA | 1 | (mask ? RS8_KEEP_ALPHA | 8 : 0) |
                        rs8_alpha_channels(alpha[n].op, alpha[n].src, alpha[n].dst);
        uint16_t *ix = (uint16_t *)(input+0x10000);
        for (unsigned y = 0; y < P; ++y) for (unsigned x = 0; x < P; ++x) {
            unsigned i = y*P+x;
            ((Vertex *)input)[i] = (Vertex){2.f*x/N-1, 1-2.f*y/N, .5f, 0x80ff8000};
            if (x == N || y == N) continue;
            *ix++ = i; *ix++ = i+1; *ix++ = i+P;
            *ix++ = i+P; *ix++ = i+1; *ix++ = i+P+1;
        }
        uint32_t *p = (uint32_t *)d.gpu + ND2_GPU_WORDS;
        for (unsigned i = 0; i < W*ND2_GPU_PITCH; ++i) p[i] = 0x40204080;
        RS8View v = mesh_ramp_draw(&d, &q, &t, replay);
        for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x)
            assert(v.xrgb[y*v.stride+x] == (mask ? 0x40202000 : (alpha[n].result << 24) | 0x402000));
    }
    compute_only = false;
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// Projected and indexed draws must agree on which side owns a shared
// edge. Move it by fractions of a pixel, including half-way ties around
// an integer centre. Each band has a distinct constant colour. With a
// 480 pixel viewport, compute offsets relative to the centre so adding
// 1 to NDC before scaling would place five edges on the wrong side.
// A vertex shader passes through XYZ and color, replacing W with the
// measured clip distance. Keep the same PS on the indexed and expanded
// paths so either one can be replayed after the source is overwritten.
static RS8View mesh_band_shader(ND2 *d, RS8Packet *q, const RS8Transform *t, float w,
                                 bool projected, bool recovery)
{
    uint8_t *input = d->context;
    RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
    *vs = (RS8VSCode){.input = {3, (12 << 8) | 5}, .size = 9, .code = {
        1, 0xc0070000, 0x90e40000, 1, 0xc0080000, 0xa0ff0000, 1, 0xd00f0000, 0x90e40001}};
    *(RS8Vec *)(input + 0xf1000) = (RS8Vec)w;
    RS8PSCode mov = {.size = 3, .code = {1, 0x800f0000, 0x90e40000}};
    RS8PSState ps = {0};
    assert(rs8_ps_decode(&ps.program, &mov));
    RS8PSDraw call = {0};
    call.vertex.triple.env.dual.model.tl = *t;
    call.vertex.binding = (RS8VSBinding){.program=0x1f0000, .constants=0x1f1000, .layers=1};
    q->op = RS8_PS_DRAW;
    q->style.shade = 2;
    RS8Target target;
    RS8Stats before = rs8_stats;
    assert(rs8_target(&target, NULL, 1, d, q));
    if (projected) {
        RS8PSBatch batch = {.budget=RS8_AREA_LIMIT};
        assert(rs8_ps_geometry(d, q, &call, &ps, &batch, NULL));
        assert(batch.visible == q->count && rs8_ps_enqueue(&target, &ps, &batch));
        free(batch.position);
        free(batch.face);
        fail = recovery;
    } else {
        mesh_error = recovery;
        assert(rs8_mesh_program(d, &target, t, &call.vertex.binding, &ps));
    }
    memset(input, 0xcc, MESH8_DATA);
    rs8_flush();
    fail = mesh_error = false;
    assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + recovery);
    assert(rs8_stats.metal == before.metal + (recovery ? 0 : q->count));
    return target.view[0];
}

enum BandTransform { BAND_UNIT, BAND_MATRIX, BAND_SHADER, BAND_SCALED, BAND_SCALED_DEPTH };
static void mesh_band_edges(bool vertical, bool projected, bool recovery, bool centred,
                            enum BandTransform transform)
{
    typedef struct { float x, y, z; uint32_t color; } Vertex;
    const unsigned N = centred ? 120 : 128, W = 4*N, H = 128;
    // Measured clip.w and RHW. At W=480, scaling before the divide
    // changes the owner at 14 horizontal and 3 vertical boundaries.
    bool perspective = transform != BAND_UNIT;
    float clip_w = perspective ? 0x1.620886p+3f : 1.f;
    double reciprocal = perspective ? 0x1.72399ep-4 : 1.;
    bool previous[128];
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width = vertical ? H : W, .height = vertical ? W : H, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i)
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = t.width, .height = t.height,
        .vertices = 0x100000, .bytes = 4*N*sizeof(Vertex), .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 2*N, .stride = sizeof(Vertex), .fvf = 0x42,
        .style = {.cull = 1, .shade = projected ? 1 : 2, .stage = {.color = 1, .alpha = 1}}};
    Vertex *v = (Vertex *)input;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    bool scaled = transform == BAND_SCALED || transform == BAND_SCALED_DEPTH;
    if (scaled) q.viewport_order = RS8_SCALE_MATRIX;
    if (transform == BAND_SCALED_DEPTH) {
        q.style.z = q.style.write_z = 1;
        q.style.compare_z = 8;
    }
    memcpy(t.projection + 15, &clip_w, sizeof clip_w);
    for (unsigned i = 0; i < N; ++i) {
        for (unsigned k = 0; k < 4; ++k) {
            unsigned j = i + (k & 1);
            int shift = j && j < N ? (int)(j % 7) - 3 : 0;
            float half_step = rs8_four_bit_grid ? 1.f / 32.f : 1.f / 512.f;
            float u = (4*j + shift*half_step)*(2.f/W) - 1, a = (k & 2) ? 1 : -1;
            if (centred)
                u = (4*j - W*.5f + (j >= 30 && j < N)*half_step) / (W*.5f);
            u *= clip_w;
            a *= clip_w;
            if (!k) {
                // The draw helper poisons the source buffer. Evaluate
                // the boundary from the original float before submission.
                previous[i] = centred ? i >= 30 : i % 7 >= 4;
                if (rs8_legacy_profile && rs8_four_bit_grid) {
                    // Integer centres are even on the 1/16-pixel grid.
                    double span = (float)((double)clip_w + (vertical ? -(double)u : (double)u));
                    double first = (float)(span * reciprocal);
                    double offset = (float)(first * (.5 * W));
                    if (scaled) {
                        // Multiply each coefficient, including the
                        // translation, before transforming the input.
                        double linear = (float)((vertical ? -u : u) * (.5 * W));
                        double bias = (float)(clip_w * (.5 * W));
                        offset = (float)((float)(linear + bias) * reciprocal);
                    }
                    float edge = vertical ? (float)(W - offset) : (float)(offset + 1.e-6f);
                    previous[i] = edge > 4*i + 1./32.;
                }
            }
            *v++ = (Vertex){vertical ? a : u, vertical ? -u : -a, .25f, 0xff000000 | (i+1)*0x010101};
        }
        unsigned j = 4*i;
        *ix++ = j; *ix++ = j+1; *ix++ = j+2;
        *ix++ = j+2; *ix++ = j+1; *ix++ = j+3;
    }
    RS8View view = transform == BAND_SHADER ? mesh_band_shader(&d, &q, &t, clip_w, projected, recovery)
                                             : mesh_ramp_draw(&d, &q, &t, recovery);
    unsigned errors = 0;
    for (unsigned y = 0; y < t.height; ++y) for (unsigned x = 0; x < t.width; ++x) {
        unsigned k = vertical ? y : x, band = k / 4;
        if (k % 4 == 0 && previous[band]) --band;
        unsigned got = view.xrgb[y*view.stride+x] & 0xffffff;
        if (got == (band+1)*0x010101) continue;
        if (!errors) fprintf(stderr, "band %u at (%u,%u) projected=%d recovery=%d: got %06x\n",
                             band, x, y, projected, recovery, got);
        ++errors;
    }
    assert(!errors);
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// The shared edge runs from (63.5,-64) to (64.5,129) on the
// legacy grid. It crosses column 64 at row 32.5. Move only the
// outer endpoint within its subpixel. Clipping an unsnapped endpoint
// at -32 would move the crossing by more than two rows.
static void mesh_guard_grid(bool swap, bool reflect, bool projected, bool replay)
{
    enum { W = 128 };
    typedef struct { float x, y, w; uint32_t color; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width = W, .height = W, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[10] = 0x3f000000;
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = W, .height = W,
        .vertices = 0x100000, .bytes = 8*sizeof(Vertex), .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 192, .stride = sizeof(Vertex), .fvf = 0x42,
        .style = {.cull = 1, .shade = projected ? 1 : 2, .stage = {.color = 1, .alpha = 1}}};
    Vertex *v = (Vertex *)input;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned half = 0; half < 2; ++half) {
        for (unsigned i = 0; i < 4; ++i) {
            float edge = i & 2 ? 64.5f : 63.5f + (reflect ? -3.f : 3.f) / 128.f;
            float x = half + (i & 1) == 1 ? edge : half * W;
            float y = i & 2 ? 129 : -64;
            if (reflect) y = W - y;
            float w = i & 2 ? 2 : 1;
            v[4*half+i] = (Vertex){((swap ? y : x) - 64) * (w/64),
                                   (64 - (swap ? x : y)) * (w/64), w,
                                   half ? 0xff3366cc : 0xffff9900};
        }
        static const unsigned order[6] = {0, 1, 2, 2, 1, 3};
        for (unsigned i = 0; i < 6; ++i) *ix++ = 4*half + order[i];
    }
    RS8View view = mesh_ramp_draw(&d, &q, &t, replay);
    for (unsigned y = 0; y < W; ++y) for (unsigned x = 0; x < W; ++x) {
        unsigned col = swap ? y : x, row = swap ? x : y;
        if (reflect) row = W - row;
        bool left = col < 64 || (col == 64 && row >= 33);
        assert((view.xrgb[y*view.stride + x] & 0xffffff) == (left ? 0xff9900 : 0x3366cc));
    }
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// At 1/256 the larger offsets land on the grid. At 1/16 even those
// snap away. For all offsets which snap away interpolate the original
// depth and texture attributes between the integer band edges.
// Compute reference values independently in double precision.
static void mesh_subpixel_ramp(bool vertical, bool recovery, bool texture, bool fine, bool projected)
{
    enum { W = 128, H = 64, NX = W/8, NY = H/8, NV = (NX+1)*(NY+1) };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width = vertical ? H : W, .height = vertical ? W : H, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i)
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = t.width, .height = t.height,
        .vertices = 0x100000, .bytes = NV*12, .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 2*NX*NY, .stride = 12, .fvf = 2,
        .style = {.cull = 1, .shade = projected ? 1 : 2, .z = 1, .compare_z = 8, .write_z = 1,
                  .stage = {.color = 1, .alpha = 1}}};
    if (texture) {
        t.projection[10] = t.projection[15] = 0;
        t.projection[11] = 0x3f800000;
        t.projection[14] = 0x3f000000;
        q.fvf = 0x102;
        q.stride = 20;
        q.bytes = NV*q.stride;
        q.style.stage = (RS8Stage){.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                                    .u = 1, .v = 1, .min = 1, .mag = 1, .mip = 1};
        q.image = (RS8Image){.width = 256, .height = 1, .levels = 1, .format = RS8_8888,
                             .offset = {XPDM_HEAP}, .pitch = {1024}};
        for (unsigned i = 0; i < 256; ++i) d.pixels[XPDM_HEAP/4+i] = 0xff000000 | i*0x010101;
    }
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned y = 0; y <= NY; ++y) for (unsigned x = 0; x <= NX; ++x) {
        unsigned i = y*(NX+1) + x, j = i + NX + 1;
        float shift = x == 0 || x == NX ? 0 : (x & 1 ? 3.f : -3.f) / (fine ? 2048.f : 128.f);
        float u = 8*x + shift, a = 2*u/W-1, b = 2.f*y/NY-1;
        float w = texture ? W/(W+u) : 1.f;
        float v[] = {(vertical ? b : a)*w, -(vertical ? a : b)*w,
                     texture ? w : .125f + u/512.f, (16*u + (fine ? 1.f/128 : 1.f/64))*w/256, .5f};
        memcpy(input + q.stride*i, v, q.stride);
        if (x == NX || y == NY) continue;
        *ix++ = i; *ix++ = i+1; *ix++ = j;
        *ix++ = j; *ix++ = i+1; *ix++ = j+1;
    }
    RS8View view = mesh_ramp_draw(&d, &q, &t, recovery);
    unsigned errors = 0;
    for (unsigned y = 0; y < t.height; ++y) for (unsigned x = 0; x < t.width; ++x) {
        unsigned u = vertical ? y : x;
        double coord = u;
        if (fine || rs8_four_bit_grid) {
            unsigned i = u / 8;
            int lo = !i ? 0 : (i & 1) ? 3 : -3;
            int hi = i+1 == NX ? 0 : (i & 1) ? -3 : 3;
            coord += (lo*(8 - (int)(u%8)) + hi*(int)(u%8)) / (fine ? 16384. : 1024.);
        }
        unsigned texel = (unsigned)((2048*coord + (fine ? 1 : 2))/(W + coord)) % 256;
        unsigned want = texture ? 0x010101*texel : (unsigned)((.125 + coord/512.) * 65535 + .5);
        unsigned got = texture ? view.xrgb[y*view.stride+x] & 0xffffff : view.depth[y*view.stride+x];
        if (got == want) continue;
        if (!errors) fprintf(stderr, "%s ramp (%u,%u) vertical=%d recovery=%d: expected %u, got %u\n",
                             texture ? "texture" : "depth", x, y, vertical, recovery, want, got);
        ++errors;
    }
    if (errors) fprintf(stderr, "%u of %u subpixel ramp pixels disagree\n", errors, W*H);
    assert(!errors);
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// Odd-sized cells make the reciprocal of the area inexact. All three
// vertices of a cell still have identical Z. Even at a D16 half step
// no sample may move in front of or behind the rest of the plane.
static void mesh_constant_depth(bool packed, bool projected, bool recovery)
{
    typedef struct { float x, y, z; uint32_t color; } Vertex;
    enum { COLS = 16, ROWS = 8, W = 29, H = 27, N = COLS * ROWS };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width = COLS*W, .height = ROWS*H, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i)
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    RS8Packet q = {.op = RS8_MODEL | (packed ? RS8_D24S8 : 0), .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = t.width, .height = t.height,
        .vertices = 0x100000, .bytes = 4*N*sizeof(Vertex), .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 2*N, .stride = sizeof(Vertex), .fvf = 0x42,
        .style = {.cull = 1, .shade = projected ? 1 : 2, .stage = {.color = 1, .alpha = 1},
                  .z = 1, .write_z = 1, .compare_z = 8}};
    Vertex *v = (Vertex *)input;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned i = 0; i < N; ++i) {
        unsigned col = i % COLS, row = i / COLS;
        for (unsigned k = 0; k < 4; ++k) {
            float x = (col + (k & 1)) * (2.f/COLS) - 1.f, y = 1.f - (row + (k >> 1)) * (2.f/ROWS);
            *v++ = (Vertex){x, y, (row + 1.f)/ROWS, 0xffffffff};
        }
        unsigned j = 4*i;
        *ix++ = j; *ix++ = j+1; *ix++ = j+2;
        *ix++ = j+2; *ix++ = j+1; *ix++ = j+3;
    }
    RS8View view = mesh_ramp_draw(&d, &q, &t, recovery);
    unsigned errors = 0;
    for (unsigned y = 0; y < t.height; ++y) {
        unsigned z = (unsigned)((y/H+1) * (packed ? 16777215. : 65535.) / ROWS + .5);
        for (unsigned x = 0; x < t.width; ++x) {
            unsigned i = y*view.stride + x;
            assert(view.xrgb[i] == 0xffffff);
            errors += packed ? view.d24s8[i] != (z << 8) : view.depth[i] != z;
        }
    }
    if (errors) fprintf(stderr, "Constant Z: %u mismatches, packed=%u projected=%u replay=%u\n",
                        errors, packed, projected, recovery);
    assert(!errors);
    free(input);
    free(d.gpu);
    free(d.pixels);
}

// Exact endpoints in [0.5, 1) keep the last rounding visible. The
// slope varies across tiles, with samples on either side of a D16 tie.
static unsigned grid_depth(unsigned tile, unsigned x)
{
    unsigned start = 0xf00000 + (tile * 7201) % 0xc1000;
    unsigned rise = 0x18001 + tile * 97;
    return 16*start + rise*x;
}

// The endpoints fit exactly in float. Keep the interior samples in
// units of 2^-28 until the single rounding to a D16 code.
static unsigned grid_d16(unsigned tile, unsigned x)
{
    uint64_t value = grid_depth(tile, x);
    return (unsigned)((value * 65535 + (1u << 27)) >> 28);
}

static void mesh_depth_grid(bool overlay, bool recovery)
{
    typedef struct { float x, y, z; uint32_t color; } Vertex;
    enum { COLS = 16, ROWS = 8, N = COLS * ROWS, W = 16, H = 16 };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width = COLS*W, .height = ROWS*H, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i)
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    RS8Packet q = {.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = t.width, .height = t.height,
        .vertices = 0x100000, .bytes = 4*N*sizeof(Vertex), .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 2*N, .stride = sizeof(Vertex), .fvf = 0x42,
        .style = {.cull = 1, .shade = 2, .stage = {.color = 1, .alpha = 1},
                  .z = 1, .write_z = !overlay, .compare_z = 4, .blend = overlay, .source = 2, .destination = 2}};
    Vertex *v = (Vertex *)input;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    for (unsigned i = 0; i < N; ++i) {
        unsigned col = i % COLS, row = i / COLS;
        float dx = (col & 1 ? 1.f : -1.f) / 1024.f;
        for (unsigned k = 0; k < 4; ++k) {
            float x = ((col + (k & 1))*W + dx) * (2.f/t.width) - 1.f;
            float y = 1.f - (row + (k >> 1)) * (2.f/ROWS);
            *v++ = (Vertex){x, y, grid_depth(i, (k & 1)*W) * 0x1p-28f, 0xff101020};
        }
        unsigned j = 4*i;
        *ix++ = j; *ix++ = j+1; *ix++ = j+2;
        *ix++ = j+2; *ix++ = j+1; *ix++ = j+3;
    }
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    RS8View view = target.view[0];
    for (unsigned y = 0; y < t.height; ++y) for (unsigned x = 0; x < t.width; ++x) {
        unsigned i = y*view.stride + x, z = grid_d16((y/H)*COLS+x/W, x%W);
        view.xrgb[i] = 0x102030;
        view.depth[i] = overlay ? z - (y & 1) : 65535;
    }
    view = mesh_ramp_draw(&d, &q, &t, recovery);
    unsigned color = 0, depth = 0;
    for (unsigned y = 0; y < t.height; ++y) for (unsigned x = 0; x < t.width; ++x) {
        unsigned i = y*view.stride + x, z = grid_d16((y/H)*COLS+x/W, x%W);
        color += view.xrgb[i] != (overlay ? (y & 1 ? 0x102030 : 0x203050) : 0x101020);
        depth += view.depth[i] != (overlay ? z - (y & 1) : z);
    }
    if (color || depth) fprintf(stderr, "D16 grid: %u color, %u depth, overlay=%u replay=%u\n",
                                color, depth, overlay, recovery);
    assert(!color && !depth);
    free(input);
    free(d.gpu);
    free(d.pixels);
}

// W and the corrected RHW are a measured pair. The residual uses
// the uncorrected reciprocal instead. Use double precision for an
// independent reference product and interpolation between residuals.
static void mesh_legacy_depth(bool projected, bool recovery)
{
    enum { COLS = 16, ROWS = 8, N = COLS * ROWS, W = 16, H = 16 };
    const float w = 0x1.774954p+1f;
    const double rhw = 0x1.5d4232p-2;
    assert((float)(1. / w) != rhw);
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width = COLS*W, .height = ROWS*H, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i)
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    memcpy(t.projection + 15, &w, sizeof w);
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = t.width, .height = t.height,
        .vertices = 0x100000, .bytes = 4*N*12, .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = 2*N, .stride = 12, .fvf = 2,
        .style = {.cull = 1, .shade = projected ? 1 : 2, .stage = {.color = 1, .alpha = 1},
                  .z = 1, .write_z = 1, .compare_z = 8}};
    float *v = (float *)input;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    double end[N][2];
    for (unsigned i = 0; i < N; ++i) {
        for (unsigned k = 0; k < 4; ++k) {
            float z = w * (grid_depth(i, (k & 1)*W) * 0x1p-28f);
            *v++ = w * ((i % COLS + (k & 1)) * (2.f/COLS) - 1.f);
            *v++ = w * (1.f - (i / COLS + (k >> 1)) * (2.f/ROWS));
            *v++ = z;
            end[i][k & 1] = (float)(1. - (double)z * (float)(1. / w));
        }
        unsigned j = 4*i;
        *ix++ = j; *ix++ = j+1; *ix++ = j+2;
        *ix++ = j+2; *ix++ = j+1; *ix++ = j+3;
    }
    RS8View view = mesh_ramp_draw(&d, &q, &t, recovery);
    unsigned errors = 0;
    for (unsigned y = 0; y < t.height; ++y) for (unsigned x = 0; x < t.width; ++x) {
        const double *z = end[(y/H)*COLS+x/W];
        double depth = 1. - ((W-x%W)*z[0] + (x%W)*z[1]) / W;
        unsigned want = (unsigned)(depth * 16777215. + .5);
        errors += view.d24s8[y*view.stride+x] != (want << 8);
    }
    if (errors) fprintf(stderr, "Legacy D24: %u mismatches, projected=%u replay=%u\n",
                        errors, projected, recovery);
    assert(!errors);
    // Now W varies over each face, with clip Z = W - 1. At (4,4) the
    // first triangle has exact barycentrics (1/2,1/4,1/4). These pairs
    // distinguish reciprocals, endpoint rounding and a second division.
    const unsigned ws[2][4] = {{3,5,11,5}, {47,13,41,13}};
    const unsigned expected[2] = {12760852, 16173795};
    t.projection[11] = 0x3f800000;
    t.projection[14] = 0xbf800000;
    t.projection[15] = 0;
    q.viewport_order = RS8_SCALE_MATRIX;
    v = (float *)input;
    ix = (uint16_t *)(input + 0x10000);
    for (unsigned i = 0; i < N; ++i) {
        for (unsigned k = 0; k < 4; ++k) {
            float eye = ws[i & 1][k];
            *v++ = eye * ((i % COLS + (k & 1)) * (2.f/COLS) - 1.f);
            *v++ = eye * (1.f - (i / COLS + (k >> 1)) * (2.f/ROWS));
            *v++ = eye;
        }
        unsigned j = 4*i;
        *ix++ = j; *ix++ = j+1; *ix++ = j+2;
        *ix++ = j+2; *ix++ = j+1; *ix++ = j+3;
    }
    view = mesh_ramp_draw(&d, &q, &t, recovery);
    for (unsigned i = 0; i < N; ++i) {
        unsigned y = (i / COLS)*H + 4, x = (i % COLS)*W + 4;
        assert(view.d24s8[y*view.stride+x] == (expected[i & 1] << 8));
    }
    free(input);
    free(d.gpu);
    free(d.pixels);
}

static RS8View mesh_clip_pass(ND2 *d, RS8Target *r, RS8Packet *q, RS8Transform *t,
                              unsigned order, bool replay, bool inset)
{
    uint8_t *input = d->context;
    uint16_t *ix = (uint16_t *)(input + 0x10000);
    memset(ix, 0, q->count * 6);
    for (unsigned k = 0; k < 3; ++k) ix[k] = (order + (order < 3 ? k : 2*k)) % 3;
    assert(rs8_target(r, NULL, 1, d, q));
    RS8View z = r->view[0];
    memset(z.xrgb, 0, q->height*z.stride*4);
    if (z.d24s8) memset(z.d24s8, 0, q->height*z.stride*4);
    else memset(z.depth, 0, q->height*z.stride*2);
    if (inset) r->scissor = (RS8Rect){t->x+5, t->y+5, q->width, q->height};
    RS8Stats before = rs8_stats;
    mesh_error = replay;
    assert(rs8_mesh_triangles(d, r, t, NULL));
    memset(input, 0xcc, MESH8_DATA);
    rs8_flush();
    mesh_error = false;
    assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + replay);
    if (!replay) assert(rs8_stats.metal > before.metal);
    return z;
}

// The sample at (8,8) has weights 1/2, 1/4, 1/4. For W=3, rounding
// Z/W per vertex moves the samples across opposite D16 and D24 boundaries.
// For W=12.125 a two-ulp tilt can disappear in the rasterizer plane.
static void mesh_far_depth(void)
{
    typedef struct { float x, y, z; uint32_t diffuse; } Vertex;
    static const struct { float w, a, b; unsigned depth; bool packed; } cases[] = {
        {3, 2.980445385f, 2.964820385f, 65022, false},
        {3, 2.980460882f, 2.996085882f, 65194, false},
        // Even rounding the final 1 - distance before D16 loses a code.
        {3, 2.992164373f, 2.976539373f, 65278, false},
        {3, 2.972571850f, 2.956946850f, 64851, false},
        // The distance, or the sum of the base and gradient, fits
        // between adjacent floats at the D24 rounding boundary.
        {1, .984375f - 0x1p-24f, .96875f - 0x3p-24f, 16449534, true},
        {1, .96875f - 0x1p-24f, .984375f - 0x3p-24f, 16318462, true},
        {1, .75f, .75f - 0x3p-24f, 12582911, true},
        {3, 2.26171875f, 2.24609375f, 12626602, true},
        {3, 2.96875f, 2.984375f, 16624298, true}, {3, 2.75f, 2.875f, 15553876, true},
        {12.125f, 12.10546875f, 12.10546875f + 0x1p-19f, 16750191, true},
        {12.125f, 12.09765625f, 12.09765625f - 0x1p-19f, 16739379, true}
    };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width=32, .height=32, .far_z=0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    RS8Packet q = {.op=RS8_MODEL | RS8_D24S8, .version=RS8_VERSION_XRGB, .cards=1,
        .size=sizeof q, .width=32, .height=32, .vertices=0x100000, .bytes=3*sizeof(Vertex),
        .indices=0x110000, .index_stride=6, .primitive=RS8_SINGLE, .stride=sizeof(Vertex), .fvf=0x42,
        .style={.cull=1, .shade=2, .stage={.color=1, .alpha=1}, .z=1, .write_z=1, .compare_z=8}};
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        float w = cases[i].w, a = cases[i].a, b = cases[i].b;
        memcpy(&t.projection[15], &w, sizeof w);
        bool packed = cases[i].packed;
        q.op = RS8_MODEL | (packed ? RS8_D24S8 : 0);
        unsigned want = (unsigned)round((3.0*a+b)*(packed ? 16777215. : 65535.)/(4.0*w));
        assert(want == cases[i].depth);
        const Vertex src[] = {{-w,w,a,~0u}, {w,w,b,~0u}, {-w,-w,a,~0u}};
        RS8Target r;
        for (unsigned pass = 0; pass < 12; ++pass) {
            memcpy(input, src, sizeof src);
            q.count = 192;
            RS8View v = mesh_clip_pass(&d, &r, &q, &t, pass/2, pass%2, false);
            unsigned at = 8*v.stride+8;
            assert(packed ? v.d24s8[at] == want << 8 : v.depth[at] == want);
        }
        q.count = 1;
        assert(rs8_target(&r, NULL, 1, &d, &q));
        RS8Context c = {0};
        assert(rs8_viewport(&c, &t, &q));
        RS8Vertex p[3];
        for (unsigned k = 0; k < 3; ++k) {
            RS8Clip clip = {.p={src[k].x,src[k].y,src[k].z,w}, .diffuse=(RS8Vec)1.f};
            assert(rs8_project(&c, &clip, &clip, p+k));
        }
        assert(rs8_far_plane(&r, p));
        RS8View view = r.view[0];
        unsigned at = 8*view.stride+8;
        for (unsigned pass = 0; pass < 4; ++pass) {
            if (packed) view.d24s8[at] = 0;
            else view.depth[at] = 0;
            if (!pass) rs8_triangle(&r, p);
            else {
                compute_only = pass == 2;
                fail = pass == 3;
                assert(rs8_enqueue(&r, p));
                rs8_flush();
                compute_only = fail = false;
            }
            assert(packed ? view.d24s8[at] == want << 8 : view.depth[at] == want);
        }
        q.style.fog = RS8_FOG_FACTOR;
        assert(!rs8_far_plane(&r, p));
        q.style.fog = 0;
        p[1].z = p[0].z;
        assert(!rs8_far_plane(&r, p));
    }
    // At (12,8) two weights are 3/8. A rounded product can put
    // these two vertex orders on opposite sides of a D24 boundary.
    // W=1 and the 32-pixel legs make all weights exact in binary.
    const Vertex ramp[] = {{-1,1,.5f,~0u}, {1,1,1.f-0x1p-23f,~0u}, {-1,-1,.625f,~0u}};
    t.projection[15] = 0x3f800000;
    q.op = RS8_MODEL | RS8_D24S8;
    q.count = 192;
    for (unsigned pass = 0; pass < 12; ++pass) {
        memcpy(input, ramp, sizeof ramp);
        RS8Target r;
        RS8View v = mesh_clip_pass(&d, &r, &q, &t, pass/2, pass%2, false);
        for (unsigned y = 0; y < 32; ++y) for (unsigned x = 0; x + y < 32; ++x) {
            double z = ((32.-x-y)*ramp[0].z + (double)x*ramp[1].z + (double)y*ramp[2].z)/32.;
            unsigned want = (unsigned)(z * 16777215. + .5);
            assert(v.d24s8[y*v.stride+x] == want << 8);
        }
    }
    q.count = 1;
    // XYZRHW may carry a fog value even when the state disables fog.
    // Neither decoder may interpret that extra word as projected depth.
    float raw[] = {8, 8, .9375f, 1, .25f};
    memcpy(input, raw, sizeof raw);
    q.fvf = 4 | RS8_FVF_FOG;
    q.bytes = q.stride = sizeof raw;
    RS8Reader reader = {.d = &d};
    RS8Layer empty = {0};
    RS8Context ctx = {0};
    RS8PSUV uv;
    RS8Vertex basic, shader;
    for (unsigned i = 0; i <= RS8_FOG_FACTOR; ++i) {
        q.style.fog = i;
        float want = i == RS8_FOG_FACTOR ? .25f : 0.f;
        unsigned offset[9];
        assert(rs8_screen_offsets(&q, offset));
        bool discard = false;
        assert(rs8_decode_vertex(&basic, &q, &empty, NULL, &reader, 0, offset, &discard) && !discard);
        assert(rs8_ps_screen(&ctx, &q, input, NULL, &shader, &uv, &discard) && !discard);
        assert(basic.z == raw[2] && shader.z == raw[2] && basic.fog == want && shader.fog == want);
    }
    free(input);
    free(d.gpu);
    free(d.pixels);
    puts("RS-GPU distant D16 and D24: indexed, projected, compute and CPU recovery agree on both rounding directions");
}

// The four corners after clipping at x = -32 are (-32,8467/256),
// (-32,15091/256), (96,2763/32), (65,117/8). Their screen-linear
// depths are 225/322, 5/12, 1/4 and 1. The two reference columns
// use exact barycentric weights on the two possible diagonals.
// Swapping the axes changes the homogeneous Y ordering, but cycling
// or reversing the indices must not change the diagonal.
static void mesh_clipped_depth(void)
{
    static const unsigned samples[][4] = {
        {3,40,11062454,11062130}, {8,32,12612279,12612123},
        {16,52,9092346,9092000}, {32,28,13759457,13759288},
        {32,55,8820440,8820172}, {64,44,11386402,11386330},
        {72,64,7866283,7866207}, {85,72,6627823,6627797}
    };
    typedef struct { float x, y, w; uint32_t diffuse; } Vertex;
    static const float x[] = {-96,96,65}, y[] = {45.25f,86.34375f,14.625f}, w[] = {1,2,.5f};
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    RS8Transform t = {.width = 128, .height = 128, .x = 13, .y = 9, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i) t.world[5*i] = t.view[5*i] = 0x3f800000;
    t.projection[0] = t.projection[5] = t.projection[11] = 0x3f800000;
    t.projection[14] = 0x3f000000;
    RS8Packet q = {.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof q, .width = 160, .height = 144, .vertices = 0x100000, .bytes = 3*sizeof(Vertex),
        .indices = 0x110000, .index_stride = 6, .primitive = RS8_SINGLE, .count = 192,
        .stride = sizeof(Vertex), .fvf = 0x42, .style = {.cull = 1, .shade = 2,
            .stage = {.color = 1, .alpha = 1}, .z = 1, .write_z = 1, .compare_z = 8}};
    unsigned checked = 0;
    for (unsigned side = 0; side < 4; ++side) for (unsigned order = 0; order < 6; ++order) {
        bool vertical = side >= 2;
        Vertex *v = (Vertex *)input;
        for (unsigned k = 0; k < 3; ++k) {
            float a = side & 1 ? 128.f-x[k] : x[k];
            float u = vertical ? y[k] : a, b = vertical ? a : y[k];
            v[k] = (Vertex){(u/64.f-1)*w[k], (1-b/64.f)*w[k], w[k], 0xffffffff};
        }
        RS8Target r;
        RS8View z = mesh_clip_pass(&d, &r, &q, &t, order, true, order & 1);
        for (unsigned i = 0; i < sizeof samples / sizeof *samples; ++i) {
            unsigned a = side & 1 ? 128 - samples[i][0] : samples[i][0], b = samples[i][1];
            unsigned col = t.x + (vertical ? b : a), row = t.y + (vertical ? a : b);
            if (col < r.scissor.left || row < r.scissor.top) continue;
            unsigned at = row*z.stride + col;
            int error = (int)(z.d24s8[at] >> 8) - (int)samples[i][2+vertical];
            assert(abs(error) <= 2 && z.xrgb[at] == 0xffffff);
            ++checked;
        }
        for (unsigned j = 0; j < q.height; ++j) for (unsigned i = 0; i < q.width; ++i) {
            if (i < t.x || i >= t.x+t.width || j < t.y || j >= t.y+t.height ||
                i < r.scissor.left || j < r.scissor.top)
                assert(!z.xrgb[j*z.stride+i] && !z.d24s8[j*z.stride+i]);
        }
    }
    assert(checked == 186);

    // Two cuts can leave four corners in either order, and a triangle
    // spanning the viewport can have up to seven. Save the indexed GPU
    // result, then replay all six permutations with face culling enabled.
    static const struct {
        float x[3], y[3], w[3];
        unsigned covered;
    } shapes[] = {
        {{49.375f,177.125f,168.875f}, {69.75f,83.28125f,194.65625f}, {1,2,.5f}, 2592},
        {{69.75f,83.28125f,194.65625f}, {49.375f,177.125f,168.875f}, {1,2,.5f}, 2592},
        {{256,173,-168}, {-119,275,152}, {4,1.625f,3.375f}, 14769},
        {{225,-182,-19}, {198,1,-184}, {3.625f,4.5f,.625f}, 14170},
        {{183,-169,100}, {-76,190,158}, {3.25f,3.25f,1.5f}, 13351}
    };
    uint32_t *reference = malloc(q.width*q.height*sizeof(*reference));
    assert(reference);
    for (unsigned i = 0; i < sizeof shapes / sizeof *shapes; ++i) {
        const float *x = shapes[i].x, *y = shapes[i].y, *w = shapes[i].w;
        bool cw = (x[1]-x[0])*(y[2]-y[0]) > (y[1]-y[0])*(x[2]-x[0]);
        for (unsigned pass = 0; pass <= 6; ++pass) {
            unsigned order = pass ? pass-1 : 0;
            q.style.cull = !pass ? 1 : cw != (order >= 3) ? 3 : 2;
            Vertex *v = (Vertex *)input;
            for (unsigned k = 0; k < 3; ++k) {
                v[k] = (Vertex){(x[k]/64.f-1)*w[k], (1-y[k]/64.f)*w[k], w[k], 0xffffffff};
            }
            RS8Target r;
            RS8View z = mesh_clip_pass(&d, &r, &q, &t, order, pass != 0, false);
            unsigned covered = 0;
            for (unsigned j = 0; j < q.height; ++j) for (unsigned k = 0; k < q.width; ++k) {
                unsigned at = j*z.stride+k, pos = j*q.width+k;
                unsigned depth = z.d24s8[at] >> 8;
                if (!pass) reference[pos] = depth;
                assert(abs((int)depth - (int)reference[pos]) <= 2);
                assert(z.xrgb[at] == (reference[pos] ? 0xffffffu : 0));
                covered += depth != 0;
            }
            assert(covered == shapes[i].covered);
        }
    }
    free(reference);
    free(input);
    free(d.gpu);
    free(d.pixels);
}

static void mesh_overlay_target(RS8Target *target, ND2 *d, RS8Packet *q, bool packed, unsigned pass)
{
    if (packed) q->op |= RS8_D24S8;
    assert(rs8_target(target, NULL, 1, d, q));
    q->op &= ~RS8_D24S8;
    // Clear value FF. Pass one replaces the upper nibble. Pass two
    // compares those four bits and inverts the lower nibble on success.
    if (packed) target->depth = (RS8Depth9){1, pass ? 3 : 8, 2, 2, pass ? 6 : 3,
                                           0x35, 0xf0, pass ? 0x0f : 0xf0};
    // Back faces zero the high nibble then decrement the low nibble.
    if (q->preserve_winding) target->depth.d24s8 = rs8_two_sided(8, 1, 1, pass ? 8 : 2);
}

// Modulate a white surface with green at the original depth. Snapping
// the sloped surface to sixteenths only on one pass leaves white holes.
static void mesh_overlay_test(bool wide, bool reverse, bool recovery, unsigned shaders, unsigned effect)
{
    bool masked = effect == 1, bias = effect == 2, packed = effect >= 3, two_sided = effect == 4;
    enum { NX = 24, NY = 16, COUNT = 2 * NX * NY, VERTS = (NX + 1) * (NY + 1) };
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = malloc(ND2_GPU_BYTES)};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    memset(d.gpu, 0xff, ND2_GPU_BYTES);
    RS8Transform t = {.width = 384, .height = 256, .far_z = 0x3f800000};
    for (unsigned i = 0; i < 4; ++i)
        t.world[5*i] = t.view[5*i] = t.projection[5*i] = 0x3f800000;
    RS8Packet q = {.version = wide ? RS8_VERSION_XRGB : RS8_VERSION,
        .size = sizeof q, .width = t.width, .height = t.height, .cards = 1,
        .vertices = 0x100000, .bytes = VERTS*20, .indices = 0x110000,
        .index_stride = 6, .primitive = RS8_SINGLE, .count = COUNT, .fvf = 0x102, .stride = 20,
        .style = {.z = 1, .compare_z = 4, .cull = 3, .shade = 2,
                  .stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                            .u = 1, .v = 1, .min = 1, .mag = 1, .mip = 1}},
        .image = {.width = 1, .height = 1, .levels = 1, .format = RS8_565,
                  .offset = {XPDM_HEAP}, .pitch = {4}}};
    RS8Second second = {.layer = {.image = q.image, .stage = q.style.stage}};
    second.layer.stage.color = 4;
    second.layer.stage.color2 = 1;
    if (two_sided) {
        q.preserve_winding = 1;
        q.style.cull = 1;
    }
    uint16_t *ix = (uint16_t *)(input + (q.indices - q.vertices));
    for (unsigned y = 0; y <= NY; ++y) for (unsigned x = 0; x <= NX; ++x) {
        unsigned i = y*(NX+1) + x, j = i + NX + 1;
        float dx = !two_sided && x && x < NX ? .023f : 0;
        float v[] = {(16*x+dx) / (t.width*.5f) - 1, 1 - 2.f*y/NY,
                     x & 1 ? .74f : .23f, 0, 0};
        memcpy(input + i*sizeof v, v, sizeof v);
        if (x == NX || y == NY) continue;
        bool back = two_sided && (x & 1);
        *ix++ = i; *ix++ = back ? j : i+1; *ix++ = back ? i+1 : j;
        *ix++ = j; *ix++ = back ? j+1 : i+1; *ix++ = back ? i+1 : j+1;
    }
    const uint16_t texels[] = {0xffff, 0, 0x07e0, 0};
    memcpy((uint8_t *)d.pixels + XPDM_HEAP, texels, sizeof texels);
    RS8VSDraw call = {.binding = {.program = 0x1f0000, .constants = 0x1f1000, .layers = 1}};
    call.triple.env.dual.model.tl = t;
    if (shaders) {
        // Keep the vertex shader identical in both passes. The slope
        // exposes any change in interpolation when the PS version changes.
        RS8VSCode *vs = (RS8VSCode *)(input + 0xf0000);
        *vs = (RS8VSCode){.input = {3}, .size = 6, .code = {
            1, 0xc00f0000, 0x90e40000, 1, 0xe00f0007, 0xa0e40000}};
        *(RS8Vec *)(input + 0xf1000) = (RS8Vec)1.f;
        q.image = (RS8Image){0};
    }
    RS8Stats before = rs8_stats;
    RS8Target target;
    for (unsigned pass = 0; pass < 2; ++pass) {
        bool dual = reverse ? pass == 1 : pass == 0;
        q.op = dual ? RS8_DUAL_MODEL : RS8_MODEL;
        q.image.offset[0] = XPDM_HEAP + pass*4;
        q.style.write_z = !pass;
        q.style.compare_z = pass && reverse ? 3 : 4;
        q.style.blend = pass;
        q.style.source = 9; // DESTCOLOR
        q.style.destination = 1;
        // On the green pass, MIN with two zero factors still keeps
        // green. Retaining red from the white pass must give yellow.
        if (masked && pass) {
            q.style.blend = 4 | 8;
            q.style.source = 1;
        }
        // The slope magnitude is about 0.032 per pixel. Its sign
        // must overcome the opposite constant 1/64, even on replay.
        RS8Output9 extra = {0};
        if (bias && pass) {
            q.style.compare_z = reverse ? 5 : 2;
            q.style.source = 14;
            q.style.destination = 15;
            extra = (RS8Output9){0x1f, reverse ? 0xbc800000 : 0x3c800000,
                                reverse ? 0x3f800000 : 0xbf800000, 0xff400080};
        }
        if (shaders) {
            q.op = dual ? RS8_PS14_DRAW : RS8_PS_DRAW;
            RS8PS20State storage = {0};
            RS8PSState *ps = &storage.base;
            RS8PS14Code newer = {.size = 4, .code = {RS8_PS14, 1, 0x800f0000, 0xa0e40000}};
            RS8PSCode older = {.size = 3, .code = {1, 0x800f0000, 0xa0e40000}};
            RS8Color color = pass ? (RS8Color){0, 1, 0, 1} : (RS8Color)1.f;
            if (dual && shaders == 20) {
                q.op = RS8_PS20_DRAW;
                RS8PS20Code code = {.size = 7, .code = {
                    0x0200001f, 0x80000000, 0xb00f0007,              // dcl t7
                    0x03000005, 0x800f0800, 0xb0e40007, 0xa0e4001f  // mul oC0,t7,c31
                }};
                RS8PS20Info info;
                assert(rs8_ps20_decode(&info, storage.inst, &code));
                ps->model20 = 1;
                ps->program.coords = info.coords;
                ps->program.count = info.count;
                storage.constants[31] = color;
            } else {
                assert(dual ? rs8_ps14_decode(&ps->program, &newer) : rs8_ps_decode(&ps->program, &older));
                ps->constants[0] = color;
            }
            mesh_overlay_target(&target, &d, &q, packed, pass);
            target.output = extra;
            if (!rs8_mesh_program(&d, &target, &t, &call.binding, ps)) {
                RS8PSDraw full = {.vertex = call};
                RS8PSBatch batch = {.budget = RS8_AREA_LIMIT};
                assert(rs8_ps_geometry(&d, &q, &full, ps, &batch, NULL));
                assert(batch.visible == COUNT && rs8_ps_enqueue(&target, ps, &batch));
                free(batch.position);
                free(batch.face);
            }
            continue;
        }
        mesh_overlay_target(&target, &d, &q, packed, pass);
        target.output = extra;
        if (dual) target.next = second.layer;
        if (!rs8_mesh_batch(&d, &target, &t, NULL, NULL, dual ? &second : NULL, NULL)) {
            RS8Packet copy = q;
            RS8Vertex *v = rs8_model_vertices(&d, &copy, &t, dual ? &second : NULL, NULL, NULL);
            assert(v && copy.count == COUNT && rs8_enqueue(&target, v));
            free(v);
        }
    }
    memset(input, 0xcc, MESH8_DATA);
    mesh_error = recovery;
    rs8_flush();
    mesh_error = false;
    assert(rs8_stats.refused == before.refused && rs8_stats.replays == before.replays + recovery);
    unsigned missed = 0;
    for (unsigned y = 0; y < q.height; ++y) for (unsigned x = 0; x < q.width; ++x) {
        unsigned at = y*ND2_GPU_PITCH + x;
        missed += wide ? target.view[0].xrgb[at] != (bias ? 0xbfff7f : masked ? 0xffff00 : 0x00ff00) :
                         target.view[0].color[at] != (bias ? 0xbfef : masked ? 0xffe0 : 0x07e0);
        if (packed) {
            unsigned ds = target.view[0].d24s8[at];
            unsigned stencil = two_sided && (x & 16) ? 0x0e : 0x30;
            assert((ds & 255) == stencil && (ds >> 8) < 0xffffff);
        } else assert(target.view[0].depth[at] < 65535);
    }
    printf("RS-GPU multipass: %s, %s, %s, %s%s, %u of %u missed\n",
           shaders == 20 ? "PS 1.1/2.0" : shaders ? "PS 1.1/1.4" : "fixed", wide ? "XRGB" : "565",
           bias ? (reverse ? "greater" : "less") : (reverse ? "equal" : "less/equal"),
           recovery ? "recovery" : "Metal", bias ? ", slope + factor" : masked ? ", keep red" :
           two_sided ? ", two-sided" : packed ? ", D24S8" : "",
           missed, q.width*q.height);
    assert(!missed);
    free(input);
    free(d.pixels);
    free(d.gpu);
}

static void mesh_multipass(bool wide, bool reverse, bool recovery, bool shaders)
{
    for (unsigned effect = 0; effect < 5; ++effect) {
        mesh_overlay_test(wide, reverse, recovery, shaders ? 14 : 0, effect);
        if (shaders) mesh_overlay_test(wide, reverse, recovery, 20, effect);
    }
}

static void mesh_test(bool wide, bool recovery, unsigned draws)
{
    mesh_grid(wide, recovery, draws, false);
}
