// The switch command spans two guest pages. Surface rows leave guard
// bytes behind them. Check all destinations before moving either plane.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static unsigned target_request(ND2 *d, DWORD op, XpdmTarget t)
{
    Machine *m = d->context;
    t.code = op;
    memcpy((BYTE *)m->pages + ND2_PAGE - 11, &t, sizeof t);
    nd2_write(d, ND2_CONTROL + 0x34, 4, 0x5000 - 11);
    nd2_write(d, ND2_CONTROL + 0x38, 4, op);
    return nd2_read(d, ND2_CONTROL + 0x3c, 4);
}

// Only a complete RGB565 colour surface at the current scan base
// may be shared. Depth must remain outside the displayed colour page.
static void front_exchange(ND2 *d)
{
    assert(nd2_features(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES, 4), ND2_FRONT_565));
    BYTE *mem = (BYTE *)d->pixels;
    for (unsigned page = 0; page < 2; ++page) for (unsigned mode = 0; mode < 3; ++mode) {
        d->state.active = ND2_RGB565;
        d->state.mode = mode;
        d->scan_base = page ? XPDM_HEAP : 0;
        unsigned w, h;
        assert(nd2_geometry(d, &w, &h));
        XpdmTarget t = {XPDM_VERSION_FRONT565, sizeof t, 0, XPDM_565, d->scan_base, w*2,
                        2*XPDM_HEAP, w*2, w, h};
        memset(mem + t.base, 0x12, w*h*2);
        memset(mem + t.depth, 0x34, w*h*2);
        memset(mem + (page ? 0 : XPDM_HEAP), 0x56, w*h*2);
        d->dirty = false;
        d->composited = true;
        assert(target_request(d, XPDM_BIND, t) == ND2_OK && !d->dirty);
        unsigned last = (h-1)*ND2_GPU_PITCH+w-1;
        assert(d->gpu[0] == 0x1212 && d->gpu[last] == 0x1212);
        assert(d->gpu[ND2_GPU_WORDS] == 0x3434 && d->gpu[ND2_GPU_WORDS+last] == 0x3434);
        d->gpu[0] = d->gpu[last] = 0x7878;
        d->gpu[ND2_GPU_WORDS+last] = 0x9a9a;
        for (unsigned op = 0; op < 2; ++op) {
            DWORD code = op ? XPDM_BIND : XPDM_STORE;
            XpdmTarget bad = t;
            bad.version = XPDM_VERSION;
            assert(target_request(d, code, bad) == ND2_INVALID);
            bad = t;
            bad.base = page ? 0 : XPDM_HEAP;
            assert(target_request(d, code, bad) == ND2_INVALID);
            bad.base = t.base + 4;
            assert(target_request(d, code, bad) == ND2_INVALID);
            bad = t;
            bad.pitch += 4;
            assert(target_request(d, code, bad) == ND2_INVALID);
            bad = t;
            bad.width -= 2;
            assert(target_request(d, code, bad) == ND2_INVALID);
            bad = t;
            bad.height--;
            assert(target_request(d, code, bad) == ND2_INVALID);
            bad = t;
            bad.depth = t.base + 4;
            assert(target_request(d, code, bad) == ND2_INVALID);
            bad = t;
            bad.format = XPDM_XRGB;
            bad.pitch = w*4;
            d->state.active = ND2_XRGB;
            assert(target_request(d, code, bad) == ND2_INVALID);
            d->state.active = ND2_RGB565;
        }
        CopyRequest q = {t.version, sizeof q, XPDM_565, 1, t.base, t.pitch, w, h};
        assert(issue(d, XPDM_565, &q) == ND2_INVALID);
        assert(!d->dirty && d->composited && d->gpu[0] == 0x7878 && mem[t.base] == 0x12);
        assert(target_request(d, XPDM_STORE, t) == ND2_OK);
        assert(d->dirty && !d->composited && d->scan_base == t.base);
        assert(mem[t.base] == 0x78 && mem[t.base + w*h*2-1] == 0x78);
        assert(mem[t.depth + w*h*2-1] == 0x9a && mem[page ? 0 : XPDM_HEAP] == 0x56);
    }
    puts("RS-GPU: whole visible RGB565 page access, both scan bases and isolated Z OK");
}

