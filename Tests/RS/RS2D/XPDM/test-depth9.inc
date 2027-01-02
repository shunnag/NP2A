// Real packets across two pages. No D3D headers or driver assumed.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void check_stencil_math(void)
{
    for (unsigned i = 0; i <= 0x1000000; ++i) {
        float z = (float)i * 0x1p-24f;
        assert(rs8_z24(z) == (unsigned)((double)z * 16777215 + .5));
        assert(rs8_glide_depth24(z, 1, 0) == (i < 0x1000000 ? i : 0xffffff));
    }
    assert(!rs8_z24(-1.f) && rs8_z24(2.f) == 0xffffff);
    // Each D24 midpoint and the adjacent floats, from both ends.
    // Even if d is representable, 1-d need not be. At d == .5 the
    // midpoint goes to the larger Z, not to the larger distance.
    for (unsigned i = 0; i < 0xffffff; ++i) {
        float mid = (float)((i + .5) / 16777215.);
        float values[] = {nextafterf(mid, 0.f), mid, nextafterf(mid, 1.f)};
        for (unsigned j = 0; j < 3; ++j) {
            float d = values[j];
            assert(rs8_z24(d) == (unsigned)((double)d * 16777215 + .5));
            assert(rs8_plane_depth(d, 0.f, true, true) == (unsigned)((1. - d) * 16777215 + .5));
        }
    }
    assert(rs8_plane_depth(.5f, 0.f, true, true) == 0x800000);
    assert(rs8_plane_depth(.25f, 0x1.2p-26f, true, true) == 0xc00000);
    assert(rs8_plane_depth(.25f, 1.f, true, true) == 0xffffff);
    assert(!rs8_plane_depth(.25f, -1.f, true, true));
    // Two equal largest weights. The exact depth in D24 units is
    // about 12058622.531. Rounding each product can move this sample
    // across the midpoint when the vertices are reordered.
    float a = .5f, b = 0x1p-23f, c = .375f;
    assert(rs8_far24_plane(a, b, c, .375f, .375f, .25f, 0.f) == 12058623);
    assert(rs8_far24_plane(b, a, c, .375f, .375f, .25f, 0.f) == 12058623);
    assert(rs8_far24_plane(c, a, b, .25f, .375f, .375f, 0.f) == 12058623);
    // Each D16 midpoint and its two adjacent floats. A rounded float
    // product can make the lower neighbour pass EQUAL on the next code.
    assert(!rs8_z(NAN) && !rs8_z(-INFINITY) && rs8_z(INFINITY) == 65535);
    for (unsigned i = 0; i < 65535; ++i) {
        float mid = (float)((i + .5) / 65535.);
        float values[] = {nextafterf(mid, 0.f), mid, nextafterf(mid, 1.f)};
        for (unsigned j = 0; j < 3; ++j) {
            float z = values[j];
            assert(rs8_z(z) == (unsigned)((double)z * 65535 + .5));
            assert(rs8_plane_depth(z, 0.f, true, false) == (unsigned)((1. - z) * 65535 + .5));
        }
        assert(rs8_z((float)i / 65535.f) == i);
    }
    assert(rs8_z(1.f) == 65535);
    assert(!rs8_z15(NAN) && !rs8_z15(-INFINITY) && rs8_z15(INFINITY) == 32767);
    for (unsigned i = 0; i < 32767; ++i) {
        float mid = (float)((i + .5) / 32767.);
        float values[] = {nextafterf(mid, 0.f), mid, nextafterf(mid, 1.f)};
        for (unsigned j = 0; j < 3; ++j) {
            float z = values[j];
            assert(rs8_z15(z) == (unsigned)((double)z * 32767 + .5));
            assert(rs8_plane15(z, 0.f, true) == (unsigned)((1. - z) * 32767 + .5));
        }
        assert(rs8_z15((float)i / 32767.f) == i);
    }
    // Exercise every possible D15S1 word. Stencil failure changes only
    // S. Z failure preserves all 15 depth bits, even with writes enabled.
    for (unsigned old = 0; old <= 65535; ++old) {
        unsigned i = old & 1, ref = (old >> 1) & 1;
        unsigned next[] = {i, 0, ref, 1, 0, 1-i, 1-i, 1-i};
        for (unsigned op = 1; op <= 8; ++op) for (unsigned path = 0; path < 3; ++path) {
            RS8Depth9 ds = {1, path ? 8u : 1u, op, op, op, ref, 1, RS8_STENCIL1 | 1};
            RS8DepthResult out = rs8_test_ds(ds, old, 0x1234, path == 1 ? 1 : 8, 1);
            assert(out.value == ((path == 2 ? 0x2468u : old & ~1u) | next[op-1]));
            assert(out.stencil_passed == !!path && out.passed == (path == 2));
        }
        RS8Depth9 ds = {1, 3, 1, 1, 6, i, 1, RS8_STENCIL1};
        RS8DepthResult out = rs8_test_ds(ds, old, old >> 1, 3, 1);
        assert(out.passed && out.value == old);
    }
    // Include nonzero X bits. The operation sees a nibble even for
    // a one-bit write. Test stencil fail, depth fail and pass separately.
    for (unsigned i = 0; i < 256; ++i) {
        unsigned n = i & 15;
        const unsigned want[] = {n, 0, 11, n == 15 ? 15 : n+1, n ? n-1 : 0, 15-n,
                                 (n+1)%16, (n+15)%16};
        for (unsigned op = 1; op <= 8; ++op) for (unsigned w = 0; w <= 15; ++w) {
            for (unsigned path = 0; path < 3; ++path) {
                RS8Depth9 ds = {1, path ? 8u : 1u, path ? 1u : op, path == 1 ? op : 1u,
                                path == 2 ? op : 1u, 0xab, 0xff, 0xf0 | w};
                ds = rs8_stencil4(ds);
                assert(ds.reference == 11 && ds.read_mask == 15 && ds.write_mask == (RS8_STENCIL4 | w));
                RS8DepthResult out = rs8_test_ds(ds, 0x12345600 | i, 0x654321, path == 1 ? 1 : 8, 1);
                unsigned low = (i & ~w) | (want[op-1] & w);
                assert(out.value == ((path == 2 ? 0x65432100 : 0x12345600) | low));
                assert(out.passed == (path == 2));
            }
        }
    }
    for (unsigned i = 0; i < 256; ++i) {
        const unsigned want[] = {i, 0, 91, i == 255 ? 255 : i+1, i ? i-1 : 0, 255-i,
                                 (i+1)%256, (i+255)%256};
        for (unsigned op = 1; op <= 8; ++op)
            assert(rs8_stencil_op(op, i, 91, 255) == want[op-1]);
        for (unsigned j = 0; j < 256; ++j) {
            unsigned a = j & 0x57, b = i & 0x57;
            const bool pass[] = {false, a < b, a == b, a <= b, a > b, a != b, a >= b, true};
            for (unsigned cmp = 1; cmp <= 8; ++cmp) {
                RS8Depth9 ds = {1, cmp, 6, 2, 3, j, 0x57, 0x35};
                RS8DepthResult r = rs8_test_ds(ds, 0x01020300 | i, 0x010202, 2, 1);
                unsigned target = pass[cmp-1] ? j : (255-i);
                unsigned lo = (i & 0xca) | (target & 0x35);
                assert(r.passed == pass[cmp-1]);
                assert(r.value == ((pass[cmp-1] ? 0x01020200 : 0x01020300) | lo));
                r = rs8_test_ds(ds, 0x01020300 | i, 0x010203, 2, 1);
                assert(!r.passed && r.value == (0x01020300 | (pass[cmp-1] ? i & 0xca : lo)));
            }
        }
    }
}

