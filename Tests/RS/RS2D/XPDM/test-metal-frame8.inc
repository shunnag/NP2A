// RS-GPU | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned frame_events, delivered;
static uint32_t first_color;

static void present_frame(void *opaque, const uint32_t *pixels, uint32_t width, uint32_t height,
                          uint64_t render_id, uint64_t scene_ends)
{
    ND2 *d = opaque;
    assert(d && d->dirty && !d->fence && !rs8_pending());
    assert(width == 640 && height == 480 && pixels);
    assert(pixels == (d->state.active == ND2_RGB565 ? d->output : d->pixels + d->scan_base / 4));
    assert(frame_events % 10 == ND2_DISPLAY_FLIP);
    assert(render_id == (delivered ? 0 : UINT64_C(0x100000001)));
    assert(scene_ends == (delivered ? 0 : UINT64_C(0x200000003)));
    if (!delivered) first_color = pixels[16 * width];
    ++delivered;
}

static bool hold_pass(void)
{
    return true; // Keep the command pending even on a very fast device.
}

static bool ready_pass(void) { return false; }

static unsigned flip_polls, flip_passes = 1;
static unsigned video_line;
static uint64_t swap_clock(uint32_t *hz, unsigned wait_ns)
{
    assert(!wait_ns || wait_ns == 10000);
    if (wait_ns) ++flip_polls;
    *hz = 525 * 60;
    return video_line;
}

static uint64_t flip_clock(uint32_t *hz, unsigned wait_ns)
{
    assert(wait_ns == 150 * flip_passes);
    ++flip_polls;
    *hz = 235929600;
    return 0;
}

static void frame_event(ND2 *d, unsigned event, uint32_t base)
{
    assert(!d->fence && !rs8_pending());
    if (event == ND2_DISPLAY_MODE) return;
    if (event == ND2_DISPLAY_RENDER) assert(base == XPDM_HEAP);
    if (event == ND2_DISPLAY_FLIP) assert(d->scan_base == base);
    frame_events = frame_events * 10 + event;
    d->render_id = frame_events == 31 ? UINT64_C(0x100000001) : 0;
    d->render_ends = UINT64_C(0x200000003); // stale on subsequent, untimed pages
}

