// Packed LFB inputs with precomputed frame and auxiliary buffer words.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void lfb_probes(V2Card *card)
{
    // Red=31, green=33, blue=3 after quantization. The unused
    // channel is deliberately nonzero in the xRGB and RGBx cases.
    static const struct { unsigned fmt; uint32_t lane[4]; } cases[] = {
        { 0, {0xfc23, 0x1c3f, 0xfc23, 0x1c3f}},
        { 1, {0xfe03, 0x8e1f, 0xfc07, 0x1c3f}},
        { 2, {0xfe03, 0x8e1f, 0xfc07, 0x1c3f}},
        { 4, {0x79ff8418, 0x791884ff, 0xff841879, 0x1884ff79}},
        { 5, {0x79ff8418, 0x791884ff, 0xff841879, 0x1884ff79}},
        {12, {0x5768fc23, 0x57681c3f, 0x5768fc23, 0x57681c3f}},
        {13, {0x57687e03, 0x57680e1f, 0x5768fc06, 0x57681c3e}},
        {14, {0x5768fe03, 0x57688e1f, 0x5768fc07, 0x57681c3f}},
        {15, {0x5768, 0x5768, 0x5768, 0x5768}},
    };
    for (unsigned step = 1; step <= 2; ++step) {
        configure(card, 64, 16, step == 2);
        for (unsigned phase = 0; phase < step; ++phase) {
            V2Card *c = card + phase;
            V2Surface s;
            REQUIRE(v2_surface(c, &s));
            for (unsigned k = 0; k < sizeof cases / sizeof *cases; ++k) {
                unsigned fmt = cases[k].fmt;
                bool pair = fmt < 4 || fmt == 15;
                unsigned line = 2 + phase;
                unsigned off = V2_LFB + (1024 * line + 6) * (pair ? 2 : 4);
                uint16_t *rgb = c->frame + v2_index(&s, 1, 6, line);
                uint16_t *za = c->frame + v2_index(&s, 2, 6, line);
                for (unsigned lane = 0; lane < 4; ++lane) {
                    REQUIRE(v2_put(c, V2_LFB_MODE, 16 | fmt | (lane << 9)));
                    for (unsigned alpha = 0; alpha < 2; ++alpha) {
                        // Raw writes ignore the framebuffer masks and tests.
                        REQUIRE(v2_put(c, V2_FBZ, alpha ? V2_ALPHA_PLANES : V2_TEST_Z));
                        uint32_t word = cases[k].lane[lane];
                        rgb[0] = rgb[1] = 0x1357;
                        za[0] = za[1] = 0x2468;
                        uint32_t before = c->reg[V2_PIX_OUT/4];
                        if (step == 2) REQUIRE(v2_put(card + !phase, V2_LFB_MODE, 16 | fmt | (lane << 9)) &&
                                               v2_put(card + !phase, off, ~word));
                        REQUIRE(v2_put(c, off, word));
                        REQUIRE(rgb[0] == (fmt == 15 ? 0x1357 : 0xfc23));
                        REQUIRE(rgb[1] == (fmt < 4 ? 0 : 0x1357));
                        unsigned expected = fmt >= 12 ? 0x5768 : 0x2468;
                        if (alpha && (fmt == 2 || fmt == 5 || fmt == 14)) expected = fmt == 5 ? 0x79 : 255;
                        REQUIRE(za[0] == expected);
                        REQUIRE(za[1] == (fmt == 15 || (fmt == 2 && alpha) ? 0 : 0x2468));
                        REQUIRE(c->reg[V2_PIX_OUT/4] == before + (fmt == 15 ? 0 : pair ? 2 : 1));
                        // The same inputs now feed the pixel pipeline.
                        // Missing components come from color1 or zaColor.
                        unsigned raw = 16 | fmt | (lane << 9);
                        REQUIRE(v2_put(c, V2_LFB_MODE, raw | V2_LFB_PIPE));
                        REQUIRE(v2_put(c, V2_FBZ, V2_RGB | V2_WRITE_Z | (alpha ? V2_ALPHA_PLANES : 0)));
                        REQUIRE(v2_put(c, V2_COLOR1, 0x888040) && v2_put(c, V2_ZA, 0x4e003216));
                        rgb[0] = rgb[1] = 0x1357;
                        za[0] = za[1] = 0x2468;
                        REQUIRE(v2_put(c, off, word));
                        REQUIRE(rgb[0] == (fmt == 15 ? 0x8c08 : 0xfc23));
                        REQUIRE(rgb[1] == (fmt == 15 ? 0x8c08 : pair ? 0 : 0x1357));
                        unsigned a = fmt == 5 ? 0x79 : fmt == 2 || fmt == 14 ? 255 : 0x4e;
                        REQUIRE(za[0] == (alpha ? a : fmt >= 12 ? 0x5768 : 0x3216));
                        if (pair) REQUIRE(za[1] == (alpha ? (fmt == 2 ? 0 : 0x4e) : (fmt == 15 ? 0 : 0x3216)));
                        else REQUIRE(za[1] == 0x2468);
                        REQUIRE(v2_put(c, V2_LFB_MODE, raw));
                    }
                }
            }
        }
    }

    // The read port always packs two pixels. Bottom-up scanout changes
    // the responding board as well as the local row.
    configure(card, 64, 16, true);
    uint32_t word;
    for (unsigned i = 0; i < 2; ++i) {
        V2Card *c = card+i;
        REQUIRE(v2_put(c, V2_INIT3, 15u << 22));
        REQUIRE(v2_put(c, V2_LFB_MODE, 0x2000 | 5));
        REQUIRE(v2_put(c, V2_LFB, 0xffff0000) && v2_put(c, V2_LFB+4, 0xff0000ff));
        REQUIRE(v2_put(c, V2_LFB+4096, 0xff00ff00));
    }
    REQUIRE(v2_target_count(card, 2, card->base+V2_LFB, false) == 2);
    REQUIRE(v2_target_count(card, 2, card->base+V2_LFB+2048, false) == 1);
    REQUIRE(v2_get(card+1, V2_LFB, &word) && word == 0x001ff800);
    REQUIRE(v2_get(card, V2_LFB+2048, &word) && word == 0x07e0);
    REQUIRE(v2_put(card+1, V2_LFB_MODE, 0x2000 | 0x200 | 0x8000 | 0x10000 | 5));
    REQUIRE(v2_get(card+1, V2_LFB, &word) && word == 0x00f81f00);

    configure(card, 64, 16, false);
    REQUIRE(v2_put(card, V2_LFB_MODE, 0x1800 | 12));
    REQUIRE(v2_put(card, V2_LFB, 0x123400f8));
    REQUIRE(card->frame[0] == 0xf800 && card->frame[1] == 0);
    REQUIRE(v2_put(card, V2_LFB_MODE, V2_READ_Z | 0x200 | 0x18000 | 12));
    REQUIRE(v2_get(card, V2_LFB, &word) && word == 0x1234);
    // Format 4 ignores the halfword swap, including with byte reversal.
    REQUIRE(v2_put(card, V2_LFB_MODE, 0x1800 | 4));
    REQUIRE(v2_put(card, V2_LFB+4, 0x00ff00ab));
    REQUIRE(card->frame[1] == 0x07e0);
    REQUIRE(v2_put(card, V2_LFB_MODE, 0x800 | 2));
    REQUIRE(v2_host_write(card, V2_LFB, 0x7fff, 0xffff));
    REQUIRE(card->frame[0] == 0xf800 && card->frame[1] == 0xffff);
    REQUIRE(!v2_host_write(card, V2_LFB, 0, 0x00ffffff));
    REQUIRE(card->frame[0] == 0xf800 && card->frame[1] == 0xffff);
    REQUIRE(v2_put(card, V2_LFB_MODE, 0x200));
    REQUIRE(v2_host_write(card, V2_LFB, 0xf800, 0xff00));
    REQUIRE(card->frame[0] == 0xf81f && card->frame[1] == 0xffff);
    REQUIRE(v2_put(card, V2_LFB_MODE, 5) && !v2_host_write(card, V2_LFB, 0, 0xffff));
    REQUIRE(card->frame[0] == 0xf81f && card->frame[1] == 0xffff);

    // Dither at the final screen position for wide writes. Check an
    // independent high byte of an adjacent stored 565 pixel survives.
    REQUIRE(v2_put(card, V2_FBZ, V2_DITHER));
    REQUIRE(v2_put(card, V2_LFB, 0xff808080) && v2_put(card, V2_LFB + 4, 0xff808080));
    REQUIRE(card->frame[0] == 0x7bef && card->frame[1] == 0x8410);
    REQUIRE(v2_put(card, V2_LFB_MODE, 0));
    REQUIRE(v2_host_write(card, V2_LFB, 0x001f, 0xff));
    REQUIRE(card->frame[0] == 0x7b1f && card->frame[1] == 0x8410);
    REQUIRE(v2_put(card, V2_FBZ, 0));
    for (unsigned v = 0; v < 65536; v += 2) {
        uint32_t pair = v | ((v+1u) << 16);
        REQUIRE(v2_put(card, V2_LFB_MODE, 0x200) && v2_put(card, V2_LFB, pair));
        REQUIRE(v2_get(card, V2_LFB, &word) && word == pair);
        REQUIRE(v2_put(card, V2_LFB_MODE, 1) && v2_put(card, V2_LFB, pair));
        for (unsigned i = 0; i < 2; ++i) {
            unsigned w = v+i;
            REQUIRE(card->frame[i] == (((w & 0x7fe0) << 1) | ((w & 0x200) >> 4) | (w & 31)));
        }
    }
    // Surface layout with room for two full pages, but no auxiliary page.
    configure(card, 1024, 768, false);
    for (unsigned fmt = 0; fmt < 16; ++fmt) {
        REQUIRE(v2_put(card, V2_LFB_MODE, fmt));
        REQUIRE(v2_put(card, V2_LFB, 0) == (fmt <= 2 || fmt == 4 || fmt == 5));
    }
    REQUIRE(v2_put(card, V2_FBZ, V2_ALPHA_PLANES));
    REQUIRE(v2_put(card, V2_LFB_MODE, 5) && !v2_put(card, V2_LFB, 0xffffffff));
    REQUIRE(!card->frame[0]);

    // An invalid final pixel must not leave an earlier colour or Z
    // behind. A wide packet may end on an odd X.
    V2Stream *stream = calloc(1, sizeof *stream);
    REQUIRE(stream);
    v2_fifo_setup(stream, true);
    for (unsigned x = 62; x <= 63; ++x) {
        configure(card, 64, 16, false);
        V2Surface s;
        REQUIRE(v2_surface(card, &s));
        card->pci |= V2_PCI_FIFO;
        REQUIRE(v2_put(card, V2_LFB_MODE, 12));
        feed(card, stream);
        REQUIRE(v2_put(card, V2_CMD, 0x80000015) && v2_put(card, V2_CMD+4, 4096 + 4*x));
        REQUIRE(v2_put(card, V2_CMD+8, 0xbbaa1111) && v2_put(card, V2_CMD+12, 0xccdd2222));
        REQUIRE(v2_put(card, V2_CMD_BUMP, 4) == (x == 62));
        REQUIRE(card->frame[64+62] == (x == 62 ? 0x1111 : 0));
        REQUIRE(card->frame[64+63] == (x == 62 ? 0x2222 : 0));
        REQUIRE(card->frame[2*s.words+64+62] == (x == 62 ? 0xbbaa : 0));
        REQUIRE(card->frame[2*s.words+64+63] == (x == 62 ? 0xccdd : 0));
    }
    free(stream);
    puts("Voodoo2: 9 raw LFB formats, 4 colour orders, alpha, Z, byte lanes, SLI and FIFO 5 OK");
}

