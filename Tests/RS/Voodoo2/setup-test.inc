/* Independent pixel centres for packet 3. No geometry or gradient
 * builder is shared with the receiver.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static uint32_t bits(float value)
{
    uint32_t word;
    memcpy(&word, &value, 4);
    return word;
}

static void patch_vertex(V2Stream *s, unsigned *p, unsigned format, unsigned x, unsigned y)
{
    unsigned r = 8 + 4*x + 2*y, g = 200 - 4*x, b = 40 + 8*y;
    unsigned a = 100 + 3*x - 2*y;
    v2_push(s, V2_CMD+4*(*p)++, bits(x));
    v2_push(s, V2_CMD+4*(*p)++, bits(y));
    if (format & V2_P3_PACKED) {
        v2_push(s, V2_CMD+4*(*p)++, (a << 24) | (r << 16) | (g << 8) | b);
    } else {
        if (format & V2_P3_RGB) {
            v2_push(s, V2_CMD+4*(*p)++, bits(r));
            v2_push(s, V2_CMD+4*(*p)++, bits(g));
            v2_push(s, V2_CMD+4*(*p)++, bits(b));
        }
        if (format & V2_P3_A) v2_push(s, V2_CMD+4*(*p)++, bits(a + .75f));
    }
    v2_push(s, V2_CMD+4*(*p)++, bits(100+2*x+4*y));
    if (format & V2_P3_ST) {
        v2_push(s, V2_CMD+4*(*p)++, bits(x));
        v2_push(s, V2_CMD+4*(*p)++, bits(y));
    }
}

static void packet3(void)
{
    V2Card *c = calloc(2, sizeof *c);
    V2Stream *s = calloc(1, sizeof *s);
    REQUIRE(c && s);
    unsigned checked = 0;
    for (unsigned mode = 0; mode < 3; ++mode)  /* independent, strip, fan */
    for (unsigned attr = 0; attr < 7; ++attr)  /* RGBA, ST, RGBA or A with auxiliary writes */
    for (unsigned rule = 0; rule < 4; ++rule) {
        unsigned format = V2_P3_Z | (attr == 2 ? V2_P3_ST : V2_P3_RGB | V2_P3_A);
        bool aux = attr >= 3, only_alpha = attr >= 5;
        if (only_alpha) format &= ~V2_P3_RGB;
        if (attr == 1 || attr == 4 || attr == 6) format |= V2_P3_PACKED;
        if (mode == 2) format |= V2_P3_FAN;
        if (rule) format |= V2_P3_CULL;
        if (rule == 1 || rule == 3) format |= V2_P3_NEG;
        if (rule == 3) format |= V2_P3_FIXED_SIGN;
        configure(c, 32, 16, true);
        v2_fifo_setup(s, false);
        unsigned p = 0;
        v2_push(s, V2_CMD+4*p++, format | (2u << 29) | (mode ? (3 << 6) | 8 : 6 << 6) | 3);
        patch_vertex(s, &p, format, 0, 0);
        patch_vertex(s, &p, format, 32, 0);
        patch_vertex(s, &p, format, mode == 1 ? 0 : 32, 16);
        if (mode) {
            v2_push(s, V2_CMD+4*p++, 0xffffffff);  /* ignored padding */
            v2_push(s, V2_CMD+4*p++, 0xffffffff);
            v2_push(s, V2_CMD+4*p++, format | (1 << 6) | 16 | 3);
        } else {
            patch_vertex(s, &p, format, 0, 0);
            patch_vertex(s, &p, format, 32, 16);
        }
        patch_vertex(s, &p, format, mode == 1 ? 32 : 0, 16);
        if (!mode) {
            v2_push(s, V2_CMD+4*p++, 0xffffffff);
            v2_push(s, V2_CMD+4*p++, 0xffffffff);
        }
        v2_push(s, V2_INIT7, 0);
        for (int phase = 0; phase < 2; ++phase) {
            V2Card *b = c + phase;
            V2Surface view;
            REQUIRE(v2_surface(b, &view));
            b->pci |= V2_PCI_FIFO;
            REQUIRE(v2_put(b, V2_CLIP_X, 32) && v2_put(b, V2_CLIP_Y, 16));
            REQUIRE(v2_put(b, V2_FBZ, V2_WRITE_Z) && v2_put(b, V2_ZA, 0xffff) && v2_put(b, V2_FILL, 0));
            REQUIRE(v2_put(b, V2_COLOR_PATH, V2_CLAMP | (attr == 2 ? V2_TEX_COLOR : only_alpha ? 2 : 0)));
            REQUIRE(v2_put(b, V2_COLOR1, 0xff0000));
            REQUIRE(v2_put(b, V2_FBZ, V2_WRITE_Z | V2_RGB | (aux ? V2_ALPHA_PLANES : V2_TEST_Z | V2_LT)));
            if (attr == 2) {
                REQUIRE(v2_put(b, V2_TEX_MODE, V2_565 | V2_REPLACE));
                for (unsigned j = 0; j < 16*256; j += 2)
                    REQUIRE(v2_put(b, V2_TEX + 2*j, (j + 1) << 16 | j));
            }
            feed(b, s);
            unsigned culled = rule == 2 ? 2 : rule == 3 && mode == 1;
            REQUIRE(b->fifo.culled == culled && b->triangles == 2-culled);
            uint32_t triangles;
            REQUIRE(v2_get(b, V2_TRI_OUT, &triangles) && triangles == 2-culled);
            REQUIRE(b->fifo.packets[3] == 1u+!!mode && !b->fifo.stored && !b->rejected);
            for (unsigned y = phase; y < 16; y += 2) for (unsigned x = 0; x < 32; x++) {
                bool drawn = culled == 0 || (culled == 1 && x+2*y < 31);
                unsigned rgb = ((11+4*x+2*y) << 16) | ((198-4*x) << 8) | (44+8*y);
                unsigned color = attr == 2 ? y*256+x : only_alpha ? 0xf800 : v2_rgb(rgb);
                // The centre adds .5. The non-packed .75 crosses
                // the next integer only after interpolation.
                unsigned a = 100 + 3*x - 2*y + !(format & V2_P3_PACKED);
                unsigned za = aux ? a : 103+2*x+4*y;
                REQUIRE(b->frame[v2_index(&view,0,x,y)] == (drawn ? color : 0));
                REQUIRE(b->frame[v2_index(&view,2,x,y)] == (drawn ? za : 65535));
                checked++;
            }
        }
    }
    /* No draw until the packet is complete. Bad floating point values
       and orphan continuations must not consume a vertex. */
    configure(c, 32, 16, false);
    c->pci |= V2_PCI_FIFO;
    v2_fifo_setup(s, false);
    feed(c, s);
    const uint32_t sliver[] = {V2_P3_Z | (3 << 6) | 3, 0,0,0, bits(.0625f),0,bits(65535),
                               0,bits(16),0, (1u << 16) | (V2_COLOR1 << 1) | 1, 0xabcdef};
    for (unsigned j = 0; j < sizeof sliver/4; ++j) REQUIRE(v2_put(c, V2_CMD+4*j, sliver[j]));
    REQUIRE(c->fifo.degenerate == 1 && !c->fifo.stored && c->reg[V2_COLOR1/4] == 0xabcdef);

    const uint32_t invalid[] = {0x7f800000u,0xff800000u,0x7fc00000u,0x45000000u};
    for (unsigned j = 0; j < sizeof invalid / sizeof invalid[0]; ++j) {
        configure(c, 32, 16, false);
        c->pci |= V2_PCI_FIFO;
        v2_fifo_setup(s, false);
        feed(c, s);
        REQUIRE(v2_put(c, V2_CMD, 3 | (3 << 6)));
        for (int i = 1; i < 6; ++i) REQUIRE(v2_put(c,V2_CMD+4*i,bits(i)));
        REQUIRE(!c->fifo.packets[3] && !c->fifo.vertices);
        REQUIRE(!v2_put(c,V2_CMD+24,invalid[j]) && !c->fifo.vertices && !c->fragments);
    }
    configure(c, 32, 16, false);
    c->pci |= V2_PCI_FIFO;
    feed(c, s);
    REQUIRE(v2_put(c, V2_CMD, (1 << 6) | 16 | 3) && v2_put(c, V2_CMD+4, 0));
    REQUIRE(!v2_put(c, V2_CMD+8, 0) && !c->triangles);
    printf("Packet 3: %u RGB and Z/A pairs, independent/strip/fan, culling, RGB/A and ST OK\n", checked);
    free(s);
    free(c);
}
