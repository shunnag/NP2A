// All representable W intervals, plus a complete TL colour/Z readback.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "../../../../Guest/Windows2000/OpenGL/fog_factor.h"

static void check_glide_tmu(void)
{
    for (unsigned mode = 0; mode <= 5; ++mode)
    for (unsigned pair = 0; pair <= 15; ++pair) {
        unsigned t = rs8_glide_tmu_tag(mode, -19, pair);
        assert(rs8_glide_tmu_valid(t) == (mode <= 4 && (pair & 3) != 3 && pair < 12));
        assert(!rs8_glide_mode(t) && !rs8_glide_selectors(t) &&
               !rs8_glide_swap_valid(t) && !rs8_glide_page_valid(t));
    }
    assert(!rs8_tmu_layout(0, 256, 9));
    assert(!rs8_tmu_layout(rs8_tmu_word(0, 0, 0, 0), 2048, 12));
    for (unsigned power = 0; power <= 12; ++power)
    for (unsigned top = 0; top < 16; ++top)
    for (unsigned levels = 0; levels <= 13; ++levels) {
        unsigned word = rs8_tmu_word(0, top, 3, 0);
        unsigned edge = 1u << power;
        bool ok = power <= 11 && power + top == (power <= 8 ? 8 : 11) &&
                  levels && levels <= power + 1;
        assert(!!rs8_tmu_layout(word, edge, levels) == ok);
        if (power > 1) assert(!rs8_tmu_layout(word, edge-1, levels));
    }
    assert(!rs8_tmu_valid(0) && !rs8_tmu_valid(rs8_tmu_word(0, 9, 3, 0)));
    assert(!rs8_tmu_valid(rs8_tmu_word(0, 4, 0, 0)));
    for (int bias = -32; bias < 32; ++bias)
    for (unsigned scale = 0; scale < 8; ++scale)
    for (unsigned cap = 0; cap <= 255; ++cap) {
        unsigned word = rs8_tmu_word(cap | (((unsigned)bias & 63) << 8) | (scale << 14), 4, 3, 0);
        assert(rs8_tmu_valid(word));
        for (int q = -4; q <= 12; ++q) {
            // This sampler contributes another +1.25 only to LOD.
            RS8TmuSample t = rs8_tmu_sample(word, 1 | RS8_MIP_EXT, 1 | RS8_MIP_FLOOR,
                                             0x3fa00002u, 2, 1, 4, q * .25f, 0);
            int diff = 4 * (bias - 4) - q;
            unsigned d = diff <= 0 ? 0 : (unsigned)diff * (1u << scale) / 4;
            unsigned x = q + 5 > 16 ? 16 : q + 5;
            assert((unsigned)(255 * t.detail + .5f) == (d > cap ? cap : d));
            assert(t.mip.level == x / 4 && t.mip.linear && !t.mip.fraction);
            assert((unsigned)(255 * t.fraction + .5f) == x % 4 * 64);
        }
    }
    for (unsigned last = 8; last <= 11; last += 3)
    for (unsigned top = 0; top < (last == 8 ? 8 : 3); ++top)
    for (unsigned mask = 1; mask <= 2; ++mask)
    for (unsigned i = 0; i <= (last - top) * 256; ++i) {
        unsigned word = rs8_tmu_word(255, top, mask, 1);
        RS8TmuSample t = rs8_tmu_sample(word, 1, 1, 3, 1, 2, last-top, i / 256.f, 0);
        unsigned level = top + i / 256;
        unsigned fraction = level & 1 ? 255 - i % 256 : i % 256;
        unsigned pick = (level % 2 == mask-1) ? level : level == last ? last-1 : level+1;
        assert(top + t.mip.level == pick && !t.mip.fraction && t.mip.linear == !i);
        assert((unsigned)(t.fraction * 255 + .5f) == fraction);
    }
    puts("Glide: 131072 detail settings, signed LOD bias, both parities and fractional endpoints OK");
}