// A bad descriptor must leave RT0, stencil, and all earlier targets alone.
static void check_mrt9(ND2 *d)
{
    Machine *m = d->context;
    enum { start = 3 * XPDM_HEAP, pitch = 40, span = 8 * pitch };
    uint8_t *ram = (uint8_t *)d->pixels + start;
    const unsigned op = RS8_CLEAR | RS8_MRT | RS8_D24S8;
    for (unsigned wide = 0; wide < 2; ++wide) {
        d->state.active = wide ? ND2_XRGB : ND2_RGB565;
        d->state.mode = 2;
        d->scan_base = 0;
        d->texture_epoch = 1;
        memset(ram, 0x8d, 5 * span);
        memset(d->gpu, 0x65, ND2_GPU_BYTES);
        RS8Packet q = {.size=sizeof q, .version=wide ? RS8_VERSION_XRGB : RS8_VERSION,
                       .cards=1, .width=8, .height=8, .clear=7, .left=2, .top=1, .right=7, .bottom=5,
                       .clear_z=0x3f800000, .clear_stencil=0xe5, .background=0x59204080,
                       .clear_targets=0x5000-17};
        uint8_t *page = (uint8_t *)m->pages + ND2_PAGE - 17;
        RS8Targets9 t = {.base=start, .pitch=pitch, .z=start+span, .z_pitch=pitch,
                         .extra={{start+2*span,pitch,0}, {start+3*span,pitch,15},
                                 {start+4*span,pitch,wide ? 16u : 0u}}};
        memcpy(page, &t, sizeof t);
        m->deny = 1;
        assert(issue8(d, &q, op) == ND2_INVALID);
        m->deny = 0;
        assert(issue8(d, &q, RS8_END | RS8_MRT) == ND2_INVALID);
        assert(issue8(d, &q, op | RS8_COUNT_SAMPLES) == ND2_INVALID);
        q.clear = 2;
        assert(issue8(d, &q, op) == ND2_INVALID);
        q.clear = 7;
        // MMIO itself completes a queued flip on a missing clock.
        // Inspect the pre-flip descriptor before dispatch as well.
        RS8Multiple9 view;
        d->swap = (ND2Swap){t.extra[2].base, ND2_RASTER_VALID};
        assert(!rs8_multiple(&view, d, &q, &t, true, NULL, false));
        d->swap = (ND2Swap){0};
        assert(rs8_multiple(&view, d, &q, &t, true, NULL, false) && view.mask == 7);
        for (unsigned i = 0; i < 10; ++i) {
            RS8Targets9 bad = t;
            RS8ColorTarget9 *p = &bad.extra[2];
            switch (i) {
            case 0: p->base = t.base; break;
            case 1: p->base = t.z; break;
            case 2: p->base -= 4; break;
            case 3: p->base = XPDM_BYTES - span + 4; break;
            case 4: p->pitch = 12; break;
            case 5: p->flags = wide ? 32 : 16; break;
            case 6: p->flags = 0x12110; break;
            case 7: p->base = 0; break;
            case 8: bad.z = 0; break;
            case 9: memset(bad.extra, 0, sizeof bad.extra); break;
            default: assert(0);
            }
            memcpy(page, &bad, sizeof bad);
            assert(issue8(d, &q, op) == ND2_INVALID);
            assert(d->scan_base == 0);
        }
        unsigned pos = 1024 + 2;
        uint32_t *depth = (uint32_t *)d->gpu + (wide ? 0 : ND2_GPU_WORDS);
        uint32_t *xrgb = (uint32_t *)d->gpu + ND2_GPU_WORDS;
        assert(depth[pos] == 0x65656565 && d->texture_epoch == 1);
        assert(wide ? xrgb[pos] == 0x65656565 : d->gpu[pos] == 0x6565);
        for (unsigned i = 0; i < 5*span; ++i) assert(ram[i] == 0x8d);
        memcpy(page, &t, sizeof t);
        assert(issue8(d, &q, op) == ND2_OK && !d->texture_epoch && d->written >= start+5*span);
        assert(depth[pos] == 0xffffffe5 && depth[pos-1] == 0x65656565);
        assert(wide ? xrgb[pos] == 0x204080 : d->gpu[pos] == 0x2210);
        for (unsigned k = 0; k < 5; ++k) for (unsigned i = 0; i < span; ++i) {
            unsigned x = (i % pitch) / (wide ? 4 : 2), y = i / pitch;
            unsigned rgb = wide ? (k == 4 ? 0x59204080 : 0x204080) : 0x2210;
            unsigned byte = (rgb >> (8 * (i % (wide ? 4 : 2)))) & 255;
            bool inside = k > 1 && x >= 2 && x < 7 && y >= 1 && y < 5;
            assert(ram[k*span+i] == (inside ? byte : 0x8d));
        }
        if (wide) {
            // sRGB conversion applies to encoded colour targets only.
            // A simultaneous R32F attachment keeps the linear clear value.
            RS8OutputFP9 s = {.targets=t, .formats={0,RS8_R32F}};
            memcpy(page, (uint8_t *)&s + sizeof s.clip, sizeof s - sizeof s.clip);
            assert(issue8(d, &q, op | RS8_SRGB_WRITE | RS8_FLOAT_TARGETS) == ND2_OK);
            RS8Color c = rs8_rgba(q.background);
            assert(xrgb[pos] == (rs8_pack(rs8_srgb_output(c)) & 0xffffff));
            assert(rs8_float_texel(ram + 2*span + pitch + 8, RS8_R32F).x == c.x);
            assert(((uint32_t *)(ram + 3*span + pitch))[2] == xrgb[pos]);
            // Swap R32F and XRGB, then move the only encoded target
            // through every extra slot. RT0 stays in its native heap.
            // Missing slots must not turn into XRGB targets.
            const unsigned mixed = op | RS8_SRGB_WRITE | RS8_FLOAT_TARGETS;
            uint32_t expected = xrgb[pos];
            assert(expected == 0x6389bc && expected != (q.background & 0xffffff));
            for (unsigned k = 0; k < RS8_TARGET_COUNT - 1; ++k) {
                s = (RS8OutputFP9){.targets={.base=start, .pitch=pitch, .z=t.z, .z_pitch=pitch},
                                  .formats={RS8_R32F}};
                s.targets.extra[k] = t.extra[k];
                memcpy(page, (uint8_t *)&s + sizeof s.clip, sizeof s - sizeof s.clip);
                memset(ram, 0x8d, 5*span);
                xrgb[pos] = 0x78563412;
                assert(issue8(d, &q, mixed) == ND2_OK);
                assert(xrgb[pos] == 0x78563412);
                assert(rs8_float_texel(ram + pitch + 8, RS8_R32F).x == c.x);
                for (unsigned i = 0; i < RS8_TARGET_COUNT - 1; ++i) {
                    uint32_t *p = (uint32_t *)(ram + (i+2)*span + pitch);
                    uint32_t alpha = (t.extra[i].flags & 16) ? q.background & 0xff000000u : 0;
                    assert(p[1] == 0x8d8d8d8d && p[7] == 0x8d8d8d8d);
                    assert(p[2] == (i == k ? (expected | alpha) : 0x8d8d8d8d));
                }
                // An old request without the sRGB bit stays linear.
                assert(issue8(d, &q, mixed & ~RS8_SRGB_WRITE) == ND2_OK);
                assert((((uint32_t *)(ram + (k+2)*span + pitch))[2] & 0xffffff) ==
                       (q.background & 0xffffff));
                s.formats[k+1] = RS8_R32F;
                s.targets.extra[k].flags = 15;
                memcpy(page, (uint8_t *)&s + sizeof s.clip, sizeof s - sizeof s.clip);
                memset(ram, 0x8d, 5*span);
                assert(issue8(d, &q, mixed) == ND2_INVALID);
                for (unsigned i = 0; i < 5*span; ++i) assert(ram[i] == 0x8d);
            }
        }
    }
    puts("RS-GPU MRT: disjoint partial clears, bad descriptors and pending scanout OK");
}

