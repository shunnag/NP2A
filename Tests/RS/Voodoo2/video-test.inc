/* Synthetic CVG conformance checks. No vendor drivers, traces or ROMs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

// R=20, G=34, B=19 leave 7,6,5 low bits respectively (mod 16) in
// the scaled channels. The 2x2 thresholds change a different channel at
// each of the four sample positions. Z tests must not drop this precision.
static void dither_probes(V2Card *cards)
{
    static const uint16_t fine[4] = {0x1102, 0x1922, 0x1923, 0x1902};
    static const uint16_t bayer[16] = {
        0x1102, 0x1102, 0x1102, 0x1922, 0x1923, 0x1102, 0x1923, 0x1102,
        0x1102, 0x1923, 0x1102, 0x1902, 0x1923, 0x1102, 0x1923, 0x1102
    };
    static const unsigned paths[] = {2, 0, V2_MUL_TEX};
    for (unsigned n = 1; n <= 2; ++n) {
        configure(cards, 32, 16, n == 2);
        for (unsigned i = 0; i < n; ++i) {
            V2Card *c = cards + i;
            V2Surface s;
            REQUIRE(v2_surface(c, &s));
            REQUIRE(v2_put(c, V2_AX + 8, 16 * 16) && v2_put(c, V2_AX + 20, 16 * 16));
            REQUIRE(v2_put(c, V2_COLOR1, 0x142213) && v2_put(c, V2_RED, 20u << 12) &&
                    v2_put(c, V2_RED + 4, 34u << 12) && v2_put(c, V2_RED + 8, 19u << 12));
            REQUIRE(v2_put(c, V2_TEX_MODE, V2_565 | V2_REPLACE) && v2_put(c, V2_TEX, ~0u));
            REQUIRE(v2_put(c, V2_Z, 120u << 12));
            for (unsigned p = 0; p < 3; ++p)
            for (unsigned z = 0; z <= 1; ++z)
            for (unsigned d = 0; d < 3; ++d) {
                unsigned mode = V2_RGB | (d ? V2_DITHER : 0) | (d == 2 ? V2_SMALL : 0);
                if (z) mode |= V2_WRITE_Z | V2_TEST_Z | V2_GT | V2_EQ;
                REQUIRE(v2_put(c, V2_COLOR_PATH, paths[p]) && v2_put(c, V2_FBZ, mode));
                REQUIRE(v2_put(c, V2_TRI, 0));
                for (unsigned y = i; y < 4; y += n) for (unsigned x = 0; x < 4; ++x) {
                    uint16_t want = d == 2 ? fine[(x & 1) + 2 * (y & 1)] : d ? bayer[4*y+x] : 0x1102;
                    REQUIRE(c->frame[v2_index(&s, 0, x, y)] == want);
                    if (z) REQUIRE(c->frame[v2_index(&s, 2, x, y)] == 120);
                }
            }
        }
    }
}

// Exercise all 65,536 exponent/mantissa pairs at both ends of each
// interval. W=1/2 has depth 4096. Decreasing W by 1/64 per pixel from
// there gives a step of 256, starting halfway into the first pixel.
static void w_probes(V2Card *cards, V2Stream *cmd)
{
    REQUIRE(v2_w_value(0, 0) == 65535 && v2_w_value(-1, 0) == 0);
    REQUIRE(v2_w_value(1ll << 34, -1) == 0 && v2_w_value(1ll << 33, -5) == 4091);
    REQUIRE(v2_w_value(1 << 17, 40) == 65535);
    for (unsigned e = 0; e < 16; ++e) for (unsigned f = 0; f < 4096; ++f) {
        int64_t step = 1ll << (21-e);
        int64_t low = (4096 + f) * step;
        unsigned want = 4096 * (1+e) - f;
        if (want > 65535) want = 65535;
        REQUIRE(v2_w_value(low, 0) == want && v2_w_value(low + step - 1, 0) == want);
    }
    v2_fifo_setup(cmd, false);
    unsigned next = 0;
    v2_push(cmd, V2_CMD + 4*next++, 3 | (3 << 6) | V2_P3_WB | V2_P3_W0);
    for (unsigned i = 0; i < 3; ++i) {
        v2_push(cmd, V2_CMD + 4*next++, bits(i == 1 ? 16 : 0));
        v2_push(cmd, V2_CMD + 4*next++, bits(i == 2 ? 16 : 0));
        v2_push(cmd, V2_CMD + 4*next++, bits(i == 1 ? .25f : .50f));
        v2_push(cmd, V2_CMD + 4*next++, bits(1));
    }
    v2_push(cmd, V2_INIT7, 0);
    for (unsigned n = 1; n <= 2; ++n)
    for (unsigned fifo = 0; fifo <= 1; ++fifo) {
        configure(cards, 32, 16, n == 2);
        for (unsigned i = 0; i < n; ++i) {
            V2Card *c = cards + i;
            V2Surface s;
            REQUIRE(v2_surface(c, &s));
            unsigned mode = V2_USE_W | V2_TEST_Z | V2_LT | V2_WRITE_Z | V2_RGB;
            REQUIRE(v2_put(c, V2_FBZ, mode) && v2_put(c, V2_COLOR_PATH, 2));
            REQUIRE(v2_put(c, V2_CLIP_X, 32) && v2_put(c, V2_CLIP_Y, 16));
            REQUIRE(v2_put(c, V2_ZA, 0xffff) && v2_put(c, V2_FILL, 0));
            REQUIRE(v2_put(c, V2_COLOR1, 0xff0000) && v2_put(c, V2_Z, 0));
            if (fifo) {
                c->pci |= V2_PCI_FIFO;
                feed(c, cmd);
            } else {
                REQUIRE(v2_put(c, V2_AX + 8, 16 * 16) && v2_put(c, V2_AX + 20, 16 * 16));
                REQUIRE(v2_put(c, 0x400 + V2_W, 1 << 29) && v2_put(c, V2_W + 32, 0xff000000u));
                REQUIRE(v2_put(c, 0x800 + V2_W + 0x80, bits(1)) && v2_put(c, 0x800 + V2_W + 32, 0));
                REQUIRE(v2_put(c, V2_ALPHA, 15) && v2_put(c, V2_TRI, 0));
            }
            REQUIRE(c->reg[V2_W / 4] == 1u << 30 && !c->reg[(V2_W + 32) / 4]);
            REQUIRE(c->fbi_w[0] == 1 << 29 && c->fbi_w[1] == -(1 << 24));
            REQUIRE(v2_put(c, V2_COLOR1, 0xff) && v2_put(c, V2_TRI, 0) && c->rejected);
            for (unsigned y = i; y < 14; y += n) for (unsigned x = 0; x + y < 15; ++x) {
                REQUIRE(c->frame[v2_index(&s, 0, x, y)] == 0xf800);
                REQUIRE(c->frame[v2_index(&s, 2, x, y)] == 4224 + x * 256);
            }
            // Compare 5000 against the old W plane. After a pass the
            // hardware stores the new W (8192), never the constant.
            REQUIRE(v2_put(c, V2_FBZ, mode | V2_COMPARE_ZA));
            REQUIRE(v2_put(c, V2_ZA, 0x8a001388) && v2_put(c, 0x400 + V2_W, 1 << 28));
            REQUIRE(v2_put(c, 0x400 + V2_W + 32, 0));
            REQUIRE(v2_put(c, V2_ALPHA, fifo ? 0 : 15) && v2_put(c, V2_TRI, 0));
            for (unsigned y = i; y < 14; y += n) for (unsigned x = 0; x + y < 15; ++x) {
                unsigned old = 4224 + x * 256;
                REQUIRE(c->frame[v2_index(&s, 0, x, y)] == (5000 < old ? 0x001f : 0xf800));
                REQUIRE(c->frame[v2_index(&s, 2, x, y)] == (5000 < old ? 8192 : old));
            }
            REQUIRE(v2_put(c, V2_FBZ, mode | (1u << 21)) && !v2_put(c, V2_TRI, 0));
        }
    }
    memset(cmd, 0, sizeof *cmd);
}

static void video_probes(void)
{
    V2Card *c = calloc(2, sizeof *c);
    V2Stream *cmd = calloc(1, sizeof *cmd);
    REQUIRE(c && cmd);
    w_probes(c, cmd);
    dither_probes(c);
    configure(c, 640, 480, true);
    for (unsigned i = 0; i < 2; ++i) {
        V2Card *p = c + i;
        uint32_t result, init2 = p->reg[V2_INIT2/4];
        v2_power_on(p, true);
        REQUIRE(v2_put(p, V2_INIT5, 0) && v2_get(p, V2_INIT5, &result) && result == V2_CABLE);
        REQUIRE(!v2_put(p, V2_DAC, 0));
        p->pci |= V2_DAC_REMAP;
        REQUIRE(v2_put(p, V2_DAC, 0x70b) && v2_put(p, V2_DAC, 0xd00));
        REQUIRE(v2_get(p, V2_INIT2, &result) && result == 0x79);
        REQUIRE(v2_put(p, V2_DAC, 0x402) && v2_put(p, V2_DAC, 0x5a3) &&
                v2_put(p, V2_DAC, 0x52b) && v2_put(p, V2_DAC, 0x702));
        REQUIRE(v2_put(p, V2_DAC, 0xd00) && v2_get(p, V2_INIT2, &result) && result == 0xa3);
        REQUIRE(v2_put(p, V2_DAC, 0xd00) && v2_get(p, V2_INIT2, &result) && result == 0x2b);
        p->pci &= ~V2_DAC_REMAP;
        REQUIRE(v2_get(p, V2_INIT2, &result) && result == init2);
        REQUIRE(v2_put(p, V2_DIM, (482 << 16) + 639) && v2_put(p, V2_INIT3, 480u << 22));
        V2Surface s;
        REQUIRE(v2_surface(p, &s) && s.height == 480 && s.stride == 640 && s.phase == i);
        REQUIRE(v2_put(p, V2_INIT1, p->reg[V2_INIT1/4] | (i ? 0 : V2_OUTPUT | 1u << 29)));
        REQUIRE(v2_put(p, V2_TREX1, 0) && v2_tex_config(p) == (4 | 64 | (4 << 7)));
        REQUIRE(v2_put(p, V2_TREX1, 5u << 23) && v2_tex_config(p) == 0x101);
        REQUIRE(v2_put(p, V2_TREX1, 0));
    }
    REQUIRE(v2_linked(c, c+1));
    REQUIRE(v2_target(c, c->base + V2_INIT1, true) == 1);
    REQUIRE(v2_target(c, c[1].base, false) == 2);
    REQUIRE(v2_target(c, c->base, false) == 1);
    REQUIRE(v2_target(c, c->base + V2_LFB, false) == 1);
    REQUIRE(v2_target(c, c->base + V2_LFB + 2048, false) == 2);
    for (unsigned y = 0; y < 4; ++y) for (unsigned x = 0; x < 4; ++x) {
        REQUIRE(v2_dither(0xffffff, x, y, false) == 0xffff);
        REQUIRE(v2_dither(0, x, y, false) == 0);
    }
    REQUIRE(v2_z_value(-1, false, 0) == 0 && v2_z_value(-2, false, 0) == 65534);
    REQUIRE(v2_z_value(65536, false, 0) == 65535 && v2_z_value(65537, false, 0) == 1);
    REQUIRE(v2_z_value(-2, true, 1) == 1 && v2_z_value(65537, true, -1) == 65534);
    REQUIRE(v2_z_value(1, true, -10) == 0 && v2_z_value(65534, false, 10) == 65535);
    // A swap is a drawing barrier. Write an entire tile row to page 1,
    // then send a second colour to the new back buffer before the edge.
    v2_fifo_setup(cmd, false);
    for (unsigned i = 0; i < 2; ++i) {
        V2Card *p = c + i;
        p->pci |= V2_PCI_FIFO;
        REQUIRE(v2_put(p, V2_BLT_SIZE, (9 << 16) | 511));
        REQUIRE(v2_put(p, V2_BLT_DST, 80 << 16));
        REQUIRE(v2_put(p, V2_BLT_COLOR, 0x1248));
        REQUIRE(v2_put(p, V2_BLT_CMD, 0x80000003u));
        REQUIRE(v2_put(p, V2_BLT_DST, 1023 << 16) && !v2_put(p, V2_BLT_CMD, 0x80000003u));
        REQUIRE(p->frame[80*2048-1] == 0 && p->frame[80*2048] == 0x1248 &&
                p->frame[90*2048-1] == 0x1248 && p->frame[90*2048] == 0);
        REQUIRE(v2_put(p, V2_FBZ, 1 | V2_DITHER_SUB | V2_BACK | V2_RGB) &&
                v2_put(p, V2_CLIP_X, 640) && v2_put(p, V2_CLIP_Y, 480));
        feed(p, cmd);
        const unsigned stream[] = {
            (3 << 16) | 0x8001 | (V2_STIPPLE << 1), ~0u, 0, 0x00ff00,
            (1 << 16) | 1 | (V2_SWAP << 1), 1,
            (1 << 16) | 1 | (V2_FILL << 1), 0
        };
        for (unsigned j = 0; j < sizeof stream / 4; ++j) REQUIRE(v2_put(p, V2_CMD+j*4, stream[j]));
        REQUIRE(!p->front && p->pending && !p->frame[0] && p->fifo.stored == 2);
    }
    REQUIRE(v2_vblank(c, c+1));
    for (unsigned i = 0; i < 2; ++i) {
        V2Card *p = c + i;
        REQUIRE(p->front == 1 && !p->pending && !p->fifo.stored && p->frame[0] == 0x07e0);
        REQUIRE(p->frame[80*2048] == 0x1248);
        REQUIRE(v2_put(p, V2_INIT7, V2_EN) && v2_put(p, V2_INIT7, V2_EN | V2_OFFSCREEN));
    }
    puts("Video: DAC remap, SLI strap and timing, SGRAM, FIFO swap barrier OK");
    free(cmd);
    free(c);
}
