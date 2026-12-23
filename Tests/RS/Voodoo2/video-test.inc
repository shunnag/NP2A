/* Synthetic CVG conformance checks. No vendor drivers, traces or ROMs.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

static void video_probes(void)
{
    V2Card *c = calloc(2, sizeof *c);
    V2Stream *cmd = calloc(1, sizeof *cmd);
    REQUIRE(c && cmd);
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