// Pixel processing is selected by lfbMode bit 8, independent of the
// triangle colour source and draw buffer.
static void lfb_pipeline_probes(V2Card *card)
{
    const unsigned mode = V2_LFB_PIPE | 16;
    const unsigned both = V2_RGB | V2_WRITE_Z;
    for (unsigned n = 1; n <= 2; ++n) {
        configure(card, 64, 16, n == 2);
        for (unsigned j = 0; j < n; ++j) {
            V2Card *c = card + j;
            V2Surface s;
            REQUIRE(v2_surface(c, &s));
            unsigned y = j+4, off = V2_LFB + (15-y)*2048;
            uint16_t *rgb = c->frame + v2_index(&s, 1, 0, y);
            uint16_t *z = c->frame + v2_index(&s, 2, 0, y);
            // LFB writes use the FBI origin with the pipeline on. The
            // same address on the read port uses the independent LFB origin.
            REQUIRE(v2_put(c, V2_INIT3, 15u << 22) && v2_put(c, V2_LFB_MODE, mode | 15));
            REQUIRE(v2_put(c, V2_CLIP_X, 0x10003) && v2_put(c, V2_CLIP_Y, 0x40006));
            REQUIRE(v2_put(c, V2_ZA, 0xff000123) && v2_put(c, V2_COLOR1, 0x0000ff));
            unsigned flags = both | 1 | V2_Y_FLIP | V2_TEST_Z | V2_LT | V2_Z_BIAS | V2_USE_W;
            REQUIRE(v2_put(c, V2_FBZ, flags));
            REQUIRE(v2_put(c, V2_STIPPLE, 0x80402010));
            for (unsigned i = 0; i < 4; ++i) z[i] = 0x3000;
            REQUIRE(v2_put(c, off, 0x20001000) && v2_put(c, off+4, 0x10003000));
            REQUIRE(!rgb[0] && rgb[1] == 0x001f && !rgb[2] && !rgb[3]);
            REQUIRE(z[0] == 0x3000 && z[1] == 0x2000 && z[2] == 0x3000 && z[3] == 0x3000);
            REQUIRE(c->reg[V2_STIPPLE/4] == 0x01008042);
            REQUIRE(c->reg[V2_Z_FAIL/4] == 1 && c->reg[V2_PIX_OUT/4] == 1 && !c->reg[V2_PIX_IN/4]);
            REQUIRE(v2_put(c, V2_FBZ, flags | V2_COMPARE_ZA));
            REQUIRE(v2_put(c, off+4, 0x1111abcd) && rgb[2] == 0x001f && z[2] == 0xabcd);
            uint32_t word;
            REQUIRE(v2_put(c, V2_LFB_MODE, mode | 15 | 64 | V2_LFB_FLIP));
            REQUIRE(v2_get(c, off, &word) && word == 0x001f0000);
            REQUIRE(!c->frame[v2_index(&s, 0, 1, y)]);

            off = V2_LFB + y*2048;
            unsigned wide = V2_LFB + y*4096;
            REQUIRE(v2_put(c, V2_FBZ, both | V2_STIPPLE_ENABLE));
            REQUIRE(v2_put(c, V2_LFB_MODE, mode | V2_LFB_FLIP));
            REQUIRE(v2_put(c, V2_STIPPLE, 0x80000000));
            REQUIRE(v2_put(c, off, 0xf80007e0) && rgb[0] == 0x07e0 && rgb[1] == 0x001f);
            REQUIRE(z[0] == 0x0123 && z[1] == 0x2000 && c->reg[V2_STIPPLE/4] == 2);
            REQUIRE(v2_put(c, V2_FBZ, both | V2_STIPPLE_ENABLE | V2_STIPPLE_PATTERN));
            REQUIRE(v2_put(c, V2_STIPPLE, 0x40404040));
            REQUIRE(v2_put(c, off, 0xf800001f) && rgb[0] == 0x07e0 && rgb[1] == 0xf800);
            REQUIRE(c->reg[V2_STIPPLE/4] == 0x40404040);

            // Chroma, alpha mask and alpha function reject in order.
            REQUIRE(v2_put(c, V2_NOP, 1) && v2_put(c, V2_LFB_MODE, mode | 5));
            REQUIRE(v2_put(c, V2_FBZ, both | V2_CHROMA | V2_ALPHA_MASK));
            REQUIRE(v2_put(c, V2_CHROMA_KEY, 0x00ff00));
            REQUIRE(v2_put(c, V2_ALPHA, 0x80000009) && v2_put(c, V2_ZA, 0x8888));
            REQUIRE(v2_put(c, wide, 0x1000ff00) && v2_put(c, wide, 0x100000ff));
            REQUIRE(v2_put(c, wide, 0x7f0000ff));
            REQUIRE(c->reg[V2_CHROMA_FAIL/4] == 1 && c->reg[V2_ALPHA_FAIL/4] == 2);
            REQUIRE(rgb[0] == 0x07e0 && z[0] == 0x0123 && !c->reg[V2_PIX_OUT/4]);
            REQUIRE(v2_put(c, wide, 0x810000ff) && rgb[0] == 0x001f && z[0] == 0x8888);

            // Alpha 128 with the destination blue. Read destination
            // alpha before changing the same auxiliary word.
            REQUIRE(v2_put(c, V2_FBZ, both | V2_ALPHA_PLANES));
            REQUIRE(v2_put(c, V2_ALPHA, 0x445110) && v2_put(c, wide, 0x80ff0000));
            REQUIRE(rgb[0] == 0x800f && z[0] == 0xff);
            REQUIRE(v2_put(c, V2_ALPHA, 0x040310) && v2_put(c, wide, 0x40ffffff));
            REQUIRE(rgb[0] == 0xffff && z[0] == 0x40);
            REQUIRE(v2_put(c, wide, 0x20ffffff) && rgb[0] == 0x4208 && z[0] == 0x20);

            // Format 12 supplies its own Z. W=15/16 hits the middle
            // of the first fog interval. zaColor selects the far end.
            REQUIRE(v2_put(c, V2_ALPHA, 0) && v2_put(c, V2_FBZ, both));
            REQUIRE(v2_put(c, V2_FOG, 1) && v2_put(c, V2_FOG_COLOR, 0xff0000));
            REQUIRE(v2_put(c, V2_FOG_TABLE, 0xb8003e12) && v2_put(c, V2_FOG_TABLE+124, 0xff000000));
            REQUIRE(v2_put(c, V2_ZA, 0) && v2_put(c, V2_LFB_MODE, mode | 12));
            REQUIRE(v2_put(c, wide, 0xf000001f) && rgb[0] == 0x4017 && z[0] == 0xf000);
            REQUIRE(v2_put(c, V2_LFB_MODE, mode | 12 | V2_LFB_W_ZA));
            REQUIRE(v2_put(c, wide, 0xf000001f) && rgb[0] == 0xf800 && z[0] == 0xf000);
            REQUIRE(v2_put(c, V2_FOG, 0x11) && v2_put(c, wide, 0x3fff001f));
            REQUIRE(rgb[0] == 0x3817 && z[0] == 0x3fff);

            // Masked 16-bit writes test only the addressed pixel. A
            // depth-only pass must not invalidate the scanout cache.
            REQUIRE(v2_put(c, V2_FOG, 0) && v2_put(c, V2_FBZ, V2_WRITE_Z));
            REQUIRE(v2_put(c, V2_LFB_MODE, mode | 15 | V2_LFB_SWAP));
            uint64_t generation = c->generation[1];
            REQUIRE(v2_host_write(c, off, 0xbeef, 0xffff));
            REQUIRE(c->generation[1] == generation && z[0] == 0x3fff && z[1] == 0xbeef);
            REQUIRE(!v2_host_write(c, off, 0x12345678, 0x00ffffff));
            REQUIRE(z[0] == 0x3fff && z[1] == 0xbeef);
            REQUIRE(v2_put(c, V2_FBZ, both | V2_TEST_Z | V2_ALPHA_PLANES));
            REQUIRE(!v2_put(c, off, 0) && z[0] == 0x3fff && z[1] == 0xbeef);
        }
    }
    // A posted LFB write uses the mode and destination that are active
    // when it reaches the head of the queue, after the synchronized swap.
    configure(card, 64, 16, false);
    V2Surface s;
    REQUIRE(v2_surface(card, &s));
    card->pci |= V2_PCI_FIFO;
    REQUIRE(v2_put(card, V2_INIT0, V2_HOST_EN | V2_HOST_LFB));
    REQUIRE(v2_host_write(card, V2_SWAP, 1, UINT32_MAX));
    REQUIRE(v2_host_write(card, V2_LFB_MODE, mode | 5, UINT32_MAX));
    REQUIRE(v2_host_write(card, V2_FBZ, both, UINT32_MAX));
    REQUIRE(v2_host_write(card, V2_ZA, 0x1234, UINT32_MAX));
    REQUIRE(v2_host_write(card, V2_LFB + 4, 0xff00ff00, UINT32_MAX));
    REQUIRE(card->host.used == 4 && !card->frame[1] && !card->frame[s.words+1]);
    REQUIRE(v2_vblank(card, NULL) && !card->host.used && card->front == 1);
    REQUIRE(card->frame[1] == 0x07e0 && card->frame[2*s.words+1] == 0x1234);
    REQUIRE(!card->frame[s.words+1] && !card->generation[1] && card->generation[0] == 1);

    // A packet with an invalid last destination must not even rotate
    // the stipple register. A valid packet processes the words in order.
    V2Stream *q = calloc(1, sizeof *q);
    REQUIRE(q);
    v2_fifo_setup(q, true);
    for (unsigned x = 62; x < 64; ++x) {
        configure(card, 64, 16, false);
        card->pci |= V2_PCI_FIFO;
        REQUIRE(v2_put(card, V2_LFB_MODE, mode | 5));
        REQUIRE(v2_put(card, V2_FBZ, both | V2_STIPPLE_ENABLE));
        REQUIRE(v2_put(card, V2_STIPPLE, 0x40000000) && v2_put(card, V2_ZA, 0x3333));
        feed(card, q);
        REQUIRE(v2_put(card, V2_CMD, 0x80000015) && v2_put(card, V2_CMD+4, x*4));
        REQUIRE(v2_put(card, V2_CMD+8, 0xff00ff00) && v2_put(card, V2_CMD+12, 0xffff0000));
        REQUIRE(v2_put(card, V2_CMD_BUMP, 4) == (x == 62));
        REQUIRE(card->reg[V2_STIPPLE/4] == (x == 62 ? 1u : 0x40000000u));
        REQUIRE(card->reg[V2_PIX_OUT/4] == (x == 62));
        REQUIRE(!card->frame[s.words+62] && !card->frame[2*s.words+62]);
        REQUIRE(card->frame[s.words+63] == (x == 62 ? 0xf800 : 0));
        REQUIRE(card->frame[2*s.words+63] == (x == 62 ? 0x3333 : 0));
    }
    free(q);
    puts("Voodoo2: pipelined LFB clipping, stipple, Z, key, alpha, blend, fog, masks and SLI OK");
}