static void check_glide_fog(ND2 *d)
{
    for (unsigned mode = 0; mode < 8; ++mode)
    for (unsigned mip = 0; mip < 16; ++mip)
    for (unsigned f = 0; f < 16; ++f)
    for (unsigned tmu = 0; tmu <= 1; ++tmu) {
        unsigned fog = (f & 3) | ((f >> 2) << 8);
        unsigned t = rs8_glide_fog_tag(mode, -13, mip, tmu, fog);
        bool ok = mode <= 4 && (mip & 3) < 3 && mip < 12 && (fog & 3);
        assert(rs8_glide_fog_mode(t) == (ok ? fog : 0));
        assert(!rs8_glide_mode(t) && !rs8_glide_selectors(t) && !rs8_glide_tmu_valid(t) &&
               !rs8_glide_swap_valid(t) && !rs8_glide_page_valid(t));
        assert(!rs8_glide_fog_mode(t ^ 0x10000000));
    }
    // The same inverse table is passed to Glide by MesaFX. Check all
    // sixteen-bit fractions with the renderer's quantized interpolation.
    unsigned previous = 255;
    for (unsigned j = 0; j <= 65536; ++j) {
        float f = j / 65536.f;
        unsigned coverage = rs8_glide_density(2, f, rs_fog_coverage);
        assert(coverage <= previous);
        assert(fabsf((float)coverage - 255.f * (1.f - f)) < 1.5f);
        if (j == 0 || j == 65536) assert(coverage == (j ? 0 : 255));
        previous = coverage;
    }
    BYTE table[64];
    for (unsigned i = 0; i < 64; ++i) table[i] = (BYTE)(i * 149);
    for (unsigned z = 0; z < 65536; ++z) {
        unsigned e = (z + 4095) / 4096, m = e * 4096 - z;
        float q = (4096.f + m) / (float)(4096u << e);
        unsigned i = z / 1024, j = i < 63 ? i+1 : i, k = z / 4 % 256;
        unsigned f = (table[i] * (256-k) + table[j] * k) / 256;
        assert(rs8_glide_density(2, q, table) == f);
        assert(rs8_glide_density(3, (float)z, NULL) == z >> 8);
        assert(rs8_glide_density(1, (float)z / 256, NULL) == z >> 8);
        for (unsigned op = 0; op < 4; ++op) {
            unsigned a = z >> 8, b = z & 255;
            unsigned y = (op & 1 ? 0 : a * (255 - f)) + (op & 2 ? 0 : b * (f + 1));
            float c = rs8_glide_fog_channel(op << 8, f, (float)a/255, b);
            assert((unsigned)(c * 255 + .5f) == y / 256);
        }
    }
    // Straddle a page with both an unaligned table and its last knot.
    Machine *m = d->context;
    typedef struct { float x, y, z, rw, fog; uint32_t color, secondary; } FogTL;
    FogTL v[4];
    for (unsigned i = 0; i < 4; ++i)
        v[i] = (FogTL){(i&1)*8.f, (i>>1)*8.f, .5f, 1.f, i&1 ? 0.f : 1.f, 0xff0000ff, 0};
    RS8Packet q = {.size=sizeof q, .version=RS8_VERSION, .cards=1, .width=8, .height=8,
                   .vertices=0x5201, .bytes=sizeof v, .stride=sizeof *v, .fvf=0xe4,
                   .primitive=RS8_STRIP, .count=2, .fog_table=0x4ff1,
                   .style={.shade=2,.cull=1,.fog=2,.fog_color=0xff0000}};
    memcpy((BYTE *)m->pages + 0xff1, table, sizeof table);
    memcpy(m->pages[1] + 0x201, v, sizeof v);
    unsigned cmd = RS8_DRAW | RS8_GLIDE_FOG;
    assert(issue8(d, &q, cmd) == ND2_OK);
    for (unsigned i = 0; i < 64; ++i) {
        unsigned f = rs8_glide_density(2, 1.f - (i%8)*.125f, table);
        unsigned b = (255*(255-f)) >> 8;
        assert(d->gpu[(i/8)*ND2_GPU_PITCH + i%8] == ((f >> 3) << 11 | (b >> 3)));
    }
    d->gpu[0] = 0xdead;
    assert(issue8(d, &q, cmd | RS8_SEPARATE_FOG) == ND2_INVALID);
    assert(issue8(d, &q, RS8_MODEL | RS8_GLIDE_FOG) == ND2_INVALID);
    q.fvf ^= 32;
    assert(issue8(d, &q, cmd) == ND2_INVALID);
    q.fvf ^= 32;
    q.style.fog = 0x402;
    assert(issue8(d, &q, cmd) == ND2_INVALID);
    q.style.fog = 2;
    q.fog_table = 0xffffffe0;
    assert(issue8(d, &q, cmd) == ND2_INVALID);
    q.fog_table = 0;
    assert(issue8(d, &q, cmd) == ND2_INVALID);
    assert(d->gpu[0] == 0xdead);
    puts("RS-GPU: per-pixel Glide fog, 65536 intervals, four terms and split table OK");
}