static void check_float_targets(ND2 *d)
{
    // Includes all subnormal half words. Encoding quiets signaling NaNs.
    for (unsigned i = 0; i < 65536; ++i) {
        float a = rs8_half(i);
        unsigned word;
        memcpy(&word, &a, 4);
        assert(rs8_pack_half(word) == ((i & 32767) > 0x7c00 ? i | 512u : i));
    }
    assert(!rs8_pack_half(0x33000000u) && rs8_pack_half(0x33000001u) == 1);
    assert(rs8_pack_half(0x3f801000u) == 0x3c00 && rs8_pack_half(0x3f803000u) == 0x3c02);
    assert(rs8_pack_half(0x477ff000u) == 0x7c00);
    Machine *m = d->context;
    enum { start = 3 * XPDM_HEAP, pitch = 132, span = 8 * pitch };
    uint8_t *ram = (uint8_t *)d->pixels + start;
    typedef struct { float x, y, z, rw; uint32_t color; } Vertex;
    const Vertex v[] = {{0,0,.25f,1,0xffff0000}, {8,0,.25f,1,0xffff0000},
                        {0,8,.25f,1,0xffff0000}, {8,8,.25f,1,0xffff0000}};
    for (unsigned wide = 0; wide < 2; ++wide) for (unsigned f = RS8_565; f < RS8_FLOAT_END; ++f) {
        if (f < RS8_A2B10G10R10 && !(wide && f == RS8_565)) continue;
        d->state.active = wide ? ND2_XRGB : ND2_RGB565;
        d->state.mode = 2;
        d->scan_base = 0;
        d->texture_epoch = 1;
        unsigned step = rs8_target_bytes(f), alpha = rs8_target_alpha(f) ? RS8_ARGB : 0;
        unsigned flags = alpha | RS8_D24S8 | RS8_FLOAT_TARGETS;
        memset(ram, 0x8d, 4 * span);
        memset(d->gpu, 0x65, ND2_GPU_BYTES);
        uint32_t *z = (uint32_t *)d->gpu + (wide ? 0 : ND2_GPU_WORDS);
        uint32_t *xrgb = (uint32_t *)d->gpu + ND2_GPU_WORDS;
        RS8Packet q = {.size=sizeof q, .version=wide ? RS8_VERSION_XRGB : RS8_VERSION,
                       .cards=1, .width=8, .height=8, .clear=7, .right=8, .bottom=8,
                       .clear_z=0x3f800000, .clear_stencil=0xe5, .background=0x0000ff00,
                       .clear_targets=0x5000-57};
        RS8OutputFP9 s = {.clip.state={.output={.channels=17}, .depth={.d24s8=1}},
                          .targets={.base=start, .pitch=pitch, .z=start+span, .z_pitch=40,
                             .extra={{start+2*span,pitch,alpha ? 16u : 0u}}},
                          .formats={f,f}};
        uint8_t *state = (uint8_t *)m->pages + ND2_PAGE - 57;
        for (unsigned i = 0; i < 7; ++i) {
            RS8OutputFP9 bad = s;
            if (!i) bad.formats[0] = RS8_FLOAT_END;
            if (i == 1) bad.targets.extra[0].base = start+span-4;
            if (i == 2) bad.targets.pitch = 8*step-4;
            if (i == 3) {
                bad.formats[1] = RS8_ABGR32F;
                bad.targets.extra[0].pitch = 8*16-4;
                bad.targets.extra[0].flags = 16;
            }
            if (i == 4) bad.targets.extra[0].flags ^= 16;
            if (i == 5) bad.targets.extra[0].base = XPDM_BYTES-span+4;
            if (i == 6) bad.targets.base = 0;
            memcpy(state, (uint8_t *)&bad + sizeof s.clip, sizeof s - sizeof s.clip);
            assert(issue8(d, &q, RS8_CLEAR | RS8_MRT | flags) == ND2_INVALID);
        }
        memcpy(state, (uint8_t *)&s + sizeof s.clip, sizeof s - sizeof s.clip);
        m->deny = 1;
        assert(issue8(d, &q, RS8_CLEAR | RS8_MRT | flags) == ND2_INVALID);
        m->deny = 0;
        assert(z[0] == 0x65656565 && d->texture_epoch == 1);
        for (unsigned i = 0; i < 4*span; ++i) assert(ram[i] == 0x8d);
        assert(issue8(d, &q, RS8_CLEAR | RS8_MRT | flags) == ND2_OK);
        assert(!d->texture_epoch && z[0] == 0xffffffe5);
        assert(!memcmp(ram, ram + 2*span, span));
        assert(wide ? xrgb[0] == 0x65656565 : d->gpu[0] == 0x6565);
        assert(ram[8*step] == 0x8d && !rs8_texel(ram, f).x);
        XpdmTarget t = {XPDM_VERSION_D24S8, sizeof t, 0, f, start, pitch, start+span, 40, 8, 8};
        assert(target_request(d, XPDM_STORE, t) == ND2_OK);
        z[0] = 0;
        assert(target_request(d, XPDM_BIND, t) == ND2_OK && z[0] == 0xffffffe5);
        assert(!memcmp(ram, ram + 2*span, span));
        RS8Packet clear = q;
        q.output = q.clear_targets;
        q.fvf = 0x44;
        q.vertices = 0x5201;
        q.bytes = sizeof v;
        q.stride = sizeof *v;
        q.primitive = RS8_STRIP;
        q.count = 2;
        q.indices = 0;
        q.style = (RS8Style){.z=1,.write_z=1,.compare_z=2,.shade=2,.cull=1};
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        s.targets.extra[0] = (RS8ColorTarget9){0};
        s.formats[1] = 0;
        memcpy(state, &s, sizeof s);
        assert(issue8(d, &q, RS8_DRAW | RS8_OUTPUT9 | flags) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
            RS8Color c = rs8_texel(ram + y*pitch + x*step, f);
            assert(c.x == 1 && c.y == 1 && c.w == (alpha ? 0 : 1));
        }
        // Exercise both directions at the transport boundary, including
        // the separate integer plane, an inactive slot and row padding.
        for (unsigned primary = 0; primary < 2; ++primary) {
            memset(ram, 0x8d, 4*span);
            memset(d->gpu, 0x65, ND2_GPU_BYTES);
            clear.background = 0xffff0000;
            s.formats[0] = primary ? f : 0;
            s.formats[2] = primary ? 0 : f;
            s.formats[3] = RS8_ABGR32F;
            s.targets.extra[1] = (RS8ColorTarget9){start+2*span, pitch-4, !primary && alpha ? 16u : 0u};
            s.targets.extra[2] = (RS8ColorTarget9){start+3*span, pitch, 16};
            memcpy(state, (uint8_t *)&s + sizeof s.clip, sizeof s - sizeof s.clip);
            unsigned op = RS8_CLEAR | RS8_MRT | RS8_D24S8 | RS8_FLOAT_TARGETS;
            assert(issue8(d, &clear, op | (primary ? alpha : 0)) == ND2_OK);
            assert(z[0] == 0xffffffe5);
            assert(wide ? xrgb[0] == (primary ? 0x65656565 : 0xff0000) :
                          d->gpu[0] == (primary ? 0x6565 : 0xf800));
            for (unsigned y = 0; y < 8; ++y) {
                uint8_t *other = ram + 2*span + y*(pitch-4);
                uint8_t *fp = primary ? ram + y*pitch : other;
                uint8_t *rgba = ram + 3*span + y*pitch;
                assert(rs8_texel(fp+7*step,f).x == 1);
                if (step*8 < (primary ? pitch : pitch-4)) assert(fp[8*step] == 0x8d);
                assert(rs8_float_texel(rgba+7*16,RS8_ABGR32F).x == 1 && rgba[128] == 0x8d);
                if (primary) {
                    assert(wide ? ((uint32_t *)other)[7] == 0xff0000 : ((uint16_t *)other)[7] == 0xf800);
                    assert(other[wide ? 32 : 16] == 0x8d);
                } else assert(ram[y*pitch] == 0x8d);
            }
        }
    }
}