static void frame_test(bool wide, unsigned mode)
{
    enum { W = 640, H = 480, Z = 2 * XPDM_HEAP };
    unsigned bytes = wide ? 4 : 2;
    uint8_t *input = calloc(1, MESH8_DATA);
    uint16_t *cpu = malloc(ND2_GPU_BYTES);
    ND2 d;
    assert(input && cpu && nd2_create(&d, mesh_page, input) && d.output);
    d.state.active = wide ? ND2_XRGB : ND2_RGB565;
    d.state.address = 0x100000;
    d.gpu_finish = rs8_flush;
    d.gpu_used = true;
    d.display_event = frame_event;
    d.present = present_frame;
    d.present_context = &d;
    delivered = frame_events = 0;
    first_color = UINT32_MAX;

    RS8Packet q = {.op = RS8_END, .version = wide ? RS8_VERSION_XRGB : RS8_VERSION,
        .cards = 1, .size = sizeof q, .width = W, .height = H,
        .style = {.z = 1, .write_z = 1, .compare_z = 4, .cull = 1, .shade = 2,
                  .stage = {.color = 4, .color1 = 2, .color2 = 1, .alpha = 2,
                            .alpha1 = 2, .u = 1, .v = 1, .min = 1, .mag = 1, .mip = 1}},
        .image = {.width = 1, .height = 1, .levels = 1, .format = RS8_565,
                  .offset = {3 * XPDM_HEAP}, .pitch = {4}}};
    d.pixels[3 * XPDM_HEAP / 4] = 0xffff;
    RS8Target ref, test;
    d.gpu = cpu;
    assert(rs8_target(&ref, NULL, 1, &d, &q));
    d.gpu = malloc(ND2_GPU_BYTES);
    assert(d.gpu && rs8_target(&test, NULL, 1, &d, &q));
    memset(cpu, 0xff, ND2_GPU_BYTES);
    memset(d.gpu, 0xff, ND2_GPU_BYTES);
    mesh_overlay(&ref, 0, true);
    assert(cpu[ND2_GPU_WORDS + ND2_GPU_PITCH * 16] != 0xffff);
    mesh_overlay(&test, 0, false);
    uint64_t replays = rs8_stats.replays;
    late_error = mode == 1 || (mode >= 10 && (mode & 1));
    memcpy(input, &q, sizeof q);
    if (mode >= 34) {
        // Before EndScene the draws are still in the CPU queue. After
        // it the device has a fence and a failed command can need replay.
        enum { WAIT = ND2_CONTROL + ND2_GPU_WAIT };
        assert(nd2_features2(nd2_read(&d, ND2_CONTROL + ND2_GPU_FEATURES2, 4),
                             ND2_QUERY_EVENT | ND2_QUERY_OCCLUSION));
        if (mode != 34) assert(rs8_issue(&d, NULL, 1) == ND2_OK && d.fence);
        else assert(!d.fence);
        assert(!nd2_read(&d, WAIT, 2) && !nd2_read(&d, WAIT + 1, 4));
        nd2_write(&d, WAIT, 4, 1);
        assert(rs8_pending() && !delivered);
        assert(nd2_read(&d, WAIT, 4) == ND2_GPU_IDLE);
        assert(!rs8_pending() && !d.fence && !frame_events && !delivered);
        assert(!memcmp(d.gpu, cpu, ND2_GPU_BYTES));
        assert(nd2_read(&d, WAIT, 4) == ND2_GPU_IDLE && rs8_stats.replays == replays + late_error);
        late_error = false;
        nd2_destroy(&d);
        free(cpu);
        free(input);
        return;
    }
    assert(rs8_issue(&d, NULL, 1) == ND2_OK && d.fence && rs8_pending());
    RS8Workspace w;
    assert(!rs8_metal_map(&w));
    assert(rs8_queue.materials && !rs8_metal_submit(NULL, 0, &rs8_queue.region));

    enum { STATUS = ND2_CONTROL + ND2_GPU_STATE, POLL = ND2_CONTROL + ND2_FLIP_POLL };
    flip_polls = 0;
    if (mode >= 16) {
        d.display_clock = flip_clock;
        d.scan_base = 4 * XPDM_HEAP;
        d.pixels[d.scan_base / 4] = wide ? 0x123456 : 0x07e0;
    }
    if (mode >= 10) {
        assert(d.fence->busy == rs8_metal_busy);
        d.fence->busy = hold_pass;
        assert(nd2_read(&d, STATUS, 4) == ND2_GPU_DRAW);
        nd2_write(&d, STATUS, 4, 0);
        assert(!nd2_read(&d, STATUS, 2) && nd2_read(&d, STATUS, 4) == ND2_GPU_DRAW);
        assert(!nd2_read(&d, POLL, 4) && !flip_polls && !d.fence->polled);
    }
    // Neither the original request nor the texture needs to remain valid.
    d.pixels[3 * XPDM_HEAP / 4] = 0;
    CopyRequest image = {XPDM_VERSION, sizeof image, wide ? XPDM_XRGB : XPDM_565,
                         1, XPDM_HEAP, W * bytes, W, H};
    CopyRequest depth = {XPDM_VERSION, sizeof depth, XPDM_Z, 1, Z, W * 2, W, H};
    memcpy(input, &image, sizeof image);
    assert(v2_readback(&d, image.code, NULL, 1) == ND2_OK && d.fence);
    memcpy(input, &depth, sizeof depth);
    assert(v2_readback(&d, XPDM_Z, NULL, 1) == ND2_OK && d.fence);
    memset(input, 0xaa, 4096);
    assert(nd2_scanout(&d) && d.fence && !frame_events && !d.pixels[XPDM_HEAP / 4]);
    if (mode >= 10) assert(nd2_read(&d, STATUS, 4) == (ND2_GPU_IMAGE | XPDM_HEAP));
    if (mode <= 3) {
        d.display_clock = swap_clock;
        video_line = 479;
        nd2_write(&d, ND2_CONTROL + ND2_SWAP_CONTROL, 4, ND2_HISTORY_START);
        assert(d.recording_swaps == !wide);
        video_line += 525;
    }
    if (mode <= 3 || (mode >= 10 && mode != 14 && mode != 15 && mode != 30 && mode != 31)) {
        assert(!nd2_read(&d, POLL, 4) && !flip_polls && !d.fence->polled);
        nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, XPDM_HEAP);
        assert(nd2_read(&d, ND2_CONTROL + ND2_SCAN, 4) == XPDM_HEAP && d.fence && !frame_events);
        if (mode <= 3) {
            // The request alone must not count, drain the transfer or
            // change the interval. The copy (including replay) ends later.
            assert(!nd2_read(&d, ND2_CONTROL + ND2_SWAP_HISTORY, 4) && d.fence && !delivered);
            video_line += 526;
        }
    }
    switch (mode) {
    case 30: case 31:
        // Transfer (including CPU replay) completes before arming the
        // page. The observer may count the render, never the flip yet.
        d.display_clock = swap_clock;
        video_line = 479;
        nd2_write(&d, ND2_CONTROL + ND2_QUEUE_FLIP, 4, XPDM_HEAP);
        assert(!d.fence && d.swap.request && frame_events == 3 && !delivered);
        assert(nd2_read(&d, ND2_CONTROL + ND2_GPU_WAIT, 4) == ND2_GPU_IDLE);
        assert(d.swap.request && frame_events == 3 && !delivered);
        assert(nd2_read(&d, ND2_CONTROL + ND2_SCAN, 4) == XPDM_HEAP && d.scan_base == 4 * XPDM_HEAP);
        assert(nd2_read(&d, STATUS, 4) == ND2_GPU_FLIP && !flip_polls);
        assert(nd2_read(&d, POLL, 4) == ND2_GPU_FLIP && flip_polls == 1);
        nd2_frame_end(&d);
        assert(!delivered && nd2_scanout(&d)[0] == (wide ? 0x123456 : 0x00ff00));
        video_line = 480;
        nd2_frame_end(&d);
        assert(!d.swap.request && delivered == 1 && !nd2_read(&d, POLL, 4) && flip_polls == 1);
        break;
    case 32: case 33:
        // An already flipped GPU pass owns the only queue slot.
        d.display_clock = swap_clock;
        video_line = 479;
        nd2_write(&d, ND2_CONTROL + ND2_QUEUE_FLIP, 4, 0);
        assert(d.fence && !d.swap.request && !delivered && d.scan_base == XPDM_HEAP);
        nd2_frame_end(&d);
        break;
    case 16: case 17: case 18: case 19: case 20: case 21: case 22: case 23: {
        // Simulate two core invocations with no borrowed presenter in
        // between. Reading a frame must not expose unfinished pixels.
        nd2_write(&d, POLL, 4, 1);
        assert(!nd2_read(&d, POLL, 2) && !nd2_read(&d, POLL - 1, 4));
        assert(nd2_read(&d, STATUS, 4) == ND2_GPU_FLIP && !flip_polls && !d.fence->polled);
        assert(nd2_read(&d, POLL, 4) == ND2_GPU_FLIP && flip_polls == 1 && d.fence->polled);
        nd2_frame_end(&d);
        assert(d.fence && d.fence->carried && d.fence->previous == 4 * XPDM_HEAP);
        d.present = NULL;
        d.present_context = NULL;
        assert(nd2_scanout(&d)[0] == (wide ? 0x123456 : 0x00ff00));
        d.dirty = d.resized = false;
        assert(nd2_scanout(&d)[0] == (wide ? 0x123456 : 0x00ff00));
        assert(d.fence && !delivered && !frame_events && !d.pixels[XPDM_HEAP / 4]);
        d.present = present_frame;
        d.present_context = &d;
        if (mode <= 17) d.fence->busy = ready_pass;
        nd2_frame_begin(&d);
        if (mode <= 17) assert(!d.fence && delivered == 1);
        else {
            assert(d.fence && !delivered && nd2_read(&d, POLL, 4) == ND2_GPU_FLIP);
            assert(flip_polls == 2);
            if (mode <= 19) nd2_frame_end(&d); // At most one boundary.
            else if (mode <= 21) {
                d.fence->busy = ready_pass;
                assert(!nd2_read(&d, POLL, 4) && flip_polls == 2);
            } else nd2_read(&d, ND2_BASE + 4 * XPDM_HEAP, 1);
        }
        nd2_frame_end(&d);
        assert(!nd2_read(&d, POLL, 4));
        break;
    }
    case 24: case 25:
        d.sync_status = true;
        assert(!nd2_read(&d, POLL, 4) && !flip_polls && !d.fence);
        break;
    case 26: case 27:
        // Older drivers only sample the ordinary status register.
        assert(nd2_read(&d, STATUS, 4) == ND2_GPU_FLIP && !flip_polls);
        nd2_frame_end(&d);
        break;
    case 28: case 29:
        d.display_clock = NULL;
        assert(!nd2_read(&d, POLL, 4) && !d.fence->polled && !flip_polls);
        nd2_frame_end(&d);
        break;
    case 14: case 15:
        // Reading the image status, as XPDM does just before the
        // switch, must complete both copies without presenting early.
        d.sync_status = true;
        assert(!nd2_read(&d, STATUS, 4) && !d.fence && frame_events == 3 && !delivered);
        nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, XPDM_HEAP);
        assert(!nd2_read(&d, STATUS, 4) && delivered == 1);
        break;
    case 12: case 13:
        // Even a deliberately busy Metal command must be committed
        // (or replayed) before a deterministic read returns idle.
        d.sync_status = true;
        assert(!nd2_read(&d, STATUS, 4) && !d.fence && delivered == 1);
        assert(!nd2_read(&d, STATUS, 4) && delivered == 1);
        break;
    case 10: case 11: {
        assert(nd2_read(&d, STATUS, 4) == ND2_GPU_FLIP && !frame_events);
        d.fence->busy = rs8_metal_busy;
        uint64_t start = now();
        while (nd2_read(&d, STATUS, 4)) {
            assert(now() - start < 5000000000ull && !frame_events);
        }
        assert(!rs8_metal_busy() && !nd2_read(&d, STATUS, 4));
        break;
    }
    case 0: case 1: assert(nd2_scanout(&d)); break;
    case 2: assert(nd2_read(&d, ND2_BASE + Z + W * 32, 2) == cpu[ND2_GPU_WORDS + 16 * ND2_GPU_PITCH]); break;
    case 3: nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, 0); break;
    case 4: nd2_write(&d, ND2_CONTROL + 0x18, 4, 2); break;
    case 5: assert(nd2_copy_forward(&d, ND2_BASE, (uint8_t *)d.pixels + Z + W * 32, 4));
            assert(d.pixels[0] == d.pixels[(Z + W * 32) / 4]); break;
    case 6: nd2_write(&d, ND2_BASE + Z, 2, 0x4567);
            assert(nd2_read(&d, ND2_BASE + Z, 2) == 0x4567);
            nd2_write(&d, ND2_BASE + Z, 2, 0xffff); break;
    case 7: nd2_sync(&d); break;
    case 8: // Visible transfers are rejected even while the GPU owns its source.
        image.base = d.scan_base;
        memcpy(input, &image, sizeof image);
        assert(v2_readback(&d, image.code, NULL, 1) == ND2_INVALID && d.fence);
        // A third valid request must see both earlier writes first.
        memcpy(input, &depth, sizeof depth);
        assert(v2_readback(&d, XPDM_Z, NULL, 1) == ND2_OK && !d.fence);
        break;
    case 9:
        nd2_destroy(&d);
        assert(!rs8_pending() && !rs8_metal_complete() && !rs8_owner && frame_events == 3 && !delivered);
        free(cpu);
        free(input);
        return;
    }
    assert(!d.fence && !rs8_pending() && !rs8_metal_complete());
    assert(frame_events == (mode == 3 ? 311u : mode < 3 || mode >= 10 ? 31u : 3u));
    assert(delivered == (mode == 3 ? 2u : mode < 3 || mode >= 10 ? 1u : 0u));
    if (mode <= 3)
        assert(nd2_read(&d, ND2_CONTROL + ND2_SWAP_HISTORY, 4) == (wide ? 0u : mode == 3 ? 0x30u : 3u));
    if (delivered) {
        uint32_t c = ref.view[0].color[16 * ND2_GPU_PITCH];
        uint32_t expected = wide ? ref.view[0].xrgb[16 * ND2_GPU_PITCH] :
            (((c >> 11) * 33 >> 2) << 16) | ((((c >> 5) & 63) * 65 >> 4) << 8) | ((c & 31) * 33 >> 2);
        assert(first_color == expected && !d.dirty);
        nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, d.scan_base);
        nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, 1);
        assert(delivered == (mode == 3 ? 2u : 1u) && !d.dirty);
    }
    assert(d.written >= Z + W * H * 2 && !d.texture_epoch);
    assert(!memcmp(d.gpu, cpu, ND2_GPU_BYTES) && rs8_stats.replays == replays + late_error);
    const uint8_t *color = wide ? (uint8_t *)ref.view[0].xrgb : (uint8_t *)cpu;
    for (unsigned y = 0; y < H; ++y) {
        assert(!memcmp((uint8_t *)d.pixels + XPDM_HEAP + y * W * bytes,
                       color + y * ND2_GPU_PITCH * bytes, W * bytes));
        assert(!memcmp((uint8_t *)d.pixels + Z + y * W * 2,
                       cpu + ND2_GPU_WORDS + y * ND2_GPU_PITCH, W * 2));
    }
    late_error = false;
    nd2_destroy(&d);
    free(cpu);
    free(input);
}

