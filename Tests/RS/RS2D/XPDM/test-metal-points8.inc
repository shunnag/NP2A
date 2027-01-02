// Centre is exactly (0.5,0.5). Point sampling must read the lower
// right texel even when the interpolated triangle weights lose a bit.
// Across size 2 the filter changes although both edges snap identically.
static void point_uv_ties(unsigned path)
{
    // One native draw, its retry, then four smaller draws through the
    // projected render, compute, replay and CPU paths respectively.
    enum { W = 512, H = 64, N = 64*8 };
    typedef struct { float x, y, z, rw, size; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = malloc(ND2_GPU_BYTES), .gpu_capacity = 1};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    memset(d.gpu, 0x55, ND2_GPU_BYTES);
    d.state.address = 0x100001;
    d.state.active = ND2_XRGB;
    RS8PointDraw call = {.state = {.minimum = 0x3f800000, .maximum = 0x43800000, .sprite = 1}};
    RS8Model *m = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &m->packet;
    *q = (RS8Packet){.op = RS8_DRAW, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof *q, .width = W, .height = H, .primitive = RS8_POINTS,
        .vertices = 0x101000, .count = path < 2 ? N : N/4, .stride = sizeof(Vertex),
        .fvf = 0x24, .bytes = N*sizeof(Vertex),
        .style = {.cull = 1, .shade = 2, .stage = {.color = 2, .color1 = 2, .alpha = 2, .alpha1 = 2,
                   .u = 3, .v = 3, .min = 2, .mag = 1, .mip = 1}},
        .image = {.format = RS8_8888, .width = 2, .height = 2, .levels = 1,
                  .offset = {XPDM_HEAP}, .pitch = {8}}};
    m->tl = (RS8Transform){.width=W, .height=H, .far_z=0x3f800000};
    const uint32_t argb[] = {0xfffc0000, 0xff00fc00, 0xff0000fc, 0xff000000};
    memcpy((uint8_t *)d.pixels + XPDM_HEAP, argb, sizeof argb);
    Vertex *v = (Vertex *)(input + 4096);
    uint32_t expected[N];
    for (unsigned i = 0; i < N; ++i) {
        float size = i < 3 ? 2.f + ((int)i - 1) / 4096.f : 1.125f + i / 96.f;
        v[i] = (Vertex){(i % 64)*8 + 4, (i / 64)*8 + 4, .25f, 1.f, size};
        // Linear at the centre averages 252, 0, 0, 0 in each channel.
        expected[i] = size < 2.f ? 0x3f3f3f : 0;
    }
    RS8Target r;
    assert(rs8_target(&r, NULL, 1, &d, q));
    RS8Stats before = rs8_stats;
    v2_unavailable = path == 5;
    compute_only = path == 3;
    fail = path == 4;
    failed = false;
    mesh_error = path == 1;
    for (q->start = 0; q->start < N; q->start += q->count) {
        memcpy(input + 1, &call, sizeof call);
        assert(rs8_issue(&d, NULL, 1) == ND2_OK && rs8_pending() == (path != 5));
    }
    memset(input, 0xcc, MESH8_DATA);
    rs8_flush();
    assert(failed == fail);
    v2_unavailable = compute_only = fail = mesh_error = false;
    assert(rs8_stats.points == before.points + (path == 0 ? N : 0));
    assert(rs8_stats.replays == before.replays + (path == 1 || path == 4));
    assert(rs8_stats.refused == before.refused);
    unsigned errors = 0;
    for (unsigned i = 0; i < N; ++i) {
        unsigned x = (i % 64)*8 + 4, y = (i / 64)*8 + 4;
        uint32_t rgb = r.view[0].xrgb[y*r.view[0].stride + x] & 0xffffff;
        if (rgb != expected[i] && ++errors <= 3)
            fprintf(stderr, "Point UV path %u index %u RGB %06x expected %06x\n", path, i, rgb, expected[i]);
    }
    assert(!errors);
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// ADDSIGNED against black maps each byte n >= 128 to n - 127.5.
// An expanded square must retain the original colour at every sample,
// including when the three rounded barycentric weights sum to < 1.
static void point_constant_color(unsigned path, bool secondary)
{
    enum { W = 1024, H = 128, N = 64*8 };
    typedef struct { float x, y, z, size; uint32_t color, specular; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = calloc(1, ND2_GPU_BYTES), .gpu_capacity = 1};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    d.state.address = 0x100001;
    RS8PointDraw call = {.state = {.minimum = 0x3f800000, .maximum = 0x43800000, .sprite = 1}};
    RS8Model *m = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &m->packet;
    *q = (RS8Packet){.op = RS8_MODEL, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof *q, .width = W, .height = H, .primitive = RS8_POINTS,
        .vertices = 0x101000, .count = N, .stride = sizeof(Vertex), .fvf = 0xe2, .bytes = N*sizeof(Vertex),
        .style = {.cull = 1, .shade = 2, .stage = {.color = 8, .color1 = secondary ? 4 : 0,
                   .color2 = 3, .alpha = 2, .u = 1, .v = 1, .mag = 1, .min = 1}},
        .image = {.format = RS8_COLOR_ONLY}};
    RS8Target r;
    assert(rs8_target(&r, NULL, 1, &d, q));
    m->tl = (RS8Transform){.width=W, .height=H, .far_z=0x3f800000};
    for (unsigned i=0; i<4; ++i)
        m->tl.world[5*i] = m->tl.view[5*i] = m->tl.projection[5*i] = 0x3f800000;
    memcpy(input + 1, &call, sizeof call);
    Vertex *p = (Vertex *)(input + 4096);
    for (unsigned i = 0; i < N; ++i) {
        const float sizes[] = {4.5f, 5.25f, 7.75f, 9.625f, 12.4f, 8.375f, 5.5f, 11.875f};
        float x = (i % 64)*16 + 8 + (i % 11)/32.f;
        float y = (i / 64)*16 + 8 + (i % 13)/32.f;
        uint32_t d0 = 0xff808080u | (i * 0x432107u & 0x7f7f7f);
        p[i] = (Vertex){x*2/W - 1, 1 - y*2/H, .5f, sizes[i%8], d0, d0 ^ 0x7f0f35};
    }
    RS8Stats before = rs8_stats;
    if (path < 2) {
        mesh_error = path == 1;
        assert(rs8_mesh_points(&d, &r));
        rs8_flush();
        mesh_error = false;
        assert(rs8_stats.points == before.points + (path ? 0 : N));
    } else {
        RS8Packet copy = *q;
        RS8Target projected = r;
        projected.q = &copy;
        RS8PSBatch batch = {.budget = RS8_AREA_LIMIT};
        assert(rs8_points(&d, &copy, &batch, NULL, false, false, false) && batch.visible == 2*N);
        copy.count = batch.visible;
        if (path == 2) {
            unsigned start = submissions, hw = rendered;
            compute_only = true;
            assert(rs8_enqueue(&projected, batch.position));
            rs8_flush();
            compute_only = false;
            assert(submissions == start + 1 && rendered == hw);
        } else {
            for (unsigned i = 0; i < batch.visible; ++i) rs8_triangle(&projected, batch.position + 3*i);
        }
        free(batch.position);
    }
    assert(rs8_stats.replays == before.replays + (path == 1) && rs8_stats.refused == before.refused);
    unsigned errors = 0;
    for (unsigned i = 0; i < N; ++i) {
        uint32_t color = secondary ? p[i].specular : p[i].color;
        uint32_t expected = (color & 0xffffff) - 0x7f7f7f;
        unsigned x = (i % 64)*16 + 8, y = (i / 64)*16 + 8;
        for (int j = -1; j <= 1; ++j) for (int k = -1; k <= 1; ++k) {
            uint32_t rgb = r.view[0].xrgb[(y+j)*r.view[0].stride + x+k] & 0xffffff;
            if (rgb != expected && ++errors <= 2)
                fprintf(stderr, "Constant point %u,%u at %u,%u RGB %06x expected %06x\n",
                        path, secondary, x+k, y+j, rgb, expected);
        }
    }
    assert(!errors);
    free(input);
    free(d.pixels);
    free(d.gpu);
}

// The grid includes a centre on the viewport boundary, clipped Z and
// four distinct texels. It checks both the native point path and a
// forced retry after the application has already reused its buffer.
static void point_texture_grid(bool wide, bool recovery, unsigned draws, bool tint, unsigned samples, bool screen)
{
    uint8_t *input = calloc(1, MESH8_DATA);
    uint8_t *ram = calloc(1, XPDM_BYTES);
    unsigned bytes = samples * ND2_GPU_BYTES;
    uint16_t *cpu = malloc(bytes);
    ND2 d = {.pixels = (uint32_t *)ram, .page = mesh_page, .context = input,
             .gpu = malloc(bytes), .gpu_capacity = samples};
    assert(input && ram && cpu && d.gpu);
    memset(d.gpu, 0xff, bytes);
    memset(cpu, 0xff, bytes);
    d.state.address = 0x100001;
    RS8PointDraw call = {.state={.size=0x40800000, .sprite=1, .minimum=0x3f800000, .maximum=0x43800000}};
    RS8Model *model = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &model->packet;
    *q = (RS8Packet){.op=RS8_MODEL, .version=wide ? RS8_VERSION_XRGB : RS8_VERSION,
        .cards=1, .size=sizeof(*q), .width=1024, .height=512, .primitive=RS8_POINTS,
        .vertices=0x100000+4092, .count=32768, .stride=20, .fvf=0x62, .bytes=32768*20,
        .style={.z=1, .write_z=1, .compare_z=4, .cull=3, .shade=2,
                .stage={.color=4, .color1=2, .color2=1, .alpha=2, .alpha1=2,
                        .u=3, .v=3, .min=1, .mag=1, .mip=1}},
        .image={.width=2, .height=2, .levels=1, .format=RS8_565, .offset={XPDM_HEAP}, .pitch={4}}};
    if (screen) {
        q->op = RS8_DRAW;
        q->fvf = 0x44;
        call.state.size = 0x40900000; // 4.5 pixels after software T&L
        call.state.scale = 1; // Ignored on pre-transformed positions.
    }
    const uint16_t colors[4] = {0xf800, 0x07e0, 0x001f, 0x0000};
    uint32_t argb[] = {0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xff000000u};
    if (wide) {
        q->image.format = RS8_8888;
        q->image.pitch[0] = 8;
        memcpy(ram + XPDM_HEAP, argb, sizeof argb);
    } else memcpy(ram + XPDM_HEAP, colors, sizeof colors);
    if (tint) {
        assert(wide);
        q->style.stage = (RS8Stage){.color=4, .color1=2, .alpha=4, .alpha1=2,
                                    .u=1, .v=1, .min=2, .mag=2, .mip=2};
        q->style.test = 1;
        q->style.compare = 7; // alpha >= 50
        q->style.reference = 50;
        assert(rs8_append_level(&q->image, XPDM_HEAP + 16, 4));
        memset(ram + XPDM_HEAP + 16, 0x42, 4);
    }
    model->tl = (RS8Transform){.width=q->width, .height=q->height, .far_z=0x3f800000};
    for (unsigned i=0; i<4; ++i)
        model->tl.world[5*i] = model->tl.view[5*i] = model->tl.projection[5*i] = 0x3f800000;
    assert(sizeof call + 1 < 4092);
    memcpy(input + 1, &call, sizeof call);
    for (unsigned i=0; i<q->count; ++i) {
        float v[] = {(float)(i % 256)/128 - 1, 1 - (float)(i / 256)/64,
                     i==9 ? -1.f : .25f, 1.f + (float)((i/7) % 4)};
        if (screen) {
            v[0] = (i % 256) * 4;
            v[1] = (i / 256) * 4;
            v[3] = .5f / (1 + i);
        }
        memcpy(input + 4092 + i * 20, v, 16);
        memset(input + 4092 + i * 20 + 16, tint ? 0x80 : 0xff, 4);
    }
    RS8Target test, ref;
    assert(rs8_target(&test, NULL, 1, &d, q));
    if (samples > 1) {
        q->preserve_winding = 2;
        test.aa = (samples == 4 ? RS8_AA4 : RS8_AA2) | (((1u << samples) - 1) << RS8_AA_SHIFT);
    }
    ref = test;
    ref.view[0].color = cpu;
    ref.view[0].depth = cpu + ND2_GPU_WORDS;
    ref.view[0].xrgb = wide ? (uint32_t *)cpu + ND2_GPU_WORDS : NULL;
    RS8Packet copy = *q;
    ref.q = &copy;
    RS8PSBatch batch = {.budget=RS8_AREA_LIMIT};
    assert(rs8_points(&d, &copy, &batch, NULL, false, false, false) && batch.visible > q->count);
    ref.sprite = batch.sprite;
    for (unsigned i=0; i<batch.visible; ++i) rs8_triangle(&ref, batch.position + 3*i);
    free(batch.position);
    RS8Stats before = rs8_stats;
    mesh_error = recovery;
    uint64_t start = now();
    if (screen) {
        d.state.active = wide ? ND2_XRGB : ND2_RGB565;
        d.gpu_samples = samples > 1 ? samples : 0;
        q->op |= test.aa;
        memcpy(input + 1, &call, sizeof call);
        for (unsigned j=0; j<draws; ++j) assert(rs8_issue(&d, NULL, 1) == ND2_OK && rs8_pending());
    } else {
        for (unsigned j=0; j<draws; ++j) assert(rs8_mesh_points(&d, &test));
    }
    memset(input, 0xcc, MESH8_DATA);
    memset(ram + XPDM_HEAP, 0xff, tint ? sizeof argb + 4 : wide ? sizeof argb : sizeof colors);
    uint64_t mid = now();
    rs8_flush();
    uint64_t end = now();
    mesh_error = false;
    assert(rs8_stats.replays == before.replays + recovery * samples && rs8_stats.refused == before.refused);
    assert(rs8_stats.points == before.points + (recovery ? 0 : samples * draws * q->count));
    if (memcmp(cpu, d.gpu, bytes)) {
        unsigned mismatch = 0;
        for (unsigned i=0; i<bytes/2; ++i) if (cpu[i] != d.gpu[i] && mismatch++ < 8)
            fprintf(stderr, "Point grid %u recovery %u word %u: CPU %04x Metal %04x\n",
                    wide, recovery, i, cpu[i], d.gpu[i]);
        fprintf(stderr, "Point grid %u differing words\n", mismatch);
        abort();
    }
    printf("RS-GPU: %u points, %u-bit, %ux, %s, %.3f ms staging, %.3f ms rendering\n",
           q->count * draws, wide ? 32 : 16, samples, recovery ? "replay" : "Metal",
           (mid-start) * 1.e-6, (end-mid) * 1.e-6);
    free(input);
    free(ram);
    free(cpu);
    free(d.gpu);
}

static void point_grid(bool wide, bool recovery, unsigned draws, bool tint, unsigned samples)
{
    point_texture_grid(wide, recovery, draws, tint, samples, false);
}

// Each point has a different W. Put its sides at or near a 1/512-pixel
// rounding boundary. The top and left edges own ties. Compute the covered
// samples directly, without the CPU triangle rasterizer or a texture.
static void point_depth_grid(unsigned samples, bool replay, bool subrange, bool screen, bool distant)
{
#pragma clang fp contract(off)
    enum { W = 1024, H = 128, N = 64*8 };
    typedef struct { float x, y, w, size; uint32_t color; } Vertex;
    uint8_t *input = calloc(1, MESH8_DATA);
    ND2 d = {.pixels = calloc(1, XPDM_BYTES), .page = mesh_page, .context = input,
             .gpu = malloc(samples * ND2_GPU_BYTES), .gpu_capacity = samples};
    assert(input && d.pixels && d.gpu && !rs8_pending());
    memset(d.gpu, 0xff, samples * ND2_GPU_BYTES);
    d.state.address = 0x100001;
    RS8PointDraw call = {.state = {.minimum = 0x3f800000, .maximum = 0x43800000, .sprite = 1}};
    RS8Model *m = &call.shader.vertex.triple.env.dual.model;
    RS8Packet *q = &m->packet;
    *q = (RS8Packet){.op = RS8_MODEL | RS8_D24S8, .version = RS8_VERSION_XRGB, .cards = 1,
        .size = sizeof *q, .width = W, .height = H, .primitive = RS8_POINTS,
        .vertices = 0x101000, .count = N, .stride = sizeof(Vertex), .fvf = 0x62, .bytes = N*sizeof(Vertex),
        .style = {.cull = 1, .shade = 2, .z = 1, .write_z = 1, .compare_z = 4,
                  .stage = {.color = 1, .alpha = 1}}};
    if (screen) {
        q->op = RS8_DRAW | RS8_D24S8;
        q->fvf = 0x64;
        q->stride = 24;
        q->start = 1;
        q->bytes = (N+1) * q->stride;
    }
    RS8Target r;
    assert(rs8_target(&r, NULL, 1, &d, q));
    q->op = screen ? RS8_DRAW : RS8_MODEL;
    if (samples > 1) {
        q->preserve_winding = 2;
        r.aa = (samples == 4 ? RS8_AA4 : RS8_AA2) | (((1u << samples) - 1) << RS8_AA_SHIFT);
    }
    RS8Transform *t = &m->tl;
    *t = subrange ? (RS8Transform){.x = 13, .y = 5, .width = 1000, .height = 116} :
                    (RS8Transform){.width = W, .height = H};
    for (unsigned i = 0; i < 4; ++i) t->world[5*i] = t->view[5*i] = 0x3f800000;
    t->projection[0] = t->projection[5] = t->projection[11] = 0x3f800000;
    t->projection[14] = 0x3f000000; // clip = (x, y, 0.5, w)
    float lo = subrange ? .125f : 0.f, hi = subrange ? .875f : 1.f;
    memcpy(&t->near_z, &lo, 4);
    memcpy(&t->far_z, &hi, 4);
    assert(sizeof call + 1 <= 4096);
    memcpy(input + 1, &call, sizeof call);
    Vertex p[N];
    for (unsigned i = 0; i < N; ++i) {
        const float sizes[] = {3.f, 4.5f, 2.3f, 4.75f, 1.875f, 1.05f, 2.601f, 3.4f};
        float size = sizes[i % 8];
        float w = .53125f + i * .01171875f;
        float bias = (i % 3) * (1.f/32768) + 63.f/32768;
        RS8Offset o = rs8_offset(i % 7);
        float x = (i%64)*16 + 6 + size*.5f + bias + o.x/256.f;
        float y = (i/64)*16 + 6 + size*.5f + bias + o.y/256.f;
        // Straddle 512, check native point expansion near the top and
        // at the centre, and put an edge on a negative sample position.
        switch (i) {
        case 160: size = 4.5f; x = 511.75f + 63.f/32768; break;
        case 225: size = 4.5f; x = 509.71875f - 1.f/32768; break;
        case 39: size = 4.5f; y = 1.71875f; break;
        case 64: size = 4.5f; x = 2.25f - .375f + 1.f/512; break;
        case 128: size = 4.5f; x = 1.f/512 - .375f - 2.25f; break;
        }
        p[i] = (Vertex){((x-t->x)*2/t->width - 1)*w, (1 - (y-t->y)*2/t->height)*w,
                        w, size, 0xff325400u + i};
        if (screen) {
            float sx = t->x + (1 + p[i].x/w) * (.5f*t->width);
            float sy = t->y + (1 - p[i].y/w) * (.5f*t->height);
            float v[] = {sx, sy, fmaf(hi-lo, .5f/w, lo), 1/w, size};
            if (distant && (i & 15) == 15) {
                // Include the very last point. The native point path
                // must give the full run back to the clipper.
                float edges[] = {8193.f, -8193.f, FLT_MAX, -FLT_MAX};
                v[i >> 6 & 1] = edges[i >> 4 & 3];
            }
            uint8_t *dst = input + 4096 + (i + 1)*q->stride;
            memcpy(dst, v, sizeof v);
            memcpy(dst + sizeof v, &p[i].color, 4);
        }
    }
    if (!screen) memcpy(input + 4096, p, sizeof p);
    if (screen && samples == 1 && !replay && !subrange) {
        // Invalid input at the very end must not submit a prefix.
        // An excessively large range needs the clipped CPU budget.
        uint8_t *last = input + 4096 + N * q->stride;
        uint8_t saved[24];
        memcpy(saved, last, sizeof saved);
        float invalid = NAN;
        for (unsigned word = 0; word <= 4; ++word) {
            if (word == 3) continue; // RHW cancels.
            memcpy(last + word*4, &invalid, 4);
            assert(!rs8_mesh_points(&d, &r) && !rs8_pending());
            memcpy(last, saved, sizeof saved);
        }
        RS8Packet large = *q;
        large.count = 2 * N;
        assert(4096 + (large.count+1) * large.stride <= MESH8_DATA);
        assert(!rs8_screen_points(&large, input + 4096 + q->stride, 1, 256, 256));
    }
    RS8Stats before = rs8_stats;
    if (distant) {
        assert(screen && samples == 1 && !rs8_mesh_points(&d, &r) && !rs8_pending());
        d.state.active = ND2_XRGB;
        RS8OutputDS9 out = {.output = {.channels = 31}, .depth = {.d24s8 = 1}};
        q->op |= RS8_D24S8 | RS8_OUTPUT9;
        q->output = q->vertices + q->bytes;
        assert(4096 + q->bytes + sizeof out <= MESH8_DATA);
        memcpy(input + 4096 + q->bytes, &out, sizeof out);
        memcpy(input + 1, &call, sizeof call);
        fail = replay;
        failed = false;
        assert(rs8_issue(&d, NULL, 1) == ND2_OK && rs8_pending());
    } else {
        mesh_error = replay;
        assert(rs8_mesh_points(&d, &r));
    }
    memset(input, 0xcc, MESH8_DATA);
    rs8_flush();
    if (distant) assert(failed == replay);
    fail = mesh_error = false;
    assert(rs8_stats.replays == before.replays + replay*samples && rs8_stats.refused == before.refused);
    assert(rs8_stats.points == before.points + (replay || distant ? 0 : N*samples));
    unsigned errors = 0;
    uint32_t *expect = malloc(W*H*2*sizeof *expect);
    assert(expect);
    for (unsigned pass = 0; pass < samples; ++pass) {
        RS8View view = rs8_sample_view(r.view[0], pass);
        RS8Offset o = rs8_offset(samples == 1 ? 0 : rs8_position(r.aa, pass));
        memset(expect, 0xff, W*H*2*sizeof *expect);
        for (unsigned i = 0; i < N; ++i) {
            if (distant && (i & 15) == 15) continue;
            Vertex v = p[i];
            float x = t->x + (1 + v.x/v.w) * (.5f*t->width);
            float y = t->y + (1 - v.y/v.w) * (.5f*t->height);
            float z = fmaf(hi-lo, .5f/v.w, lo);
            uint32_t depth = (uint32_t)round(z*16777215.);
            int left = (int)round((x - v.size*.5) * 256), top = (int)round((y - v.size*.5) * 256);
            int right = (int)round((x + v.size*.5) * 256), bottom = (int)round((y + v.size*.5) * 256);
            for (int j = (int)y-3; j <= (int)y+3; ++j) for (int k = (int)x-3; k <= (int)x+3; ++k) {
                if ((unsigned)k - t->x >= t->width || (unsigned)j - t->y >= t->height ||
                    k*256 + o.x < left || k*256 + o.x >= right ||
                    j*256 + o.y < top || j*256 + o.y >= bottom) continue;
                expect[j*W+k] = v.color;
                expect[W*H+j*W+k] = (depth << 8) | 255;
            }
        }
        for (unsigned i = 0; i < W*H; ++i) {
            unsigned pos = i/W*view.stride + i%W;
            if (!((view.xrgb[pos] ^ expect[i]) & 0xffffff) && view.d24s8[pos] == expect[W*H+i]) continue;
            if (errors++ < 3)
                fprintf(stderr, "point %u/%u replay=%d subrange=%d (%u,%u) %08x/%08x expected %08x/%08x\n",
                        pass, samples, replay, subrange, i%W, i/W, view.xrgb[pos], view.d24s8[pos],
                        expect[i], expect[W*H+i]);
        }
    }
    assert(!errors);
    free(expect);
    free(input);
    free(d.pixels);
    free(d.gpu);
}
