// Direct Voodoo2 register writes. The scanout checks use independently
// calculated RGB565 words, without calling the rasterizer's fog helpers.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void fog_probes(V2Card *card)
{
    static const struct { unsigned mode, word; } cases[] = {
        {0x00, 0x001f}, {0x09, 0x780f}, {0x0b, 0x000f}, {0x0d, 0x7800}, {0x0f, 0},
        {0x11, 0x3817}, {0x19, 0x001f}, {0x21, 0xf81f}, {0x25, 0xf800},
        {0x01, 0x4017}, {0x81, 0x3818},
    };
    for (unsigned step = 1; step <= 2; ++step) {
        configure(card, 64, 16, step == 2);
        for (unsigned phase = 0; phase < step; ++phase) {
            V2Card *c = card + phase;
            V2Surface s;
            REQUIRE(v2_surface(c, &s));
            const unsigned fbz = V2_BACK | V2_RGB | 1;
            REQUIRE(v2_put(c, V2_AX + 8, 64*16) && v2_put(c, V2_AX + 20, 64*16));
            REQUIRE(v2_put(c, V2_CLIP_X, 4) && v2_put(c, V2_CLIP_Y, 4) && v2_put(c, V2_FBZ, fbz));
            REQUIRE(v2_put(c, V2_COLOR_PATH, 2 | V2_CLAMP) && v2_put(c, V2_COLOR1, 0xff0000ff));
            REQUIRE(v2_put(c, V2_FOG_COLOR, 0xff0000) && v2_put(c, V2_A, 127 << 12));
            REQUIRE(v2_put(c, V2_Z, 0x3fff << 12));
            // FBI 1/W = 15/16 selects entry 0 halfway to entry 1.
            // A subsequent TMU-only write must not affect it.
            REQUIRE(v2_put(c, V2_W | 0x400, 0x3c000000) && v2_put(c, V2_W | 0x800, 0));
            REQUIRE(v2_put(c, 0x160, 0xb8003e12));
            for (unsigned k = 0; k < sizeof cases / sizeof *cases; ++k) {
                REQUIRE(v2_put(c, V2_FOG, cases[k].mode) && v2_put(c, V2_TRI, 0));
                for (unsigned y = phase; y < 4; y += step)
                    for (unsigned x = 0; x < 4; ++x)
                        REQUIRE(c->frame[v2_index(&s, 1, x, y)] == cases[k].word);
            }

            // Reach the upper half of a pair by bias alone. The Z selector
            // above uses unbiased Z, including when the Z write is biased.
            REQUIRE(v2_put(c, V2_ZA, 512) && v2_put(c, V2_FBZ, fbz | V2_Z_BIAS | V2_WRITE_Z));
            REQUIRE(v2_put(c, V2_FOG, 1) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->frame[v2_index(&s, 1, 0, phase)] == 0xb808);
            REQUIRE(c->frame[v2_index(&s, 2, 0, phase)] == 0x41ff);
            REQUIRE(v2_put(c, V2_FOG, 0x11) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->frame[v2_index(&s, 1, 0, phase)] == 0x3817);
            REQUIRE(v2_put(c, V2_FBZ, fbz));

            // Interpolate across four successive knots at the pixel centres.
            static const uint16_t stops[] = {0x001f, 0x4017, 0x800f, 0xc007};
            REQUIRE(v2_put(c, 0x160, 0x40000000) && v2_put(c, 0x164, 0xc0008000));
            REQUIRE(v2_put(c, V2_W, 0x44000000) && v2_put(c, V2_W + 32, 0xf8000000));
            REQUIRE(v2_put(c, V2_FOG, 1) && v2_put(c, V2_TRI, 0));
            for (unsigned x = 0; x < 4; ++x)
                REQUIRE(c->frame[v2_index(&s, 1, x, phase)] == stops[x]);
            REQUIRE(v2_put(c, V2_W + 32, 0) && v2_put(c, V2_W, 0));
            REQUIRE(v2_put(c, 0x1dc, 0xff000000) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->frame[v2_index(&s, 1, 0, phase)] == 0xf800);

            // 63.5 straddles a red code boundary. Fog dithering works
            // independently of the final RGB dither and of the SLI phase.
            REQUIRE(v2_put(c, V2_W, 0x3c000000) && v2_put(c, 0x160, 0x3f04));
            REQUIRE(v2_put(c, V2_FOG, 0x41) && v2_put(c, V2_TRI, 0));
            for (unsigned y = phase; y < 4; y += step) for (unsigned x = 0; x < 4; ++x)
                REQUIRE(c->frame[v2_index(&s, 1, x, y)] == ((x ^ y) & 1 ? 0x4017 : 0x3817));

            // The destination multiplier still sees blue when fog has
            // replaced all source RGB with red. FASTFILL must stay white.
            REQUIRE(v2_put(c, V2_FOG, 0x25) && v2_put(c, V2_COLOR1, 0xffffff));
            REQUIRE(v2_put(c, V2_FILL, 0) && c->frame[v2_index(&s, 1, 0, phase)] == 0xffff);
            REQUIRE(v2_put(c, V2_COLOR1, 0xff) && v2_put(c, V2_ALPHA, 0xf010));
            REQUIRE(v2_put(c, V2_TRI, 0) && c->frame[v2_index(&s, 1, 0, phase)] == 0x001f);
            REQUIRE(v2_put(c, V2_ALPHA, 0x80000009) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->frame[v2_index(&s, 1, 0, phase)] == 0x001f);
            REQUIRE(v2_put(c, V2_A, 200 << 12) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->frame[v2_index(&s, 1, 0, phase)] == 0xf800);

            // Packet 1 loads the same table. Packet 3 supplies different
            // reciprocal W planes to the frame buffer and the texture unit.
            V2Stream *q = calloc(1, sizeof *q);
            REQUIRE(q && v2_put(c, V2_ALPHA, 0));
            v2_fifo_setup(q, false);
            unsigned p = 0;
            v2_push(q, V2_CMD + 4*p++, (1u << 16) | (V2_FOG << 1) | 1);
            v2_push(q, V2_CMD + 4*p++, 1);
            v2_push(q, V2_CMD + 4*p++, (2u << 16) | (0x160 << 1) | 0x8001);
            v2_push(q, V2_CMD + 4*p++, 0x40000000);
            v2_push(q, V2_CMD + 4*p++, 0xc0008000);
            v2_push(q, V2_CMD + 4*p++, V2_P3_WB | V2_P3_W0 | (3 << 6) | 3);
            for (unsigned i = 0; i < 3; ++i) {
                v2_push(q, V2_CMD + 4*p++, bits(i == 1 ? 8.f : 0.f));
                v2_push(q, V2_CMD + 4*p++, bits(i == 2 ? 8.f : 0.f));
                v2_push(q, V2_CMD + 4*p++, bits(i == 1 ? .0625f : 1.0625f));
                v2_push(q, V2_CMD + 4*p++, bits(.5f));
            }
            v2_push(q, V2_INIT7, 0);
            c->pci |= V2_PCI_FIFO;
            feed(c, q);
            free(q);
            for (unsigned y = phase; y < 4; y += step) for (unsigned x = 0; x < 4; ++x)
                REQUIRE(c->frame[v2_index(&s, 1, x, y)] == stops[x]);
        }
    }
    puts("Voodoo2: fog table, zones, selectors, constant and multipass factors, FIFO 1/3 OK");
}
