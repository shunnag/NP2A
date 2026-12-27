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