static void check_glide_depth24(ND2 *d)
{
    Machine *m = d->context;
    typedef struct { float x, y, z, rw; uint32_t color; } Vertex;
    Vertex v[] = {{0,0,0,1,0x809a7b31}, {8,0,0,1,0x809a7b31},
                  {0,8,0,1,0x809a7b31}, {8,8,0,1,0x809a7b31}};
    RS8Packet q = {.size=sizeof q, .version=RS8_VERSION_XRGB, .cards=1, .width=8, .height=8,
                   .vertices=0x5201, .bytes=sizeof v, .stride=sizeof *v, .fvf=0x44, .output=0x5000,
                   .primitive=RS8_STRIP, .count=2, .style={.shade=2,.cull=1,.write_z=1,.compare_z=3}};
    RS8OutputDS9 ds = {.output={.channels=31}, .depth={1,8,1,6,3,0x77,255,0x0f}};
    memcpy(m->pages[1], &ds, sizeof ds);
    unsigned draw = RS8_DRAW | RS8_D24S8 | RS8_OUTPUT9 | RS8_ARGB;
    d->state.active = ND2_XRGB;
    d->state.mode = 2;
    d->scan_base = 0;
    uint32_t *depth = (uint32_t *)d->gpu, *color = depth + ND2_GPU_WORDS;
    // Compare the constant independently of the interpolant. On
    // failure INVERT the low stencil nibble, on success REPLACE it.
    static const struct { unsigned mode, bias; float input; unsigned ref, written; } cases[] = {
        {1, 0x10, 0x800000, 0x800010, 0x800010},
        {1, 0xfffffc, 0x400006, 0x400002, 0x400002},
        {1, 0x800000, 0x7fffff, 0, 0},
        {1, 0x7fffff, 0x800001, 0xffffff, 0xffffff},
        {2, 0, .5f, 0x100000, 0x100000},
        {2, 0, .5f + 0x1p-15f, 0x0fffc0, 0x0fffc0},
        {3, 0x123456, 0x654321, 0x123456, 0x654321},
        {4, 0x807060, .25f, 0x807060, 0x200000},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        q.style.z = RS8_GLIDE_Z + cases[i].mode;
        q.style.bias = cases[i].bias;
        for (unsigned j = 0; j < 4; ++j) v[j].z = cases[i].input * 0x1p-24f;
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        for (unsigned fail = 0; fail < 2; ++fail) {
            unsigned old = ((cases[i].ref ^ fail) << 8) | 0xa1;
            for (unsigned k = 0; k < 64; ++k) {
                unsigned p = (k / 8) * ND2_GPU_PITCH + k % 8;
                depth[p] = old;
                color[p] = 0;
            }
            assert(issue8(d, &q, draw) == ND2_OK);
            for (unsigned k = 0; k < 64; ++k) {
                unsigned p = (k / 8) * ND2_GPU_PITCH + k % 8;
                assert(depth[p] == (fail ? old ^ 15 : (cases[i].written << 8) | 0xa7));
                assert(color[p] == (fail ? 0 : v->color));
            }
        }
    }
    assert(issue8(d, &q, draw ^ RS8_ARGB) == ND2_UNSUPPORTED);
    assert(issue8(d, &q, draw ^ RS8_D24S8) == ND2_UNSUPPORTED);
    q.style.bias = 0x1000000;
    assert(issue8(d, &q, draw) == ND2_UNSUPPORTED);
}

