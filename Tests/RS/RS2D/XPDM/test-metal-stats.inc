// A Glide context counts fragments without forcing a flip. Compare
// a known number of pixels for every path, including a late device error.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum StatsPath { ST_CPU, ST_COMPUTE, ST_RENDER, ST_UNIFORM, ST_DEFER, ST_FAIL, ST_LATE };

static void glide_pixel_stats(enum StatsPath path, bool wide, bool pattern)
{
    extern unsigned rs8_metal_face_entries(bool);
    enum { W = 288, H = 256, AREA = 280*248, PORT = ND2_CONTROL + ND2_STATS_CONTROL };
    ND2 d;
    assert(!rs8_pending() && nd2_create(&d, mesh_page, NULL) && d.output);
    d.state.active = wide ? ND2_XRGB : ND2_RGB565;
    d.gpu = calloc(1, ND2_GPU_BYTES);
    d.gpu_finish = rs8_flush;
    nd2_write(&d, PORT, 4, ND2_STATS_START);
    assert(d.gpu && d.counting_pixels);
    if (pattern) {
        nd2_write(&d, ND2_CONTROL + ND2_STIPPLE_CONTROL, 4, ND2_STIPPLE_TAG | ND2_STIPPLE_PATTERN);
        nd2_write(&d, ND2_CONTROL + ND2_STIPPLE_DATA, 4, 0x00a7de18);
    }
    RS8Packet q = {.op = RS8_DRAW, .version = RS8_VERSION, .cards = 1, .size = sizeof q,
        .width = W, .height = H, .right = W, .bottom = H, .count = 2, .fvf = 0x44,
        .clear = 2, .clear_z = 0x3f800000,
        .style = {.z = 1, .write_z = 1, .compare_z = 2, .cull = 1, .shade = 2,
                  .test = 1, .compare = 5, .reference = 128, .stage = {.color = 1, .alpha = 1}}};
    if (wide) {
        q.op |= RS8_D24S8;
        q.version = RS8_VERSION_XRGB;
    }
    RS8Target target;
    assert(rs8_target(&target, NULL, 1, &d, &q));
    rs8_clear(&target);
    assert(!d.stats.input && d.stats.output == W*H);
    if (wide) {
        // Reject odd columns before the Z comparison. Alpha and chroma
        // failures still happen before stencil. Preserve the stencil bit.
        target.depth = (RS8Depth9){1, 3, 1, 1, 1, 0, 255, 255};
        for (unsigned y = 0; y < H; ++y) for (unsigned x = 1; x < W; x += 2)
            target.view[0].d24s8[y*ND2_GPU_PITCH + x] |= 1;
    }
    target.scissor = (RS8Rect){3, 7, 283, 255};
    target.clip_tl = true;
    target.counting = path == ST_CPU;
    RS8Vertex v[6];
    unsigned saved = state;
    quad(v, 0, 0, W, H, 1);
    state = saved;
    RS8PSState key = {0};
    RS8PSCode code = {.size=5, .code={65, 0xb00f0000u, 1, 0x800f0000u, 0x90e40000u}};
    assert(rs8_ps_decode(&key.program, &code));
    RS8PSFace extra[2] = {0};
    RS8PSBatch batch = {.position = v, .face = extra, .visible = 2, .capacity = 2};
    uint64_t replay = rs8_stats.replays, batches = rs8_stats.batches;
    unsigned uniform = rs8_metal_face_entries(path != ST_UNIFORM);
    compute_only = path == ST_COMPUTE;
    fail = path == ST_FAIL;
    late_error = path == ST_LATE;
    // One pass each for output, Z, alpha, chroma and out-of-range Z.
    // In the last pass the rectangle is covered but no fragment enters
    // the tests. The query and all five counters must ignore it.
    for (unsigned k = 0; k < 5; ++k) {
        for (unsigned i = 0; i < 6; ++i) {
            v[i].rw = 1;
            v[i].z = k == 0 ? .5f : k == 1 ? .75f : k == 4 ? 1.25f : .25f;
            // Uniform face pipelines are specialised for fixed function.
            // Use a second alpha failure there instead of a pixel shader.
            v[i].diffuse = k == 2 || (path == ST_UNIFORM && k == 3) ? 0x406699ff : 0xff6699ff;
            extra[i/3].v[i%3].t[0] = (RS8Color){-.25f, .5f, .5f, 1};
        }
        bool chroma = k == 3 && path != ST_UNIFORM;
        if (chroma) for (unsigned j = 0; j < 2; ++j)
            assert(rs8_ps_coords(&key, v + j*3, extra + j));
        if (path == ST_CPU) {
            for (unsigned j = 0; j < 2; ++j)
                rs8_raster(&target, v + j*3, chroma ? &key : NULL, chroma ? extra + j : NULL);
        } else assert(chroma ? rs8_ps_enqueue(&target, &key, &batch) : rs8_enqueue(&target, v));
    }
    if (path == ST_DEFER || path == ST_LATE)
        assert(rs8_submit_end(&d) && d.fence && !d.stats.input);
    assert(nd2_read(&d, ND2_CONTROL + ND2_PIXELS_IN, 4) == 4*AREA);
    assert(!d.fence && !rs8_pending());
    unsigned killed = path == ST_UNIFORM ? 0 : AREA;
    unsigned passed = 0;
    const unsigned rows[4] = {24, 222, 167, 0};
    for (unsigned y = 0; y < H; ++y) for (unsigned x = 0; x < W; ++x) {
        bool active = x >= 3 && x < 283 && y >= 7 && y < 255;
        if (pattern && !(rows[y%4] & (128u >> (x%8)))) active = false;
        unsigned at = y*ND2_GPU_PITCH + x;
        if (wide) {
            if (x & 1) active = false;
            assert((target.view[0].xrgb[at] != 0) == active);
            assert((target.view[0].d24s8[at] >> 8 != 0xffffff) == active);
            assert((target.view[0].d24s8[at] & 255) == (x & 1));
        } else {
            assert((d.gpu[at] != 0) == active);
            assert((d.gpu[at + ND2_GPU_WORDS] != 0xffff) == active);
        }
        passed += active;
    }
    unsigned tested = pattern ? 13 * (AREA/32) : AREA;
    // Seven of the thirteen set bits lie in even columns. In the
    // packed test, stencil rejects the six odd bits before the Z test.
    assert(passed == (wide ? (pattern ? 7 * (AREA/32) : AREA/2) : tested));
    assert(d.stats.chroma == (killed ? tested : 0) && d.stats.alpha == (killed ? tested : 2*tested));
    assert(d.stats.depth == passed && d.stats.output == passed + W*H);
    assert(rs8_stats.replays == replay + (fail || late_error));
    assert(rs8_stats.batches == batches + (path != ST_CPU && !fail && !late_error));
    assert(rs8_metal_face_entries(false) == uniform + (path == ST_UNIFORM));
    if (path == ST_CPU) assert(target.samples == passed);
    fail = late_error = compute_only = false;

    // Reset inside a scene. Old staged work must finish before zeroing.
    assert(rs8_enqueue(&target, v));
    nd2_write(&d, PORT, 4, ND2_STATS_START);
    assert(!rs8_pending() && d.counting_pixels && !d.stats.input && !d.stats.output);
    nd2_write(&d, PORT, 4, ND2_STATS_STOP);
    nd2_destroy(&d);
}

