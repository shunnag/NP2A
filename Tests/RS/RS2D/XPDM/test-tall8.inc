// The old 768-row boundary cuts through a 1024-square texture. A
// power-of-two height must not let any colour row alias the Z plane.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void check_square_target(ND2 *d, unsigned side, unsigned capacity, ND2Layout layout)
{
    const unsigned W = side, H = side, N = W * H, RGB = XPDM_HEAP, Z = XPDM_BYTES - 4*N;
    assert(xpdm_float_rows(RGB, W*8, W, H, 8, H));
    assert(!xpdm_float_rows(RGB, W*8, W, H, 8, 768));
    assert(!xpdm_float_rows(RGB, W*8, W, H+1, 8, H+1));
    assert(!xpdm_float_rows(RGB, W*8, W, ~0u, 8, ~0u));
    uint16_t *old = d->gpu;
    ND2State state = d->state;
    d->state.mode = d->scan_base = 0;
    d->state.active = ND2_XRGB;
    RS8Packet q = {.size=sizeof q, .cards=1, .version=RS8_VERSION_XRGB, .width=W, .height=H,
                   .right=W, .bottom=H, .clear=3, .background=0xffff00ff, .clear_z=0x3f800000};
    XpdmTarget t = {XPDM_VERSION, sizeof t, 0, XPDM_XRGB, RGB, W*4, Z, W*2, W, H};
    assert(!d->gpu_capacity && d->gpu_layout == ND2_GPU_STANDARD && !d->gpu_samples);
    assert(!nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_TALL_TARGETS));
    assert(nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_INDEX32));
    d->gpu = NULL;
    assert(!nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_INDEX32));
    d->gpu = old;
    assert(!nd2_features6(UINT32_MAX, ND2_TALL_TARGETS));
    assert(!nd2_features6(ND2_FEATURE_TAG5 | 65535u, ND2_TALL_TARGETS));
    assert(issue8(d, &q, RS8_CLEAR) == ND2_INVALID);
    assert(target_request(d, XPDM_BIND, t) == ND2_INVALID);
    d->gpu = calloc(capacity, ND2_GPU_BYTES);
    assert(d->gpu);
    d->gpu_capacity = capacity - 1;
    assert(!nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_LARGE_TARGETS));
    assert(issue8(d, &q, RS8_CLEAR) == ND2_INVALID);
    assert(target_request(d, XPDM_BIND, t) == ND2_INVALID);
    d->gpu_capacity = capacity;
    assert(!!nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_LARGE_TARGETS) ==
           (layout == ND2_GPU_LARGE));
    nd2_write(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4, 0);
    assert(nd2_features6(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES6, 4), ND2_TALL_TARGETS));
    d->state.active = 1;
    d->state.mode = 2;
    assert(issue8(d, &q, RS8_CLEAR) == ND2_INVALID);
    assert(target_request(d, XPDM_BIND, t) == ND2_INVALID);
    d->state.mode = 0;
    for (unsigned i = 0; i < 4; ++i) {
        bool wide = i & 1, packed = i & 2;
        unsigned cb = wide ? 4 : 2, zb = packed ? 4 : 2;
        unsigned clear = RS8_CLEAR | (packed ? RS8_D24S8 : 0);
        d->state.active = wide ? ND2_XRGB : ND2_RGB565;
        q.version = wide ? RS8_VERSION_XRGB : RS8_VERSION;
        t.version = packed ? XPDM_VERSION_D24S8 : XPDM_VERSION;
        t.format = wide ? XPDM_XRGB : XPDM_565;
        t.pitch = cb*W;
        t.z_pitch = zb*W;
        t.depth = XPDM_BYTES - zb*N;
        q.clear = packed ? 7 : 3;
        q.clear_stencil = packed ? 0x93 : 0;
        q.top = 767;
        assert(issue8(d, &q, clear) == ND2_INVALID);
        q.top = 0;
        assert(issue8(d, &q, clear | RS8_AA2) == ND2_INVALID);
        q.bottom = ++q.height;
        assert(issue8(d, &q, clear) == ND2_INVALID);
        q.bottom = --q.height;
        assert(d->gpu_layout == ND2_GPU_STANDARD);
        XpdmTarget bad = t;
        bad.height++;
        assert(target_request(d, XPDM_BIND, bad) == ND2_INVALID);
        bad = t;
        bad.depth += 4;
        assert(target_request(d, XPDM_BIND, bad) == ND2_INVALID);
        bad.depth = t.base + cb*N - 4;
        assert(target_request(d, XPDM_BIND, bad) == ND2_INVALID);
        bad = t;
        bad.base = 0;
        assert(target_request(d, XPDM_BIND, bad) == ND2_INVALID);
        uint8_t *rgb = (uint8_t *)d->pixels + t.base, *z = (uint8_t *)d->pixels + t.depth;
        memset(rgb, 0xcd, cb*N + 4);
        memset(z-4, 0x36, zb*N + 4);
        memset(d->gpu, 0xa5, capacity*ND2_GPU_BYTES);
        assert(target_request(d, XPDM_BIND, t) == ND2_OK);
        assert(d->gpu_layout == layout && !d->gpu_samples);
        q.left = 1;
        q.top = 767;
        assert(issue8(d, &q, clear) == ND2_OK);
        memset(rgb, 0, cb*N);
        memset(z, 0, zb*N);
        bad = t;
        bad.width = 1024;
        bad.pitch = cb*bad.width;
        bad.z_pitch = zb*bad.width;
        bad.height = 768;
        assert(target_request(d, XPDM_STORE, bad) == ND2_INVALID);
        assert(!*rgb && !*z);
        assert(target_request(d, XPDM_STORE, t) == ND2_OK);
        CopyRequest r = {t.version, sizeof r, XPDM_Z, 1, t.depth, t.z_pitch, W, H};
        memset(z, 0, zb*N);
        assert(issue(d, r.code, &r) == ND2_OK);
        r = (CopyRequest){XPDM_VERSION, sizeof r, t.format, 1, t.base, t.pitch, W, H};
        memset(rgb, 0, cb*N);
        assert(issue(d, r.code, &r) == ND2_OK);
        for (unsigned j = 0; j < N; ++j) {
            bool hit = j/W >= 767 && j%W;
            if (wide) assert(((uint32_t *)rgb)[j] == (hit ? 0xff00ff : 0xcdcdcdcdu));
            else assert(((uint16_t *)rgb)[j] == (hit ? 0xf81f : 0xcdcd));
            if (packed) assert(((uint32_t *)z)[j] == (hit ? 0xffffff93u : 0x36363636));
            else assert(((uint16_t *)z)[j] == (hit ? 0xffff : 0x3636));
        }
        assert(rgb[cb*N] == 0xcd && z[-1] == 0x36);
        for (unsigned j = 8*N; j < capacity*ND2_GPU_BYTES; ++j) assert(((uint8_t *)d->gpu)[j] == 0xa5);
        q.top = q.left = 0;
        assert(target_request(d, XPDM_BIND, bad) == ND2_OK && d->gpu_layout == ND2_GPU_STANDARD);
        assert(issue(d, r.code, &r) == ND2_INVALID);
        if (side == 2048) {
            bad.z_pitch = t.z_pitch;
            assert(target_request(d, XPDM_BIND, bad) == ND2_OK);
            assert(target_request(d, XPDM_STORE, bad) == ND2_OK);
        }
    }
    free(d->gpu);
    d->gpu = old;
    d->gpu_capacity = 0;
    d->state = state;
}

static void check_tall_targets(ND2 *d)
{
    check_square_target(d, 1024, 2, ND2_GPU_TALL);
    check_square_target(d, 2048, 6, ND2_GPU_LARGE);
    puts("RS-GPU: 1024/2048-square RGB565/XRGB with D16/D24S8, boundary rows, readback and layout transitions OK");
}