enum SampleTest {
    AA_SYNC, AA_POLL, AA_REPLAY, AA_MASK, AA_REJECT_SECOND, AA_OFFSCREEN,
    AA_REJECT_FIRST, AA_REJECT_LAST,
    // The remaining cases force a slow GPU across multiple core calls.
    AA_CARRY, AA_STOP, AA_DETERMINISTIC, AA_CARRY_MASK, AA_READ, AA_TESTS
};

// Keep the GPU busy across calls, even on a fast device. Every extension
// needs another blocking poll. No ordinary status read grants more time.
static void pending_samples(ND2 *d, enum SampleTest mode)
{
    const uint32_t poll = ND2_CONTROL + ND2_FLIP_POLL;
    d->fence->busy = hold_pass;
    if (mode == AA_DETERMINISTIC) {
        d->sync_status = true;
        assert(!nd2_read(d, poll, 4) && !flip_polls && !d->fence);
        return;
    }
    for (unsigned i = 0; i < flip_passes; ++i) {
        assert(d->fence && !d->fence->polled && d->fence->carried == i);
        assert(nd2_read(d, poll, 4) == ND2_GPU_FLIP);
        nd2_frame_end(d);
        assert(d->fence && !delivered && !frame_events && !d->written);
        assert(!nd2_scanout(d)[16 * 640 + 32]);
        nd2_frame_begin(d);
        assert(d->fence && !d->fence->polled && flip_polls == i + 1);
        if (mode == AA_STOP) {
            assert(nd2_read(d, ND2_CONTROL + ND2_GPU_STATE, 4) == ND2_GPU_FLIP);
            assert(!d->fence->polled && flip_polls == i + 1);
            break;
        }
        if (mode == AA_READ) {
            nd2_read(d, ND2_BASE + XPDM_HEAP, 4);
            assert(!d->fence);
            return;
        }
    }
    if (mode != AA_STOP) assert(nd2_read(d, poll, 4) == ND2_GPU_FLIP);
    nd2_frame_end(d);
    assert(!d->fence);
}