// With full blue fog the ordinary SRCCOLOR factor is blue. PREFOG
// must instead use the unfogged red/blue components while retaining
// the fogged source contribution and the independent alpha equation.
static void check_glide_prefog(ND2 *d)
{
    Machine *m = d->context;
    typedef struct { float x, y, z, rw, fog; uint32_t color, secondary; } FogTL;
    FogTL v[4];
    for (unsigned i = 0; i < 4; ++i)
        v[i] = (FogTL){(i&1)*8.f, (i>>1)*8.f, .5f, 1.f, 255.f, 0x73ff0080, 0};
    RS8Packet q = {.size=sizeof q, .version=RS8_VERSION_XRGB, .cards=1, .width=8, .height=8,
                   .vertices=0x5201, .bytes=sizeof v, .stride=sizeof *v, .fvf=0xe4, .output=0x5000,
                   .primitive=RS8_STRIP, .count=2,
                   .style={.shade=2,.cull=1,.blend=1,.source=1,.destination=3,.fog=1,.fog_color=0xff}};
    RS8OutputDS9 ds = {.output={.channels=31 | rs8_alpha_channels(1,2,1)}};
    unsigned op = RS8_DRAW | RS8_OUTPUT9 | RS8_ARGB | RS8_GLIDE_FOG;
    memcpy(m->pages[1], &ds, sizeof ds);
    memcpy(m->pages[1] + 0x201, v, sizeof v);
    uint32_t *color = (uint32_t *)d->gpu + ND2_GPU_WORDS;
    for (unsigned i = 0; i < 4; ++i) {
        q.style.fog = 1 | (i & 1 ? RS8_FOG_PREFOG : 0);
        q.style.source = i & 2 ? 2 : 1;
        for (unsigned j = 0; j < 64; ++j) color[(j/8)*ND2_GPU_PITCH+j%8] = 0x505194ff;
        assert(issue8(d, &q, op) == ND2_OK);
        unsigned expected = i == 1 ? 0x73510080 : i == 3 ? 0x735100ff : 0x730000ff;
        for (unsigned j = 0; j < 64; ++j) assert(color[(j/8)*ND2_GPU_PITCH+j%8] == expected);
    }
    q.style.source = 14;
    assert(issue8(d, &q, op) == ND2_INVALID);
    q.style.source = 1;
    q.style.destination = 2;
    assert(issue8(d, &q, op) == ND2_INVALID);
    q.style.destination = 3;
    q.style.blend = 0;
    ds.output.channels = 31;
    memcpy(m->pages[1], &ds, sizeof ds);
    assert(issue8(d, &q, op) == ND2_INVALID);
    q.style.blend = 1;
    assert(issue8(d, &q, op ^ RS8_ARGB) == ND2_INVALID);
    assert(issue8(d, &q, op ^ RS8_OUTPUT9) == ND2_INVALID);
    ds.output.channels |= rs8_alpha_channels(1,14,1);
    memcpy(m->pages[1], &ds, sizeof ds);
    assert(issue8(d, &q, op) == ND2_INVALID);
}

static void check_d15s1(ND2 *d)
{
    Machine *m = d->context;
    typedef struct { float x, y, z, rw; unsigned color; } Vertex;
    const Vertex v[] = {{0,0,.25f,1,0xffff0000}, {8,0,.25f,1,0xffff0000},
                        {0,8,.25f,1,0xffff0000}, {8,8,.25f,1,0xffff0000}};
    unsigned clear = RS8_CLEAR | RS8_D15S1, draw = RS8_DRAW | RS8_D15S1 | RS8_OUTPUT9;
    for (unsigned wide = 0; wide < 2; ++wide) {
        d->state.active = wide ? ND2_XRGB : ND2_RGB565;
        d->state.mode = 2;
        d->scan_base = 0;
        uint16_t *z = d->gpu + ND2_GPU_WORDS;
        RS8Packet q = {.size=sizeof q, .version=wide ? RS8_VERSION_XRGB : RS8_VERSION,
                       .cards=1, .width=8, .height=8, .clear=7, .right=8, .bottom=8,
                       .clear_z=0x3f800000, .clear_stencil=1, .background=0xff00ff00};
        assert(issue8(d, &q, clear) == ND2_OK && z[0] == 0xffff);
        q.clear_stencil = 2;
        assert(issue8(d, &q, clear) == ND2_INVALID);
        q.left = q.top = 2;
        q.right = q.bottom = 6;
        q.clear = 2;
        q.clear_z = 0x3f000000;
        assert(issue8(d, &q, clear | RS8_D24S8) == ND2_INVALID);
        assert(issue8(d, &q, clear) == ND2_OK && z[2*1024+2] == 0x8001);
        q.clear = 4;
        q.clear_stencil = 0;
        assert(issue8(d, &q, clear) == ND2_OK && z[2*1024+2] == 0x8000);
        XpdmTarget t = {XPDM_VERSION, sizeof t, 0, wide ? XPDM_XRGB : XPDM_565,
                        XPDM_HEAP, 40, XPDM_BYTES - 8*20, 20, 8, 8};
        uint16_t *ram = (uint16_t *)d->pixels + t.depth/2;
        memset(ram, 0xdb, 8*20);
        assert(target_request(d, XPDM_STORE, t) == ND2_OK);
        memset(d->gpu, 0, ND2_GPU_BYTES);
        assert(target_request(d, XPDM_BIND, t) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
            unsigned at = y*1024 + x;
            bool center = x >= 2 && y >= 2 && x < 6 && y < 6;
            assert(z[at] == (center ? 0x8000 : 0xffff));
            assert(ram[y*10+x] == z[at] && ram[y*10+8] == 0xdbdb && ram[y*10+9] == 0xdbdb);
        }
        q.fvf = 0x44;
        q.vertices = 0x5201;
        q.bytes = sizeof v;
        q.stride = sizeof *v;
        q.primitive = RS8_STRIP;
        q.count = 2;
        q.style = (RS8Style){.z=1,.write_z=1,.compare_z=2,.shade=2,.cull=1};
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        q.output = 0x5000;
        RS8OutputDS9 ds = {.output = {.channels = 31}, .depth = {1, 3, 1, 1, 4, 0, 1, 1}};
        for (unsigned k = 0; k < 4; ++k) {
            RS8OutputDS9 bad = ds;
            if (k == 0) bad.depth.reference = 2;
            if (k == 1) bad.depth.read_mask = 2;
            if (k == 2) bad.depth.write_mask = 2;
            if (k == 3) bad.depth = rs8_stencil4(ds.depth);
            memcpy(m->pages[1], &bad, sizeof bad);
            assert(issue8(d, &q, draw) == ND2_INVALID && z[0] == 0xffff);
        }
        memcpy(m->pages[1], &ds, sizeof ds);
        assert(issue8(d, &q, draw | RS8_D24S8) == ND2_INVALID);
        assert(issue8(d, &q, draw ^ RS8_OUTPUT9) == ND2_INVALID);
        assert(issue8(d, &q, draw | RS8_COUNT_SAMPLES) == ND2_OK);
        assert(nd2_read(d, ND2_CONTROL + 0x34, 4) == 16);
        assert(z[0] == 0xffff && z[2*1024+2] == 0x4001);
        ds.depth = (RS8Depth9){.d24s8 = 1};
        memcpy(m->pages[1], &ds, sizeof ds);
        assert(issue8(d, &q, draw | RS8_COUNT_SAMPLES) == ND2_OK);
        assert(nd2_read(d, ND2_CONTROL + 0x34, 4) == 48);
        assert(z[0] == 0x4001 && z[2*1024+2] == 0x4001);
    }
    puts("RS-GPU D15S1: all 65536 words, partial clears, masked writes, queries and transfers OK");
}