// A four-byte page includes destination alpha, even when scanout ignores
// it. A bound depth plane is either D16 or explicitly packed D24S8.
static void front32_exchange(ND2 *d)
{
    assert(nd2_features5(nd2_read(d, ND2_CONTROL + ND2_GPU_FEATURES5, 4), ND2_FRONT_8888));
    assert(!nd2_features5(ND2_FEATURE_TAG5 | (ND2_FRONT_8888 - 1), ND2_FRONT_8888));
    DWORD *mem = d->pixels;
    for (unsigned page = 0; page < 2; ++page) for (unsigned mode = 0; mode < 3; ++mode)
    for (unsigned z = 0; z <= 4; z += 2) {
        d->state.active = ND2_XRGB;
        d->state.mode = mode;
        d->scan_base = page ? XPDM_HEAP : 0;
        unsigned w, h;
        assert(nd2_geometry(d, &w, &h));
        XpdmTarget t = {z == 4 ? XPDM_VERSION_FRONT8888_D24S8 : XPDM_VERSION_FRONT8888,
                        sizeof t, 0, XPDM_XRGB, d->scan_base, w*4, z ? 2*XPDM_HEAP : 0, w*z, w, h};
        DWORD *color = mem + t.base / 4, *back = mem + (page ? 0 : XPDM_HEAP / 4);
        DWORD *gpu = (DWORD *)d->gpu + ND2_GPU_WORDS, *packed = (DWORD *)d->gpu;
        uint16_t *short_z = d->gpu + ND2_GPU_WORDS;
        unsigned n = w*h-1, last = (h-1)*ND2_GPU_PITCH+w-1;
        color[0] = color[n] = 0x326598ab;
        back[0] = back[n] = 0x19573351;
        memset(mem + 2*XPDM_HEAP/4, 0x23, w*h*4);
        if (z == 4) mem[t.depth/4 + n] = 0x98765432;
        d->dirty = false;
        d->composited = true;
        assert(target_request(d, XPDM_BIND, t) == ND2_OK && !d->dirty);
        assert(gpu[0] == 0x326598ab && gpu[last] == 0x326598ab);
        if (z == 4) assert(packed[last] == 0x98765432);
        if (z == 2) assert(short_z[last] == 0x2323);
        gpu[0] = gpu[last] = 0xcdae5405;
        if (z == 4) packed[last] = 0x7123fecd;
        if (z == 2) short_z[last] = 0xab89;
        for (unsigned op = 0; op < 2; ++op) {
            DWORD code = op ? XPDM_BIND : XPDM_STORE;
#define INVALID_FRONT(field, value) do { XpdmTarget b = t; b.field = (value); \
    assert(target_request(d, code, b) == ND2_INVALID); } while (0)
            INVALID_FRONT(version, z == 4 ? XPDM_VERSION_D24S8 : XPDM_VERSION);
            INVALID_FRONT(version, XPDM_VERSION_FRONT565);
            INVALID_FRONT(base, page ? 0 : XPDM_HEAP);
            INVALID_FRONT(base, t.base + 4);
            INVALID_FRONT(pitch, w * 4 + 4);
            INVALID_FRONT(width, w - 1);
            INVALID_FRONT(height, h - 1);
            INVALID_FRONT(format, XPDM_565);
            INVALID_FRONT(depth, t.base + 4);
            if (z) INVALID_FRONT(depth, 0);
            else INVALID_FRONT(version, XPDM_VERSION_FRONT8888_D24S8);
            INVALID_FRONT(z_pitch, z ? w * z - 4 : w * 2);
            d->state.active = ND2_RGB565;
            assert(target_request(d, code, t) == ND2_INVALID);
            d->state.active = ND2_XRGB;
#undef INVALID_FRONT
        }
        CopyRequest q = {t.version, sizeof q, XPDM_XRGB, 1, t.base, t.pitch, w, h};
        assert(issue(d, XPDM_XRGB, &q) == ND2_INVALID);
        assert(!d->dirty && d->composited && color[0] == 0x326598ab && gpu[0] == 0xcdae5405);
        assert(target_request(d, XPDM_STORE, t) == ND2_OK);
        assert(d->dirty && !d->composited && d->scan_base == t.base);
        assert(color[0] == 0xcdae5405 && color[n] == 0xcdae5405);
        assert(back[0] == 0x19573351 && back[n] == 0x19573351);
        if (z == 4) assert(mem[t.depth/4 + n] == 0x7123fecd);
        if (z == 2) assert(((uint16_t *)(mem + t.depth/4))[n] == 0xab89);
        if (!z) assert(mem[2*XPDM_HEAP/4 + n] == 0x23232323);
    }
    puts("RS-GPU: whole visible 32-bit pages, alpha, D16 and D24S8 OK");
}