// The sample planes are private until a single, validated STORE resolves
// them. A page flip can race an error, a guest wait or the frame boundary.
static void sample_frame(unsigned n, bool wide, bool packed, enum SampleTest mode)
{
    enum { W = 640, H = 480, C = 2 * XPDM_HEAP, Z = 6 * XPDM_HEAP };
    unsigned bytes = wide ? 4 : 2, zbytes = packed ? 4 : 2;
    ND2 d;
    uint8_t *input = calloc(1, MESH8_DATA);
    uint16_t *cpu = calloc(n, ND2_GPU_BYTES);
    assert(cpu && input && nd2_create(&d, mesh_page, input) && d.output);
    d.state.active = wide ? ND2_XRGB : ND2_RGB565;
    d.state.address = 0x100000;
    d.gpu_finish = rs8_flush;
    d.gpu_samples = d.gpu_capacity = n;
    if (n == 9) {
        d.banks9 = calloc(1, sizeof *d.banks9);
        assert(d.banks9);
    }
    d.gpu_used = true;
    d.display_event = frame_event;
    d.present = present_frame;
    d.present_context = &d;
    d.display_clock = flip_clock;
    delivered = frame_events = flip_polls = 0;
    RS8Packet q = {.op = RS8_DRAW | (packed ? RS8_D24S8 : 0),
        .version = wide ? RS8_VERSION_XRGB : RS8_VERSION,
        .cards = 1, .size = sizeof q, .width = W, .height = H, .count = 2, .fvf = 0x44,
        .style = {.z = 1, .write_z = 1, .compare_z = 8, .cull = 1, .shade = 2,
                  .stage = {.color = 1, .alpha = 1}}};
    RS8Target ref, test;
    d.gpu = cpu;
    assert(rs8_target(&ref, NULL, 1, &d, &q));
    d.gpu = calloc(n, ND2_GPU_BYTES);
    assert(d.gpu && rs8_target(&test, NULL, 1, &d, &q));
    unsigned mask = (mode == AA_MASK || mode == AA_CARRY_MASK) ? (1u << (n-1)) : (1u << n) - 1;
    ref.aa = test.aa = sample_bits8(n, mask);
    RS8Vertex v[6];
    quad(v, 1.375f, 16.125f, 87.5f, 33.25f, 1);
    for (int i = 0; i < 6; ++i) {
        v[i].diffuse = i < 3 ? 0xff006030 : 0xff603010;
        v[i].z = .25f;
    }
    rs8_triangle(&ref, v);
    rs8_triangle(&ref, v+3);
    uint64_t replays = rs8_stats.replays;
    assert(rs8_enqueue(&test, v));
    late_error = mode == AA_REPLAY;
    reject_sample = mode == AA_REJECT_FIRST ? 1 : mode == AA_REJECT_SECOND ? 2 :
                    mode == AA_REJECT_LAST ? n : 0;
    assert(rs8_submit_end(&d));
    if (mode == AA_REJECT_FIRST) {
        // A failed initial submission drains all remaining samples.
        assert(!d.fence && !rs8_pending() && !reject_sample);
        assert(rs8_stats.replays == replays + 1 && !memcmp(cpu, d.gpu, n * ND2_GPU_BYTES));
        nd2_destroy(&d);
        free(cpu);
        free(input);
        return;
    }
    assert(d.fence && rs8_pending());
    XpdmSamples m = {{packed ? XPDM_VERSION_AA_D24S8 : XPDM_VERSION_AA, sizeof m,
        XPDM_STORE, wide ? XPDM_XRGB : XPDM_565, XPDM_HEAP, W*bytes,
        Z, W*zbytes, W, H}, n, C, H, mode != AA_OFFSCREEN};
    // A rejected alias must neither bind an image nor consume the fence.
    m.color = XPDM_HEAP;
    memcpy(input, &m, sizeof m);
    assert(v2_readback(&d, XPDM_STORE, NULL, 1) == ND2_INVALID && d.fence && !d.fence->image);
    m.color = C;
    memcpy(input, &m, sizeof m);
    assert(v2_readback(&d, XPDM_STORE, NULL, 1) == ND2_OK);
    memset(input, 0xff, sizeof m);
    if (mode == AA_OFFSCREEN) {
        assert(!frame_events && !d.fence && !delivered);
    } else {
        assert(d.fence && d.fence->image && !frame_events && !d.written);
        nd2_write(&d, ND2_CONTROL + ND2_SCAN, 4, XPDM_HEAP);
        assert(d.fence->flipped && !delivered && !d.written);
        flip_passes = __builtin_popcount(mask);
        assert(d.fence->extra_passes + 1u == flip_passes);
        if (mode == AA_SYNC) nd2_sync(&d);
        else if (mode >= AA_CARRY) pending_samples(&d, mode);
        else {
            unsigned polls = 0;
            while (nd2_read(&d, ND2_CONTROL + ND2_FLIP_POLL, 4)) {
                assert(!d.written && !frame_events && !delivered && ++polls < 10000000);
                if (!(polls & 255)) nanosleep(&(struct timespec){.tv_nsec=10000}, NULL);
            }
            assert(flip_polls == polls);
        }
        flip_passes = 1;
        assert(delivered == 1 && frame_events == 31);
    }
    late_error = false;
    assert(!reject_sample && !d.fence && !rs8_pending() && !memcmp(cpu, d.gpu, n * ND2_GPU_BYTES));
    assert(rs8_stats.replays == replays + (mode == AA_REPLAY ? n : (mode == AA_REJECT_SECOND || mode == AA_REJECT_LAST)));
    uint8_t *ram = (uint8_t *)d.pixels;
    uint8_t *rgb = (uint8_t *)cpu + (wide ? ND2_GPU_WORDS * 4 : 0);
    if (wide && n == 9 && mask == 256) {
        // At this interior point only tap 8 carries colour. One
        // channel is 96 on either face, so the two resolves must
        // produce 10 and 11 respectively, even after a delayed flip.
        unsigned at = 20*ND2_GPU_PITCH + 20;
        unsigned tap = ((uint32_t *)(rgb + 8*ND2_GPU_BYTES))[at];
        unsigned shift = (tap & 0xff0000) ? 16 : 8;
        assert(((tap >> shift) & 255) == 96);
        unsigned pixel = ((uint32_t *)(ram + XPDM_HEAP))[20*W + 20];
        assert(((pixel >> shift) & 255) == (rs8_legacy_profile ? 10u : 11u));
    }
    uint8_t *depth = (uint8_t *)cpu + (packed ? (wide ? 0 : ND2_GPU_WORDS * 4) : ND2_GPU_WORDS * 2);
    for (unsigned y = 0; y < H; ++y) {
        uint32_t resolved[W];
        uint8_t *row = rgb + y*ND2_GPU_PITCH*bytes;
        rs8_resolve_row(resolved, row, W, bytes, n);
        assert(!memcmp(resolved, ram + XPDM_HEAP + y*W*bytes, W*bytes));
        for (unsigned i = 0; i < n; ++i) {
            uint8_t *mem = n < 9 || i < 3 ? ram : d.banks9->data[i/3 - 1];
            unsigned j = n < 9 ? i : i % 3;
            assert(!memcmp(row + i*ND2_GPU_BYTES, mem + C + (j*H+y)*W*bytes, W*bytes));
            assert(!memcmp(depth + i*ND2_GPU_BYTES + y*ND2_GPU_PITCH*zbytes,
                           mem + Z + (j*H+y)*W*zbytes, W*zbytes));
        }
    }
    nd2_destroy(&d);
    free(cpu);
    free(input);
}