static void check_glide_depth(ND2 *d)
{
    check_glide_tmu();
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
    check_glide_fog(d);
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
    q.style.z = RS8_GLIDE_Z + 6;
    assert(issue8(d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    q.style.z = RS8_GLIDE_Z;
    assert(issue8(d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    q.style.z = RS8_GLIDE_ALPHA;
    q.style.compare_z = 8;
    for (unsigned bad = 0; bad < 4; ++bad) {
        q.style.bias = (unsigned[]){8u << 2, 14u << 6, 1024u, UINT32_MAX}[bad];
        assert(issue8(d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    }
    q.style.bias = (3u << 2) | (7u << 6);
    q.style.compare_z = 3;
    assert(issue8(d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    q.style.compare_z = 8;
    q.style.write_z = 2;
    assert(issue8(d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    q.style.write_z = 1;
    q.version = RS8_VERSION_XRGB;
    d->state.active = ND2_XRGB;
    assert(issue8(d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    q.version = RS8_VERSION;
    d->state.active = ND2_RGB565;
    for (unsigned i = 0; i < 4; ++i)
        v[i].color = 0x70ff0000;
    memcpy(m->pages[1] + 0x201, v, sizeof v);
    // Read the previous alpha even when the same fragment updates
    // the plane. A failed alpha test must preserve both outputs.
    for (unsigned flags = 0; flags < 4; ++flags)
    for (unsigned pass = 0; pass < 3; ++pass) {
        q.style.bias = (3u << 2) | (7u << 6) | flags;
        q.style.write_z = pass != 1;
        q.style.test = pass == 2;
        q.style.compare = 5;
        q.style.reference = 112;
        for (unsigned i = 0; i < 64; ++i) {
            unsigned p = i / 8 * ND2_GPU_PITCH + i % 8;
            d->gpu[p] = 31;
            d->gpu[ND2_GPU_WORDS+p] = 0xab00 + (i * 255 / 63);
        }
        assert(issue8(d, &q, RS8_DRAW) == ND2_OK);
        for (unsigned i = 0; i < 64; ++i) {
            unsigned p = i / 8 * ND2_GPU_PITCH + i % 8, a = i * 255 / 63;
            unsigned alpha = (flags & 1 ? 0 : 112) + (flags & 2 ? a : 0);
            unsigned color = ((a >> 3) << 11) | ((255 - a) >> 3);
            assert(d->gpu[p] == (pass == 2 ? 31 : color));
            assert(d->gpu[ND2_GPU_WORDS+p] == (pass ? 0xab00 + a : alpha > 255 ? 255 : alpha));
        }
    }
    // A1 shares the RGB mask, leaving the entire D16 plane for Z.
    // The alpha test still sees eight bits before storage.
    q.style.z = RS8_GLIDE_Z + 1;
    q.style.bias = 0;
    q.style.write_z = 1;
    q.style.compare_z = 8;
    for (unsigned flags = 0; flags < 4; ++flags)
    for (unsigned pass = 0; pass < 4; ++pass) {
        unsigned a = pass == 1 ? 128 : 127;
        for (unsigned i = 0; i < 4; ++i) {
            v[i].color = (a << 24) | 0xff0000;
            v[i].z = 0.f;
        }
        memcpy(m->pages[1] + 0x201, v, sizeof v);
        q.style.test = pass == 2;
        q.style.reference = 127;
        q.style.dither = RS8_GLIDE_1555 | (3u << 2) | (7u << 6) | flags;
        q.style.source = 7; q.style.destination = 8;
        q.style.blend = 1;
        for (unsigned i = 0; i < 64; ++i) {
            unsigned p = i / 8 * ND2_GPU_PITCH + i % 8;
            d->gpu[p] = i & 1 ? 0x83e0 : 0x03e0;
            d->gpu[ND2_GPU_WORDS+p] = 0x7654;
        }
        q.output = pass == 3 ? 16 : 0;
        assert(issue8(d, &q, RS8_DRAW | (pass == 3 ? RS8_OUTPUT : 0)) == ND2_OK);
        for (unsigned i = 0; i < 64; ++i) {
            unsigned p = i / 8 * ND2_GPU_PITCH + i % 8;
            bool bit = (a == 128 && !(flags & 1)) || ((i & 1) && (flags & 2));
            unsigned word = pass >= 2 ? (i & 1 ? 0x83e0 : 0x03e0) :
                            (i & 1 ? 0x7c00 : 0x03e0) | (bit ? 0x8000 : 0);
            assert(d->gpu[p] == word);
            assert(d->gpu[ND2_GPU_WORDS+p] == (pass == 2 ? 0x7654 : 0));
        }
    }
    // Red source over green. Check all nine equation pairs without
    // relying on the common CPU/Metal helper to generate expectations.
    q.style.test = q.output = 0;
    for (unsigned i = 0; i < 4; ++i) v[i].color = 0x40ff0000;
    memcpy(m->pages[1] + 0x201, v, sizeof v);
    for (unsigned form = 0; form < 3; ++form)
    for (unsigned c = 0; c < 3; ++c) for (unsigned a = 0; a < 3; ++a) {
        bool five = form == 1, plane = form == 2;
        q.style.z = plane ? RS8_GLIDE_ALPHA : RS8_GLIDE_Z + 1;
        q.style.bias = plane ? (4u << 2) | 2 : 0;
        q.style.dither = (five ? RS8_GLIDE_1555 : RS8_GLIDE_EQ565) |
                         (4u << 2) | (4u << 6) | 2 | (c << 12) | (a << 14);
        for (unsigned i = 0; i < 64; ++i) {
            unsigned at = i / 8 * ND2_GPU_PITCH + i % 8;
            d->gpu[at] = five ? 0x83e0 : 0x07e0;
            d->gpu[ND2_GPU_WORDS+at] = 0xabff;
        }
        assert(issue8(d, &q, RS8_DRAW) == ND2_OK);
        for (unsigned i = 0; i < 64; ++i) {
            unsigned at = i / 8 * ND2_GPU_PITCH + i % 8;
            unsigned color = (c == 2 ? 0 : five ? 0x7c00 : 0xf800) |
                             (c == 1 ? 0 : five ? 0x03e0 : 0x07e0);
            assert(d->gpu[at] == (color | (five && a != 1 ? 0x8000 : 0)));
            assert(d->gpu[ND2_GPU_WORDS + at] == (plane ? (a == 0 ? 255 : a == 1 ? 0 : 191) : 0));
        }
    }
    const unsigned illegal[] = {10u << 2, 14u << 6, 3u << 10, 3u << 12, 3u << 14};
    for (unsigned i = 0; i < sizeof illegal / sizeof *illegal; ++i) {
        q.style.dither = RS8_GLIDE_EQ565 | illegal[i];
        assert(issue8(d, &q, RS8_DRAW) == ND2_UNSUPPORTED);
    }
    puts("RS-GPU: H5 add, subtract and reverse subtract on RGB565, A1 and auxiliary alpha OK");
    puts("RS-GPU: joint A1R5G5B5 mask, alpha threshold, destination alpha and D16 OK");
    puts("RS-GPU: auxiliary destination alpha, independent write masks and discard OK");
    puts("RS-GPU: 65536 W intervals, Z/W signed bias, constant comparison and D16 writeback OK");
}