static void masked_clear32(ND2 *d)
{
    RS8Packet q = {.size = sizeof q, .version = RS8_VERSION_XRGB, .cards = 1,
                   .width = 8, .height = 4, .left = 2, .right = 3, .bottom = 1,
                   .background = 0xbabe6720, .clear_stencil = 0xb6, .clear_z = 0x3f800000};
    unsigned op = RS8_CLEAR | RS8_ARGB | RS8_D24S8;
    d->state.active = ND2_XRGB;
    d->scan_base = 0;
    uint32_t *z = (uint32_t *)d->gpu, *p = z + ND2_GPU_WORDS;
    p[1] = p[3] = 0x778899aa;
    z[1] = z[3] = 0xaabbccff;
    for (unsigned c = 0; c < 16; ++c) for (unsigned s = 0; s < 256; ++s) {
        p[2] = 0x12345678;
        z[2] = 0x2961444d;
        q.clear = rs8_glide_clear(7, c, s);
        assert(issue8(d, &q, op) == ND2_OK);
        unsigned expected = (c & 1 ? 0xbe0000 : 0x340000) | (c & 2 ? 0x6700 : 0x5600) |
                            (c & 4 ? 0x20 : 0x78) | (c & 8 ? 0xba000000 : 0x12000000);
        assert(p[2] == expected && z[2] == (0xffffff00 | (0xb6 & s) | (0x4d & ~s)));
    }
    assert(p[1] == 0x778899aa && p[3] == p[1] && z[1] == 0xaabbccff && z[3] == z[1]);
    q.clear = rs8_glide_clear(1, 10, 0);
    assert(q.clear > 7 && issue8(d, &q, RS8_CLEAR) == ND2_INVALID);
    assert(issue8(d, &q, op | RS8_SRGB_WRITE) == ND2_INVALID);
    for (unsigned bit = 16; bit < 32; ++bit) {
        q.clear ^= 1u << bit;
        assert(issue8(d, &q, op) == ND2_INVALID);
        q.clear ^= 1u << bit;
    }
    q.clear |= 8;
    assert(issue8(d, &q, op) == ND2_INVALID);
    assert(p[2] == q.background && z[2] == 0xffffffb6);
    q.left = 0;
    q.width = q.right = ND2_GPU_PITCH;
    p[0] = p[q.width-1] = 0x5a2bcdef;
    q.clear = rs8_glide_clear(1, 10, 0);
    assert(issue8(d, &q, RS8_CLEAR | RS8_ARGB) == ND2_OK);
    assert(p[0] == 0xba2b67ef && p[q.width-1] == p[0]);
    assert(rs8_glide_clear(1, 15, 0) == 1 && rs8_glide_clear(2, 0, 0) == 2);
    assert(rs8_glide_clear(4, 0, 255) == 4 && !rs8_glide_clear(0, 1, 1) && !rs8_glide_clear(8, 1, 1));
    puts("RS-GPU: all 4096 RGBA/stencil clear masks, full row and clipped rectangle OK");
}

static void target_exchange(ND2 *d)
{
    for (unsigned b = 2; b <= 4; b += 2) {
        d->state.active = b == 2 ? ND2_RGB565 : ND2_XRGB;
        d->state.mode = 2;
        d->scan_base = 0;
        XpdmTarget t = {XPDM_VERSION, sizeof t, 0, b == 2 ? XPDM_565 : XPDM_XRGB,
                        XPDM_HEAP, 60, XPDM_BYTES - 3 * 32, 32, 13, 3};
        BYTE *data = (BYTE *)d->pixels;
        BYTE *color = b == 2 ? (BYTE *)d->gpu : (BYTE *)((DWORD *)d->gpu + ND2_GPU_WORDS);
        uint16_t *depth = d->gpu + ND2_GPU_WORDS;
        memset(data + t.base, 0x65, 180);
        memset(data + t.depth, 0xe2, 96);
        memset(d->gpu, 0x11, ND2_GPU_BYTES);
        d->texture_epoch = 33;
        assert(target_request(d, XPDM_BIND, t) == ND2_OK && d->texture_epoch == 33);
        for (unsigned y = 0; y < t.height; ++y) {
            unsigned k = ND2_GPU_PITCH * y;
            assert(!memcmp(color + k*b, data + t.base + y*t.pitch, t.width*b));
            assert(color[(k+t.width)*b] == 0x11 && depth[k+12] == 0xe2e2 && depth[k+13] == 0x1111);
            memset(color + k*b, 0x34 + y, t.width*b);
            memset(depth + k, 0x76 + y, t.width*2);
        }
        XpdmTarget bad = t;
        bad.depth += 4;
        assert(target_request(d, XPDM_STORE, bad) == ND2_INVALID && data[t.base] == 0x65);
        bad.depth = t.base + 4;
        assert(target_request(d, XPDM_BIND, bad) == ND2_INVALID && color[0] == 0x34);
        bad = t;
        bad.base = 0;
        assert(target_request(d, XPDM_STORE, bad) == ND2_INVALID);
        bad = t;
        bad.format = b == 2 ? XPDM_XRGB : XPDM_565;
        assert(target_request(d, XPDM_BIND, bad) == ND2_INVALID);
        d->scan_base = t.base;
        assert(target_request(d, XPDM_STORE, t) == ND2_INVALID && d->texture_epoch == 33);
        d->scan_base = 0;
        assert(target_request(d, XPDM_STORE, t) == ND2_OK && d->written == XPDM_BYTES && !d->texture_epoch);
        for (unsigned y = 0; y < t.height; ++y) {
            unsigned k = ND2_GPU_PITCH * y;
            assert(!memcmp(color + k*b, data + t.base + y*t.pitch, t.width*b));
            assert(!memcmp(depth + k, data + t.depth + y*t.z_pitch, t.width*2));
            assert(data[t.base+y*t.pitch+t.width*b] == 0x65 && data[t.depth+y*t.z_pitch+t.width*2] == 0xe2);
        }
        t.depth = 0;
        assert(target_request(d, XPDM_BIND, t) == ND2_INVALID);
        t.z_pitch = 0;
        depth[0] = 0x1111;
        assert(target_request(d, XPDM_BIND, t) == ND2_OK && depth[0] == 0x1111);
    }
    puts("RS-GPU: RGB565 and XRGB render-target save and restore, depth and guard rows OK");
}
