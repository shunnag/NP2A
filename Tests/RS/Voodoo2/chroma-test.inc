// Chroma and alpha-mask tests with different colours before and after
// texture modulation. Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static void chroma_probes(V2Card *card)
{
    const unsigned key = 2, mask = 1 << 13, rgb = 0x1070e0, range = 0x102080f0;
    static const struct { unsigned pixel, flags; bool reject; } cases[] = {
        {0x1070e0, 0, true}, {0x2080f0, 0, true}, {0x0f80f0, 0, false},
        {0x0f70f1, 8, true}, {0x216ff1, 8, false}, {0x216ff1, 7, true},
        {0x1172f1, 1, true}, {0x116fe1, 2, true}, {0x2172e1, 4, true},
        {0x1f73e0, 7, false}, {0x216fe1, 12, true}, {0x116ff1, 12, false},
    };
    for (unsigned n = 1; n <= 2; ++n) {
        configure(card, 64, 16, n == 2);
        for (unsigned j = 0; j < n; ++j) {
            V2Card *c = card+j;
            V2Surface s;
            REQUIRE(v2_surface(c, &s));
            uint16_t *p = c->frame + v2_index(&s, 1, 0, j);
            uint16_t *z = c->frame + v2_index(&s, 2, 0, j);
            unsigned fbz = V2_BACK | V2_RGB | V2_WRITE_Z | 1;
            REQUIRE(v2_put(c, V2_AX+8, 128) && v2_put(c, V2_AX+20, 128));
            REQUIRE(v2_put(c, V2_CLIP_X, 1) && v2_put(c, V2_CLIP_Y, 2));
            REQUIRE(v2_put(c, V2_FBZ, fbz | key) && v2_put(c, V2_COLOR_PATH, 2));
            REQUIRE(v2_put(c, V2_Z, 0x500 << 12) && v2_put(c, 0x134, rgb | 0xff000000u));
            for (unsigned k = 0; k < sizeof cases / sizeof *cases; ++k) {
                *p = 0x4567;
                *z = 0x7654;
                REQUIRE(v2_put(c, V2_NOP, 1) && v2_put(c, V2_COLOR1, cases[k].pixel));
                REQUIRE(v2_put(c, 0x138, range | (cases[k].flags << 24)));
                REQUIRE(v2_put(c, V2_TRI, 0));
                unsigned pixels = 2/n;
                REQUIRE(c->reg[V2_PIX_IN/4] == pixels);
                REQUIRE(c->reg[V2_CHROMA_FAIL/4] == (cases[k].reject ? pixels : 0));
                REQUIRE(c->reg[V2_PIX_OUT/4] == (cases[k].reject ? 0 : pixels));
                REQUIRE(*p == (cases[k].reject ? 0x4567 : v2_rgb(cases[k].pixel)));
                REQUIRE(*z == (cases[k].reject ? 0x7654 : 0x500));
            }
            // Equal RGB, different alpha. Z rejection wins over chroma,
            // then chroma wins over alpha. A failed test updates neither plane.
            REQUIRE(v2_put(c, 0x138, 0) && v2_put(c, V2_COLOR1, rgb));
            REQUIRE(v2_put(c, V2_FBZ, fbz | key | mask | V2_TEST_Z | V2_LT));
            REQUIRE(v2_put(c, V2_COLOR_PATH, 10) && v2_put(c, V2_NOP, 1));
            for (unsigned row = j; row < 2; row += n) {
                p[row/n*s.stride] = 0x1357;
                z[row/n*s.stride] = 0x100;
            }
            REQUIRE(v2_put(c, V2_TRI, 0));
            REQUIRE(c->reg[V2_Z_FAIL/4] == 2/n && !c->reg[V2_CHROMA_FAIL/4]);
            REQUIRE(v2_put(c, V2_FBZ, fbz | key | mask) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->reg[V2_CHROMA_FAIL/4] == 2/n && !c->reg[V2_ALPHA_FAIL/4]);
            REQUIRE(v2_put(c, V2_COLOR1, rgb+1) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->reg[V2_ALPHA_FAIL/4] == 2/n && !c->reg[V2_PIX_OUT/4]);
            REQUIRE(*p == 0x1357 && *z == 0x100);
            REQUIRE(v2_put(c, V2_COLOR1, (rgb+1) | 0x01000000) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->reg[V2_PIX_OUT/4] == 2/n && *z == 0x500);

            // Texture is red, modulation makes it black. Check the key
            // before multiplication, and alpha before inversion.
            REQUIRE(v2_put(c, V2_NOP, 1) && v2_put(c, 0x134, 0xff0000));
            REQUIRE(v2_put(c, V2_TEX_MODE, V2_REPLACE | V2_1555));
            REQUIRE(v2_put(c, V2_TEX, 0x7c00));
            REQUIRE(v2_put(c, V2_COLOR_PATH, V2_MUL_RGB | 4 | (1u << 25)));
            REQUIRE(v2_put(c, V2_TRI, 0) && c->reg[V2_CHROMA_FAIL/4] == 2/n);
            REQUIRE(v2_put(c, 0x134, 0) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->reg[V2_ALPHA_FAIL/4] == 2/n && !c->reg[V2_PIX_OUT/4]);
            REQUIRE(v2_put(c, V2_TEX, 0xfc00) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->reg[V2_PIX_OUT/4] == 2/n && !*p);
            // Reversing the product selects the iterated colour as the
            // chroma input, even though the same texture is still sampled.
            REQUIRE(v2_put(c, V2_COLOR_PATH, V2_MUL_TEX | 4) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->reg[V2_CHROMA_FAIL/4] == 4/n);
            // The colour adder can return local RGB while a texture
            // supplies the key. Keep sampling the otherwise unused TMU.
            REQUIRE(v2_put(c, V2_FBZ, fbz | key));
            REQUIRE(v2_put(c, V2_COLOR_PATH, V2_TEX_COLOR | 0x4110));
            REQUIRE(v2_put(c, V2_COLOR0, 0xffff00) && v2_put(c, 0x134, 0xff0000));
            REQUIRE(v2_put(c, V2_TRI, 0) && c->reg[V2_CHROMA_FAIL/4] == 6/n);
            REQUIRE(!*p);
            REQUIRE(v2_put(c, 0x134, 0xffff00) && v2_put(c, V2_TRI, 0));
            REQUIRE(*p == 0xffe0 && c->reg[V2_PIX_OUT/4] == 4/n);
            REQUIRE(v2_put(c, V2_COLOR1, 0x00ff00) && v2_put(c, V2_FILL, 0));
            REQUIRE(*p == 0x07e0 && c->reg[V2_PIX_OUT/4] == 6/n);
        }
    }
    puts("Voodoo2: exact key, inclusive and exclusive RGB ranges, texture and alpha mask order on 1 or 2 boards OK");
}