static void check_depth32(ND2 *d)
{
    Machine *m = d->context;
    assert(rs8_z32f(-1.f) == 0 && rs8_z32f(-0.f) == 0 && rs8_z32f(NAN) == 0);
    assert(rs8_z32f(2.f) == 0x3f800000 && rs8_z32f(.125f) == 0x3e000000);
    assert(rs8_plane32f(.125f, .25f, 1) == 0x3f800000);
    // LockRect can also leave signed zeros, subnormals or NaNs in memory.
    RS8Depth9 fp = {.d24s8=1, .write_mask=RS8_FLOAT_Z};
    assert(rs8_test_ds(fp, 0x80000000u, 0, 3, 0).passed);
    assert(rs8_test_ds(fp, 1, 0, 2, 1).passed);
    assert(rs8_test_ds(fp, 0xbf800000u, 0, 5, 1).passed);
    for (unsigned op = 1; op <= 8; ++op) {
        RS8DepthResult result = rs8_test_ds(fp, 0x7fc00001u, 0, op, 1);
        assert(result.passed == (op == 6 || op == 8));
        assert(result.value == (result.passed ? 0 : 0x7fc00001u));
    }
    assert(rs8_z32u(-1.f) == 0 && rs8_z32u(NAN) == 0 && rs8_z32u(1.f) == ~0u);
    assert(rs8_z32u(.5f) == 0x80000000u && rs8_z32u(0x1.fffffep-1f) == 0xfffffeffu);
    assert(rs8_z32u(0x1p-33f) == 0 && rs8_z32u(0x1.000002p-33f) == 1);
    assert(rs8_plane32u(1.f, -0x1p-32f, 0) == 0xfffffffeu);
    assert(rs8_plane32u(.5f, 0, 1) == 0x80000000u);
    for (unsigned i = 0; i < 65536; ++i) {
        // 16-bit fractions and a bias in whole codes admit an exact
        // fixed-point reference. The bias can vanish in a float sum.
        int offset = (int)(i % 257) - 128;
        int64_t plain = ((int64_t)i << 16) + offset;
        for (int far = 0; far <= 1; ++far) {
            int64_t sum = far ? (1ll << 32) - ((int64_t)i << 16) + offset : plain;
            unsigned expected = sum <= 0 ? 0 : sum >= (1ll << 32) ? ~0u :
                                (unsigned)(sum - (sum > 0x80000000ll));
            assert(rs8_plane32u(i*0x1p-16f, offset*0x1p-32f, far) == expected);
        }
    }
    typedef struct { float x, y, z, rw; unsigned color; } Vertex;
    const Vertex v[] = {{0,0,.125f,1,~0u}, {8,0,.125f,1,~0u},
                        {0,8,.125f,1,~0u}, {8,8,.125f,1,~0u}};
    unsigned clear = RS8_CLEAR | RS8_D24S8, draw = RS8_DRAW | RS8_D24S8 | RS8_OUTPUT9;
    for (unsigned mode = 0; mode < 4; ++mode) {
        bool wide = mode & 1, integer = mode & 2;
        unsigned below = integer ? 0x1fffffe0u : 0x3dffffffu;
        unsigned equal = integer ? 0x20000000u : 0x3e000000u;
        unsigned above = integer ? 0x20000040u : 0x3e000001u;
        d->state.active = wide ? ND2_XRGB : ND2_RGB565;
        d->state.mode = 2;
        d->scan_base = 0;
        RS8Packet q = {.size=sizeof q, .version=wide ? RS8_VERSION_XRGB : RS8_VERSION,
                       .cards=1 | (integer ? RS8_D32 : RS8_FLOAT_DEPTH), .width=8, .height=8, .clear=3,
                       .right=8, .bottom=8, .clear_z=0x3e000001};
        uint32_t *z = rs8_packed_plane(d, wide, ND2_GPU_WORDS);
        assert(issue8(d, &q, clear) == ND2_OK && z[0] == above);
        assert(issue8(d, &q, RS8_CLEAR) == ND2_INVALID);
        assert(issue8(d, &q, clear | RS8_AA2) == ND2_INVALID);
        RS8Packet mixed = q;
        mixed.cards |= RS8_FLOAT_DEPTH | RS8_D32;
        assert(issue8(d, &mixed, clear) == ND2_INVALID);
        mixed.cards = q.cards | RS8_D24FS8;
        assert(issue8(d, &mixed, clear) == ND2_INVALID);
        q.clear = 4;
        assert(issue8(d, &q, clear) == ND2_INVALID);
        q.clear = 2;
        q.left = 4;
        q.clear_z = 0x3dffffff;
        assert(issue8(d, &q, clear) == ND2_OK);
        XpdmTarget t = {XPDM_VERSION_D24S8, sizeof t, 0, wide ? XPDM_XRGB : XPDM_565,
                        XPDM_HEAP, 40, XPDM_BYTES - 8*40, 40, 8, 8};
        uint32_t *ram = d->pixels + t.depth/4;
        memset(ram, 0xcd, 8*40);
        assert(target_request(d, XPDM_STORE, t) == ND2_OK);
        memset(d->gpu, 0, ND2_GPU_BYTES);
        assert(target_request(d, XPDM_BIND, t) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) {
            for (unsigned x = 0; x < 8; ++x)
                assert(z[y*1024+x] == (x < 4 ? above : below));
            assert(ram[y*10+8] == 0xcdcdcdcdu && ram[y*10+9] == 0xcdcdcdcdu);
        }
        q.fvf = 0x44;
        q.vertices = 0x5201;
        q.bytes = sizeof v;
        q.stride = sizeof *v;
        q.primitive = RS8_STRIP;
        q.count = 2;
        q.style = (RS8Style){.z=1,.write_z=1,.compare_z=2,.shade=2,.cull=1};
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        q.output = 0x5000;
        RS8OutputDS9 ds = {.output = {.channels=31}, .depth = {1, 8, 1, 1, 1, 0, 255, 255}};
        memcpy(m->pages[1], &ds, sizeof ds);
        assert(issue8(d, &q, draw) == ND2_INVALID);
        ds.depth = fp; // A guest cannot inject the host-only tag.
        if (integer) ds.depth.write_mask = RS8_UNORM_Z;
        memcpy(m->pages[1], &ds, sizeof ds);
        assert(issue8(d, &q, draw) == ND2_INVALID);
        ds.depth = (RS8Depth9){.d24s8=1};
        memcpy(m->pages[1], &ds, sizeof ds);
        assert(issue8(d, &q, draw | RS8_COUNT_SAMPLES) == ND2_OK);
        assert(nd2_read(d, ND2_CONTROL + 0x34, 4) == 32);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x)
            assert(z[y*1024+x] == (x < 4 ? equal : below));
    }
    puts("RS-GPU D32 and D32F: adjacent floats, low bias bits, signed zero, partial clears, transfers and draws OK");
}

