// All representable W intervals, plus a complete TL colour/Z readback.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void check_glide_depth(ND2 *d)
{
    for (unsigned i = 0; i <= 255; ++i) {
        unsigned a = rs8_glide_swap(i, 0), b = rs8_glide_swap(i, 1);
        assert(a != b && rs8_glide_swap_valid(a) && rs8_glide_swap_valid(b));
        assert((a & 255) == i && (b & 255) == i);
        assert(!rs8_glide_mode(a) && !rs8_glide_selectors(b));
        for (unsigned k = 9; k < 32; ++k) assert(!rs8_glide_swap_valid(a ^ (1u << k)));
    }
    assert(!rs8_glide_swap(256, 0) && !rs8_glide_swap(~0u, 1));
    for (unsigned i = 0; i < 2; ++i) {
        unsigned p = RS8_GLIDE_PAGE_TAG | i;
        assert(rs8_glide_page_valid(p) && !rs8_glide_swap_valid(p) &&
               !rs8_glide_selectors(p) && !rs8_glide_mode(p));
        for (unsigned k = 1; k < 32; ++k) assert(!rs8_glide_page_valid(p ^ (1u << k)));
    }
    const unsigned step = RS8_GLIDE_PAGE_STEP, back = RS8_GLIDE_PAGE_TAG, front = back | 1;
    assert(rs8_glide_page_valid(step) && !rs8_glide_swap_valid(step) &&
           !rs8_glide_selectors(step) && !rs8_glide_mode(step));
    for (unsigned k = 0; k < 32; ++k) assert(!rs8_glide_page_valid(step ^ (1u << k)));
    // Selecting the visible page on a pair and on a three-page chain.
    assert(rs8_glide_page_matches(front, 0, 0, 1, 0));
    assert(rs8_glide_page_matches(back, 0, 1, 0, 1));
    assert(!rs8_glide_page_matches(step, 0, 0, 1, 0));
    assert(rs8_glide_page_matches(step, 0, 0, 1, 2));
    assert(rs8_glide_page_matches(front, 0, 1, 2, 0));
    assert(rs8_glide_page_matches(back, 0, 2, 0, 1));
    assert(!rs8_glide_page_matches(step, 1, 0, 1, 2));
    assert(!rs8_glide_page_matches(front, 0, 0, 1, 2));
    assert(!rs8_glide_page_matches(back, 0, 1, 2, 0));
    assert(!rs8_glide_page_matches(front, 0, 1, 1, 0));
    assert(!rs8_glide_page_matches(back, 0, 1, 0, 0));
    assert(!rs8_glide_page_matches(0, 0, 1, 0, 2));
    assert(!rs8_glide_beam_valid(0) && !rs8_glide_beam_valid(~0u));
    assert(rs8_glide_beam_valid(RS8_GLIDE_BEAM_TAG | (1343u << 16) | 805 | RS8_GLIDE_BLANK |
                                RS8_GLIDE_PENDING | RS8_GLIDE_BUSY));
    assert(!rs8_glide_tag(5, 0) && !rs8_glide_tag(0, -1));
    for (unsigned i = 0; i < 65536; ++i) {
        unsigned mode = rs8_glide_mode((i << 16) | 65535u);
        unsigned want = i - (RS8_GLIDE_TAG >> 16);
        assert(mode == (want && want <= 4 ? RS8_GLIDE_Z + want : 0));
    }
    assert(!rs8_glide_w(-.001f) && !rs8_glide_w(1.f) && !rs8_glide_w(2.f));
    assert(rs8_glide_w(0) == 65535 && rs8_glide_w(.5f/65536) == 65535);
    for (unsigned e = 1; e <= 16; ++e) for (unsigned m = 0; m < 4096; ++m) {
        float q = (4096.f + m) / (float)(4096u << e);
        float end = (4096.f + m + 2047.f/2048) / (float)(4096u << e);
        unsigned want = e*4096 - m;
        if (want > 65535) want = 65535;
        assert(rs8_glide_w(q) == want && rs8_glide_w(end) == want);
    }
    Machine *m = d->context;
    typedef struct { float x, y, z, rw; uint32_t color; } Vertex;
    Vertex v[] = {{0,0,0,1,~0u}, {8,0,0,1,~0u}, {0,8,0,1,~0u}, {8,8,0,1,~0u}};
    RS8Packet q = {.size=sizeof q, .version=RS8_VERSION, .cards=1, .width=8, .height=8,
                   .vertices=0x5201, .bytes=sizeof v, .stride=sizeof *v, .fvf=0x44,
                   .primitive=RS8_STRIP, .count=2, .style={.shade=2,.cull=1,.write_z=1,.compare_z=2}};
    d->state.active = ND2_RGB565;
    d->state.mode = 2;
    static const int levels[] = {-32768, -1, 0, 1, 32767};
    for (unsigned mode = 1; mode <= 4; ++mode) for (unsigned k = 0; k < 5; ++k) {
        int level = levels[k];
        unsigned token = rs8_glide_tag(mode, level);
        q.style.z = rs8_glide_mode(token);
        q.style.bias = token & 65535;
        assert(q.style.z == RS8_GLIDE_Z + mode);
        for (unsigned i = 0; i < 4; ++i)
            v[i].z = ((mode & 1) ? 50000.875f : .25f) / 65536;
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        int sample = (mode & 1) ? 50000 : 8192;
        if (mode < 3) sample += level;
        unsigned z = sample < 0 ? 0 : sample > 65535 ? 65535 : (unsigned)sample;
        unsigned ref = mode < 3 ? z : (unsigned)level & 65535;
        for (unsigned cmp = 1; cmp <= 8; ++cmp) {
            q.style.compare_z = cmp;
            for (unsigned i = 0; i < 64; ++i) {
                unsigned p = i / 8 * ND2_GPU_PITCH + i % 8;
                d->gpu[p] = 0;
                d->gpu[ND2_GPU_WORDS+p] = (uint16_t)(ref + i%3 - 1);
            }
            assert(issue8(d, &q, RS8_DRAW) == ND2_OK);
            for (unsigned i = 0; i < 64; ++i) {
                unsigned p = i / 8 * ND2_GPU_PITCH + i % 8;
                unsigned old = (uint16_t)(ref + i%3 - 1);
                const bool pass[] = {false, ref < old, ref == old, ref <= old, ref > old,
                                     ref != old, ref >= old, true};
                assert(d->gpu[p] == (pass[cmp-1] ? 65535 : 0));
                assert(d->gpu[ND2_GPU_WORDS+p] == (pass[cmp-1] ? z : old));
            }
        }
    }
    assert(issue8(d, &q, RS8_DRAW | RS8_OUTPUT9) == ND2_UNSUPPORTED);
    assert(issue8(d, &q, RS8_MODEL) == ND2_UNSUPPORTED);
    q.style.bias = 65536;
    assert(issue8(d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    q.style.bias = 0;
    q.style.z = RS8_GLIDE_Z + 5;
    assert(issue8(d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    q.style.z = RS8_GLIDE_Z;
    assert(issue8(d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    puts("RS-GPU: 65536 W intervals, Z/W signed bias, constant comparison and D16 writeback OK");
}
