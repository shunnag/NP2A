/* Legacy PCI registers and the alpha path. All inputs are synthetic.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

static void direct_test(void)
{
    V2Card *card = calloc(2, sizeof *card);
    REQUIRE(card);
    uint32_t x = 42;
    REQUIRE(!v2_fixed(0x7fc12345, 12, &x) && !v2_fixed(0xff800000, 12, &x) && x == 42);
    REQUIRE(v2_fixed(0x80000001, 30, &x) && !x);
    REQUIRE(v2_fixed(0x7f7fffff, 30, &x) && !x);
    REQUIRE(v2_fixed(0xbfc00000, 4, &x) && x == (uint32_t)-24);
    REQUIRE(v2_argb(V2_4444, 0x1234) == 0x11223344);
    REQUIRE(v2_argb(V2_1555, 0x7c00) == 0x00ff0000);
    REQUIRE(v2_argb(V2_1555, 0x83ff) == 0xff00ffff);
    REQUIRE(v2_argb(V2_565, 0x07e0) == 0xff00ff00);
    REQUIRE(v2_blend(0x0210, 0, 0x4299ed, 0xf81f) == 0x4200ed);
    REQUIRE(v2_blend(0x0610, 0, 0x4299ed, 0xf81f) == 0x009900);
    REQUIRE(v2_blend(0x2010, 0, 0xff00ff, 0xffff) == 0xff00ff);
    REQUIRE(v2_blend(0x6010, 0, 0xff00ff, 0xffff) == 0x00ff00);
    REQUIRE(v2_blend(0x0210, 0, 0x808080, 0x8410) == 0x424142);

    for (unsigned count = 1; count <= 2; ++count) {
        configure(card, 640, 480, count == 2);
        for (unsigned i = 0; i < count; ++i) {
            V2Card *c = card + i;
            V2Surface s;
            REQUIRE(v2_surface(c, &s));
            REQUIRE(v2_put(c, V2_INIT3, 1));
            REQUIRE(v2_put(c, 0x200088, 0x49400000)); // 786432.0 snap bias
            REQUIRE(!c->reg[V2_AX / 4]);
            REQUIRE(v2_put(c, 0x200090, 0x41000000)); // B = (8,0)
            REQUIRE(v2_put(c, 0x20009c, 0x41000000)); // C = (0,8)
            REQUIRE(v2_put(c, 0x2000a4, 0xbf800000)); // dR/dx = -1
            REQUIRE(c->reg[0x40 / 4] == (uint32_t)-4096);
            REQUIRE(v2_put(c, 0x2000a4, 0));
            REQUIRE(v2_put(c, 0x2000c4, 0x42c80000)); // Z = 100
            REQUIRE(v2_put(c, 0x2000d0, 0x43000000)); // A = 128
            REQUIRE(c->reg[0x30 / 4] == 128 * 4096);
            REQUIRE(!v2_put(c, 0x2000d0, 0x7f800000));
            REQUIRE(c->reg[0x30 / 4] == 128 * 4096);
            REQUIRE(v2_put(c, 0x2008f4, 0x3f800000)); // TMU0 W
            REQUIRE(c->reg[V2_W / 4] == (1u << 30));
            REQUIRE(!v2_put(c, 0x2008a0, 0)); // R belongs to the FBI
            REQUIRE(v2_put(c, V2_CLIP_X, 8) && v2_put(c, V2_CLIP_Y, 8));
            REQUIRE(v2_put(c, V2_FBZ, V2_RGB | V2_BACK | V2_WRITE_Z));
            REQUIRE(v2_put(c, V2_COLOR1, 0x0000ff) && v2_put(c, V2_ZA, 200));
            REQUIRE(v2_put(c, V2_FILL, 0));
            unsigned back = v2_index(&s, 1, 0, i), z = v2_index(&s, 2, 0, i);
            REQUIRE(c->frame[back] == 31 && c->frame[z] == 200);
            REQUIRE(v2_put(c, V2_COLOR1, 0xff0000) && v2_put(c, V2_COLOR_PATH, 2));
            REQUIRE(v2_put(c, V2_FBZ, V2_RGB | V2_BACK | V2_WRITE_Z | V2_TEST_Z | V2_LT));
            REQUIRE(v2_put(c, V2_ALPHA, 0x80000009)); // A > 128
            REQUIRE(v2_put(c, 0x200100, 0x42800000));
            REQUIRE(c->reg[V2_ALPHA_FAIL / 4] && c->frame[back] == 31 && c->frame[z] == 200);
            REQUIRE(v2_put(c, V2_ALPHA, 0x8000511d)); // A >= 128, src A and 1-A
            REQUIRE(v2_put(c, 0x200100, 0x42800000));
            REQUIRE(c->frame[back] == 0x800f && c->frame[z] == 100);
            REQUIRE(v2_put(c, 0x30, 0xff000) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->frame[back] == 0x800f && c->reg[V2_Z_FAIL / 4]);
            REQUIRE(v2_put(c, V2_ALPHA, 0x00002310) && !v2_put(c, V2_TRI, 0));

            REQUIRE(v2_put(c, V2_FBZ, V2_RGB | V2_BACK));
            REQUIRE(v2_put(c, V2_TEX_MODE, V2_1555 | V2_REPLACE));
            REQUIRE(v2_put(c, V2_COLOR_PATH, V2_TEX_COLOR | 4));
            REQUIRE(v2_put(c, V2_ALPHA, 0x5110));
            REQUIRE(v2_put(c, V2_TEX, 0xffff03e0));
            REQUIRE(v2_put(c, V2_TRI, 0) && c->frame[back] == 0x800f);
            REQUIRE(v2_put(c, V2_TEX, 0x000083e0));
            REQUIRE(v2_put(c, V2_TRI, 0) && c->frame[back] == 0x07e0);
            REQUIRE(v2_put(c, V2_TEX_MODE, V2_4444 | V2_REPLACE | V2_LINEAR));
            REQUIRE(v2_put(c, V2_TEX, 0xffff0000));
            REQUIRE(v2_put(c, V2_S, 1 << 18) && v2_put(c, V2_T, 1 << 17));
            REQUIRE(v2_sample(c, 0, 0, 0, NULL) == 0x7f7f7f7f);
            REQUIRE(v2_put(c, V2_SWAP, 1));
            REQUIRE(v2_put(c, V2_COLOR1, 0xff0000) && v2_put(c, V2_FILL, 0));
            REQUIRE(c->frame[back] == 0x07e0 && c->frame[v2_index(&s, 0, 0, i)] == 0xf800);
            REQUIRE(v2_put(c, V2_LFB_MODE, 16));
            REQUIRE(v2_put(c, V2_LFB + i * 2048, 0x001f001f));
            REQUIRE(c->frame[back] == 0x07e0 && c->frame[v2_index(&s, 0, 0, i)] == 31);
        }
        REQUIRE(v2_vblank(card, count == 2 ? card + 1 : NULL));
        for (unsigned i = 0; i < count; ++i) REQUIRE(card[i].front == 1 && !card[i].pending);
    }
    free(card);
}