static void check_d24fs8(ND2 *d)
{
    // Reconstruct the representable interval in base two. Test all
    // 15,728,640 adjacent pairs, both tie directions and both neighbours.
    for (unsigned n = 0; n < 0xf00000; ++n) {
        unsigned e = n >> 20;
        unsigned mantissa = (n & 0xfffff) + (e ? 0x100000 : 0);
        float step = ldexpf(1.f, (int)(e ? e : 1) - 35);
        assert(rs8_pack20e4(rs8_z32f(mantissa * step)) == n);
        unsigned half = rs8_z32f((mantissa + .5f) * step);
        assert(rs8_pack20e4(half-1) == n);
        assert(rs8_pack20e4(half) == n + (n & 1));
        assert(rs8_pack20e4(half+1) == n+1);
    }
    assert(rs8_pack20e4(rs8_z32f(1.f)) == 0xf00000);
    assert(!rs8_pack20e4(rs8_z32f(-1.f)) && !rs8_pack20e4(rs8_z32f(NAN)));
    Machine *m = d->context;
    typedef struct { float x, y, z, rw; unsigned color; } Vertex;
    const Vertex v[] = {{0,0,.125f,1,~0u}, {8,0,.125f,1,~0u},
                        {0,8,.125f,1,~0u}, {8,8,.125f,1,~0u}};
    unsigned clear = RS8_CLEAR | RS8_D24S8, draw = RS8_DRAW | RS8_D24S8 | RS8_OUTPUT9;
    for (unsigned wide = 0; wide < 2; ++wide) {
        d->state.active = wide ? ND2_XRGB : ND2_RGB565;
        d->state.mode = 2;
        d->scan_base = 0;
        RS8Packet q = {.size=sizeof q, .version=wide ? RS8_VERSION_XRGB : RS8_VERSION,
                       .cards=1 | RS8_D24FS8, .width=8, .height=8, .clear=7,
                       .right=8, .bottom=8, .clear_z=0x3e000004, .clear_stencil=0xa5};
        uint32_t *z = rs8_packed_plane(d, wide, ND2_GPU_WORDS);
        assert(issue8(d, &q, clear) == ND2_OK && z[0] == 0xc00000a5u);
        assert(issue8(d, &q, RS8_CLEAR) == ND2_INVALID);
        assert(issue8(d, &q, clear | RS8_AA2) == ND2_INVALID);
        q.cards |= RS8_FLOAT_DEPTH;
        assert(issue8(d, &q, clear) == ND2_INVALID);
        q.cards &= ~RS8_FLOAT_DEPTH;
        q.left = 4;
        q.clear = 2;
        q.clear_z = 0x3e000005;
        assert(issue8(d, &q, clear) == ND2_OK);
        q.left = 0;
        q.right = 4;
        q.clear = 4;
        q.clear_stencil = 0x2c;
        assert(issue8(d, &q, clear) == ND2_OK);
        XpdmTarget t = {XPDM_VERSION_D24S8, sizeof t, 0, wide ? XPDM_XRGB : XPDM_565,
                        XPDM_HEAP, 40, XPDM_BYTES - 8*40, 40, 8, 8};
        assert(target_request(d, XPDM_STORE, t) == ND2_OK);
        memset(d->gpu, 0, ND2_GPU_BYTES);
        assert(target_request(d, XPDM_BIND, t) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x)
            assert(z[y*1024+x] == (x < 4 ? 0xc000002cu : 0xc00001a5u));

        q.fvf=0x44; q.vertices=0x5201; q.bytes=sizeof v; q.stride=sizeof *v;
        q.primitive=RS8_STRIP; q.count=2; q.output=0x5000;
        q.style = (RS8Style){.z=1,.write_z=1,.compare_z=2,.shade=2,.cull=1};
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        RS8OutputDS9 ds = {.output = {.channels=31}, .depth = {1, 8, 1, 6, 3, 0x35, 255, 0xf0}};
        RS8OutputDS9 bad = ds;
        bad.depth.write_mask |= RS8_Z20E4;
        memcpy(m->pages[1], &bad, sizeof bad);
        assert(issue8(d, &q, draw) == ND2_INVALID);
        bad.depth = rs8_stencil4(ds.depth);
        memcpy(m->pages[1], &bad, sizeof bad);
        assert(issue8(d, &q, draw) == ND2_INVALID);
        memcpy(m->pages[1], &ds, sizeof ds);
        assert(issue8(d, &q, draw | RS8_COUNT_SAMPLES) == ND2_OK);
        assert(nd2_read(d, ND2_CONTROL + 0x34, 4) == 32);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x)
            assert(z[y*1024+x] == (x < 4 ? 0xc00000dcu : 0xc0000035u));
    }
    puts("RS-GPU D24FS8: all 20e4 midpoints, partial clears, full stencil and transfers OK");
}