static void glide_stipple_sequence(void)
{
    enum { PORT = ND2_CONTROL + ND2_STIPPLE_CONTROL, DATA = ND2_CONTROL + ND2_STIPPLE_DATA };
    ND2 d;
    assert(!rs8_pending() && nd2_create(&d, mesh_page, NULL) && d.output);
    d.state.active = ND2_RGB565;
    d.gpu = calloc(1, ND2_GPU_BYTES);
    d.gpu_finish = rs8_flush;
    assert(d.gpu && !nd2_read(&d, PORT, 4));
    nd2_write(&d, ND2_CONTROL + ND2_STATS_CONTROL, 4, ND2_STATS_START);
    assert(nd2_read(&d, PORT, 4) == ND2_STIPPLE_TAG);
    nd2_write(&d, PORT, 4, ND2_STIPPLE_TAG | ND2_STIPPLE_TRACK);
    nd2_write(&d, DATA, 4, 0x4a97c003);
    RS8Packet q = {.op = RS8_DRAW, .version = RS8_VERSION, .cards = 1, .size = sizeof q,
        .width = 64, .height = 16, .right = 64, .bottom = 16, .count = 2, .fvf = 0x44,
        .style = {.cull = 1, .shade = 2, .stage = {.color = 1, .alpha = 1}}};
    RS8Vertex v[6];
    unsigned saved = state;
    quad(v, 0, 0, 64, 16, 1);
    state = saved;
    for (unsigned i = 0; i < 6; ++i) {
        v[i].rw = 1;
        v[i].z = .5f;
        v[i].diffuse = 0xffffffff;
    }
    RS8Target r;
    assert(rs8_target(&r, NULL, 1, &d, &q));
    // Five unmasked inputs. Switching mode drains the preceding draw
    // exactly once, even if a late completion must replay it on the CPU.
    for (unsigned retry = 0; retry < 2; ++retry) {
        nd2_write(&d, PORT, 4, ND2_STIPPLE_TAG | ND2_STIPPLE_TRACK);
        nd2_write(&d, DATA, 4, 0x4a97c003);
        r.scissor = (RS8Rect){2,1,7,2};
        late_error = retry;
        assert(rs8_enqueue(&r, v));
        if (retry) assert(rs8_submit_end(&d) && d.fence);
        nd2_write(&d, PORT, 4, ND2_STIPPLE_TAG | ND2_STIPPLE_ROTATE);
        assert(!rs8_pending() && !d.fence && nd2_read(&d, DATA, 4) == 0x52f80069);
        late_error = false;
        nd2_write(&d, ND2_CONTROL + ND2_STATS_CONTROL, 4, ND2_STATS_START);
        uint32_t word = 0x52f80069;
        unsigned on = 0;
        for (unsigned y = 2; y < 6; ++y) {
            // This span is wholly inside the first triangle. Depth
            // failures and the transition to another draw still rotate.
            r.scissor = (RS8Rect){2,y,19,y+1};
            assert(!rs8_enqueue(&r, v));
            q.style.z = y == 3;
            q.style.compare_z = 1;
            for (unsigned i = 0; i < 2; ++i) rs8_triangle(&r, v + 3*i);
            for (unsigned x = 2; x < 19; ++x) {
                unsigned pass = (word >> 31) && y != 3;
                assert(d.gpu[y*ND2_GPU_PITCH + x] == (pass ? 0xffff : 0));
                d.gpu[y*ND2_GPU_PITCH + x] = 0;
                on += pass;
                word = word * 2 + (word >> 31);
            }
            assert(nd2_read(&d, DATA, 4) == word);
        }
        assert(d.stats.input == 68 && d.stats.output == on && d.stats.depth > 0);
    }
    nd2_write(&d, ND2_CONTROL + ND2_STATS_CONTROL, 4, ND2_STATS_STOP);
    assert(!nd2_read(&d, PORT, 4) && !nd2_read(&d, DATA, 4));
    nd2_destroy(&d);
}