static void check_d24s8(ND2 *d)
{
    check_d24fs8(d);
    check_depth32(d);
    check_d15s1(d);
    check_stencil_math();
    check_glide_depth24(d);
    check_glide_prefog(d);
    Machine *m = d->context;
    typedef struct { float x, y, z, rw; uint32_t color; } Vertex;
    const Vertex v[] = {{0,0,.25f,1,0xffff0000}, {8,0,.25f,1,0xffff0000},
                        {0,8,.25f,1,0xffff0000}, {8,8,.25f,1,0xffff0000}};
    unsigned clear = RS8_CLEAR | RS8_D24S8, draw = RS8_DRAW | RS8_D24S8 | RS8_OUTPUT9;
    for (unsigned wide = 0; wide < 2; ++wide) {
        d->state.active = wide ? ND2_XRGB : ND2_RGB565;
        d->state.mode = 2;
        d->scan_base = 0;
        RS8Packet q = {.size=sizeof q, .version=wide ? RS8_VERSION_XRGB : RS8_VERSION,
                       .cards=1, .width=8, .height=8, .clear=7, .right=8, .bottom=8,
                       .clear_z=0x3f800000, .clear_stencil=0xa5, .background=0xff00ff00};
        assert(issue8(d, &q, RS8_CLEAR) == ND2_INVALID);
        assert(issue8(d, &q, clear) == ND2_OK);
        uint32_t *depth = (uint32_t *)d->gpu + (wide ? 0 : ND2_GPU_WORDS);
        uint32_t *xrgb = (uint32_t *)d->gpu + ND2_GPU_WORDS;
        assert(depth[0] == 0xffffffa5);
        q.left = q.top = 2;
        q.right = q.bottom = 6;
        q.clear = 2;
        q.clear_z = 0x3f000000;
        assert(issue8(d, &q, clear) == ND2_OK);
        q.clear = 4;
        q.clear_stencil = 256;
        assert(issue8(d, &q, clear) == ND2_INVALID);
        q.clear_stencil = 0x37;
        assert(issue8(d, &q, clear) == ND2_OK);
        XpdmTarget t = {XPDM_VERSION_D24S8, sizeof t, 0, wide ? XPDM_XRGB : XPDM_565,
                        XPDM_HEAP, 40, XPDM_BYTES - 8*36, 36, 8, 8};
        XpdmTarget bad = t;
        bad.z_pitch = 16;
        assert(target_request(d, XPDM_STORE, bad) == ND2_INVALID);
        bad.depth = bad.z_pitch = 0;
        assert(target_request(d, XPDM_BIND, bad) == ND2_INVALID);
        unsigned *ram = d->pixels + t.depth/4;
        memset(ram, 0xdb, 8*36);
        assert(target_request(d, XPDM_STORE, t) == ND2_OK);
        memset(d->gpu, 0, ND2_GPU_BYTES);
        assert(target_request(d, XPDM_BIND, t) == ND2_OK);
        for (unsigned y = 0; y < 8; ++y) for (unsigned x = 0; x < 8; ++x) {
            unsigned at = y*1024 + x;
            bool center = x >= 2 && y >= 2 && x < 6 && y < 6;
            assert(depth[at] == (center ? 0x80000037 : 0xffffffa5));
            assert(wide ? xrgb[at] == 0x00ff00 : d->gpu[at] == 0x07e0);
            assert(ram[y*9+x] == depth[at] && ram[y*9+8] == 0xdbdbdbdb);
        }
        q.fvf = 0x44;
        q.vertices = 0x5201;
        q.bytes = sizeof v;
        q.stride = sizeof *v;
        q.primitive = RS8_STRIP;
        q.count = 2;
        q.style = (RS8Style){.z=1,.write_z=1,.compare_z=2,.shade=2,.cull=1};
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        q.output = 0x5000 - 13;
        BYTE *state = (BYTE *)m->pages + ND2_PAGE - 13;
        RS8OutputDS9 ds = {.output = {.channels = 31}, .depth = {1, 3, 6, 4, 3, 0x27, 15, 0x0f}};
        memcpy(state, &ds, sizeof ds);
        m->deny = 1;
        assert(issue8(d, &q, draw) == ND2_INVALID);
        m->deny = 0;
        assert(issue8(d, &q, RS8_DRAW | RS8_D24S8) == ND2_INVALID);
        assert(issue8(d, &q, clear | RS8_COUNT_SAMPLES) == ND2_INVALID);
        // Only the central 4x4 passes stencil. The response replaces
        // the input address only on successful counted draws.
        assert(nd2_read(d, ND2_CONTROL + 0x34, 4) == 0x4001);
        assert(issue8(d, &q, draw | RS8_COUNT_SAMPLES) == ND2_OK);
        assert(nd2_read(d, ND2_CONTROL + 0x34, 4) == 16);
        const unsigned center = 2*1024 + 2;
        assert(depth[0] == 0xffffffaa && depth[center] == 0x40000037);
        assert(wide ? xrgb[center] == 0xff0000 : d->gpu[center] == 0xf800);
        // Equal Z fails LESS. A failed alpha test must suppress both
        // stencil failure and Z failure even in the same draw.
        q.style.test = q.style.compare = 1;
        assert(issue8(d, &q, draw | RS8_COUNT_SAMPLES) == ND2_OK);
        assert(!nd2_read(d, ND2_CONTROL + 0x34, 4));
        assert(depth[0] == 0xffffffaa && depth[center] == 0x40000037);
        q.style.test = 0;
        assert(issue8(d, &q, draw | RS8_COUNT_SAMPLES) == ND2_OK);
        assert(!nd2_read(d, ND2_CONTROL + 0x34, 4));
        assert(depth[0] == 0xffffffa5 && depth[center] == 0x40000038);
        ds.depth.pass = 9;
        memcpy(state, &ds, sizeof ds);
        assert(issue8(d, &q, draw) == ND2_INVALID);
        assert(depth[0] == 0xffffffa5 && depth[center] == 0x40000038);
        CopyRequest copy = {XPDM_VERSION_D24S8, sizeof copy, XPDM_Z, 1, t.depth, 36, 8, 8};
        assert(issue(d, XPDM_Z, &copy) == ND2_OK);
        assert(ram[2*9+2] == 0x40000038 && ram[2*9+8] == 0xdbdbdbdb);
        copy.pitch = 16;
        assert(issue(d, XPDM_Z, &copy) == ND2_INVALID);

        // One list contains two overlapping triangles of opposite
        // winding. The second comparison sees the first masked write.
        Vertex pair[] = {v[0], v[1], v[2], v[0], v[2], v[1]};
        memcpy(m->pages[1] + 0x201, pair, sizeof pair);
        q.bytes = sizeof pair;
        q.primitive = RS8_SINGLE;
        q.style.z = 0;
        ds.depth = (RS8Depth9){rs8_two_sided(3, 6, 2, 7), 8, 1, 1, 3, 0x53, 15, 15};
        memcpy(state, &ds, sizeof ds);
        assert(issue8(d, &q, draw) == ND2_OK);
        assert(depth[0] == 0xffffffa4 && depth[center] == 0x40000034);
        q.style.cull = 2; // back only, comparison now fails
        assert(issue8(d, &q, draw) == ND2_OK && depth[0] == 0xffffffab);
        q.style.cull = 3;
        assert(issue8(d, &q, draw) == ND2_OK && depth[0] == 0xffffffa3);
        q.style.cull = 2;
        q.style.z = q.style.compare_z = 1;
        assert(issue8(d, &q, draw) == ND2_OK && depth[0] == 0xffffffa0);
        ds.depth.d24s8 = 1;
        q.style.z = 0;
        memcpy(state, &ds, sizeof ds);
        assert(issue8(d, &q, draw) == ND2_OK && depth[0] == 0xffffffa3);
        const unsigned bad_side[] = {0, 2, 0x11110, 0x01111, 0x10111, 0x11011, 0x11101,
                                     0x91111, 0x19111, 0x11911, 0x11191, 0x111111};
        for (unsigned i = 0; i < sizeof bad_side / sizeof *bad_side; ++i) {
            ds.depth.d24s8 = bad_side[i];
            memcpy(state, &ds, sizeof ds);
            assert(issue8(d, &q, draw) == ND2_INVALID && depth[0] == 0xffffffa3);
        }
        // The low nibble of an 8-bit write mask cannot stand in for
        // the arithmetic width. For example INCRSAT(15) is 15 or 16.
        ds.depth = (RS8Depth9){1, 8, 1, 1, 4, 0, 15, 15};
        depth[0] = 0xffffff0f;
        memcpy(state, &ds, sizeof ds);
        assert(issue8(d, &q, draw) == ND2_OK && depth[0] == 0xffffff00);
        depth[0] = 0xffffff0f;
        ds.depth = rs8_stencil4(ds.depth);
        memcpy(state, &ds, sizeof ds);
        assert(issue8(d, &q, draw) == ND2_OK && depth[0] == 0xffffff0f);
        for (unsigned k = 0; k < 5; ++k) {
            RS8OutputDS9 bad_ds = ds;
            if (!k) bad_ds.depth.write_mask |= 16;
            if (k == 1) bad_ds.depth.write_mask = 256;
            if (k == 2) bad_ds.depth.reference = 16;
            if (k == 3) bad_ds.depth.read_mask = 16;
            if (k == 4) bad_ds.depth = (RS8Depth9){.d24s8 = 1, .write_mask = RS8_STENCIL4};
            memcpy(state, &bad_ds, sizeof bad_ds);
            assert(issue8(d, &q, draw) == ND2_INVALID && depth[0] == 0xffffff0f);
        }
        depth[0] = 0xffffffa3;
        ds.depth = (RS8Depth9){.d24s8 = rs8_two_sided(3, 6, 2, 7)};
        memcpy(state, &ds, sizeof ds);
        assert(issue8(d, &q, draw) == ND2_INVALID && depth[0] == 0xffffffa3);
    }
    puts("RS-GPU D24S8: conversion, both stencil faces, masks, discard, clears and both transfer widths OK");
}
