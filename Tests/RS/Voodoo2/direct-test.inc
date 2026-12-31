/* Legacy PCI registers and the alpha path. All inputs are synthetic.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

// Compare the opaque constant shortcut with per-pixel alpha for both
// scan-line phases, clipped starts and tails. Seed every pixel to catch
// writes outside the span and confirm that failed alpha tests count.
static void constant_probes(V2Card *cards)
{
    configure(cards, 64, 16, true);
    for (unsigned phase = 0; phase < 2; ++phase) {
        V2Card *c = cards + phase;
        V2Surface s;
        REQUIRE(v2_surface(c, &s));
        REQUIRE(v2_put(c, V2_AX + 8, 64*16) && v2_put(c, V2_AX + 20, 64*16));
        uint32_t path = (1u << 17) | (1u << 24) | (1u << 5) | 2;
        REQUIRE(v2_put(c, V2_COLOR1, 0x4c9137));
        for (unsigned k = 0; k < 256; ++k) {
            unsigned p = path ^ ((k & 1) << 25);
            unsigned a = (unsigned[]){0, 128, 254, 255}[(k>>1)&3];
            unsigned alpha = (k & 8 ? 0x5110u : 0x0410u) | (k & 16 ? 0x80000009u : 0);
            unsigned left = k & 7, end = 31 + ((k >> 3) & 7);
            unsigned fbz = V2_RGB | 1 | (k & 32 ? V2_DITHER : 0) | (k & 64 ? V2_SMALL : 0) |
                           (k & 128 ? V2_DITHER_SUB : 0);
            REQUIRE(v2_put(c, V2_COLOR_PATH, p) && v2_put(c, V2_COLOR0, a << 24));
            REQUIRE(v2_put(c, V2_CLIP_X, (left << 16) | end) && v2_put(c, V2_CLIP_Y, 16));
            REQUIRE(v2_put(c, V2_FBZ, fbz) && v2_put(c, V2_ALPHA, alpha));
            REQUIRE(v2_put(c, V2_NOP, 1));
            for (unsigned y = phase; y < 16; y += 2)
                for (unsigned x = 0; x < 64; ++x) c->frame[v2_index(&s, 0, x, y)] = x & 1 ? 0xffff : 0x37de;
            unsigned actual = (k & 1) ? 255-a : a;
            bool pass = !(alpha & 1) || actual > 128;
            bool opaque = pass && (!(k & 8) || (actual == 255 && !(k & 128)));
            REQUIRE(v2_opaque_constant(c, alpha) == opaque);
            REQUIRE(v2_put(c, V2_TRI, 0));
            unsigned count = (end-left)*8;
            REQUIRE(c->reg[V2_ALPHA_FAIL/4] == (pass ? 0 : count));
            REQUIRE(c->reg[V2_PIX_OUT/4] == (pass ? count : 0));
            for (unsigned y = phase; y < 16; y += 2) for (unsigned x = 0; x < 64; ++x) {
                uint16_t expected = x & 1 ? 0xffff : 0x37de;
                if (pass && x >= left && x < end) {
                    uint32_t rgb = 0x4c9137;
                    if (k & 8) {
                        // At either endpoint the nominally zero term
                        // has weight 1/256. White may exceed 255 before
                        // multiplying. Quantize only after both terms.
                        unsigned old = v2_expand565(expected);
                        unsigned add = k & 128 ? (15 - v2_matrix(x, y, false)) / 2 : 0;
                        rgb = 0;
                        for (unsigned n = 0; n <= 16; n += 8) {
                            unsigned d = ((old >> n) & 255) + (n == 8 ? add / 2 : add);
                            unsigned m = ((0x4c9137u >> n) & 255) * (actual + 1) + d * (256 - actual);
                            rgb |= (m > 65535 ? 255 : m / 256) << n;
                        }
                    }
                    expected = v2_output565(fbz, x, y, rgb);
                }
                REQUIRE(c->frame[v2_index(&s, 0, x, y)] == expected);
            }
            REQUIRE(v2_put(c, V2_COLOR_PATH, p ^ (1 << 5)) && !v2_opaque_constant(c, alpha));
        }
    }
}

// Cover the 65536 fractional positions, including the 65536 weight
// at a texel centre. Exercise both normal and wrapped neighbours.
static void filter1555_test(V2Card *c)
{
    uint32_t seed = 0x9821;
    c->mode[0] = V2_1555 | V2_REPLACE | V2_LINEAR;
    c->texbase[0] = 0;
    for (unsigned y = 0; y < 256; ++y) for (unsigned x = 0; x < 256; ++x) {
        unsigned l = x & 1 ? 255 : 0, t = y & 1 ? 255 : 0;
        c->reg[V2_S/4] = (256*l + 128 + x) << 10;
        c->reg[V2_T/4] = (256*t + 128 + y) << 10;
        uint32_t sum[4] = {0};
        for (unsigned i = 0; i < 4; ++i) {
            seed = seed * 1664525u + 1013904223u;
            unsigned offset = ((l + (i & 1)) & 255) + 256*((t + i/2) & 255);
            uint16_t p = c->texture[0][offset] = seed >> 16;
            unsigned weight = (i & 1 ? x : 256-x) * (i & 2 ? y : 256-y);
            for (unsigned j = 0; j < 3; ++j) {
                unsigned u = (p >> (5*j)) & 31;
                sum[j] += (8*u + u/4) * weight;
            }
            if (p >> 15) sum[3] += 255*weight;
        }
        uint32_t expected = 0;
        for (unsigned j = 0; j < 4; ++j) expected |= (sum[j] >> 16) << (8*j);
        REQUIRE(v2_sample(c, 0, 0, 0, NULL) == expected);
    }
}

// The PCI FIFO may contain several swaps. In particular, drawing
// another frame must not overwrite either of the two pages at scanout.
static void posted_test(V2Card *cards)
{
    const unsigned init = V2_HOST_EN | V2_HOST_LFB | V2_HOST_TEX;
    for (unsigned count = 1; count <= 2; ++count) {
        configure(cards, 640, 480, count == 2);
        V2Surface s;
        REQUIRE(v2_surface(cards, &s));
        for (unsigned i = 0; i < count; ++i) {
            V2Card *c = cards+i;
            c->pci |= V2_PCI_FIFO;
            REQUIRE(v2_put(c, V2_INIT0, init));
            REQUIRE(v2_put(c, V2_FBZ, V2_RGB | V2_BACK));
            REQUIRE(v2_put(c, V2_CLIP_X, 2) && v2_put(c, V2_CLIP_Y, 2));
            REQUIRE(v2_put(c, V2_COLOR1, 0x11));
            REQUIRE(v2_put(c, V2_FILL, 0));
            REQUIRE(v2_host_write(c, V2_SWAP, 1, UINT32_MAX));
            for (unsigned j = 2; j <= 7; ++j) {
                REQUIRE(v2_host_write(c, V2_COLOR1, 0x11*j, UINT32_MAX));
                REQUIRE(v2_host_write(c, V2_FILL, 0, UINT32_MAX));
                REQUIRE(v2_host_write(c, V2_SWAP, 1, UINT32_MAX));
            }
            REQUIRE(!v2_host_write(c, V2_SWAP, 1, UINT32_MAX));
            REQUIRE(!v2_host_write(c, V2_SWAP, 0, UINT32_MAX));
            REQUIRE(v2_host_valid(c));
            uint32_t value;
            REQUIRE(v2_get(c, V2_COLOR1, &value) && value == 0x11);
            REQUIRE(v2_get(c, 0, &value) && (value >> 28) == 7 && (value & 512));
            REQUIRE(!c->front && c->frame[0] == 0 && c->frame[s.words] == 2);
        }
        for (unsigned j = 1; j <= 7; ++j) {
            REQUIRE(v2_vblank(cards, count > 1 ? cards+1 : NULL));
            for (unsigned i = 0; i < count; ++i) {
                V2Card *c = cards+i;
                uint32_t status;
                REQUIRE(v2_get(c, 0, &status) && (status >> 28) == 7-j);
                REQUIRE(((status >> 10) & 3) == (j & 1));
                REQUIRE(c->frame[s.words*c->front] == v2_rgb(0x11*j));
                REQUIRE(v2_host_valid(c));
                if (j == 7) REQUIRE(!c->host.used && (status & 0xfffff3ff) == 0x0ffff03f);
            }
        }
    }
    configure(cards, 640, 480, false);
    V2Card *c = cards;
    c->pci |= V2_PCI_FIFO;
    REQUIRE(v2_put(c, V2_INIT0, init));
    REQUIRE(v2_put(c, V2_TEX_MODE, V2_1555 | V2_REPLACE));
    REQUIRE(v2_put(c, V2_LFB_MODE, 16));
    REQUIRE(v2_host_write(c, V2_SWAP, 1, UINT32_MAX));
    REQUIRE(v2_host_write(c, 0xe20000, 0xd0e20000, UINT32_MAX));
    REQUIRE(!c->host.used && !c->downloads);
    c->host.head = V2_HOST_SIZE - 2;
    REQUIRE(v2_host_write(c, V2_TEX, 0x00120034, 0x00ff00ff));
    REQUIRE(v2_host_write(c, V2_TEX, 0x56007800, 0xff00ff00));
    REQUIRE(v2_host_write(c, V2_LFB, 0x12340000, 0xffff0000));
    REQUIRE(v2_host_write(c, V2_LFB, 0x5678, 0xffff));
    uint32_t upload[] = {1, 2, 3, 4};
    REQUIRE(!v2_upload(c, 1, c->base + V2_TEX, upload, sizeof upload));
    REQUIRE(v2_host_valid(c) && c->host.used == 4 && !c->texture[0][0] && !c->stores);
    c->host.entries[0].off = V2_INIT0;
    REQUIRE(!v2_host_valid(c));
    c->host.entries[0].off = V2_LFB;
    ++c->host.swaps;
    REQUIRE(!v2_host_valid(c));
    --c->host.swaps;
    REQUIRE(v2_vblank(c, NULL));
    REQUIRE(!c->host.used && !c->host.head && !c->pending && c->stores == 4);
    REQUIRE(c->reg[V2_PIX_OUT/4] == 2);
    REQUIRE(c->texture[0][0] == 0x7834 && c->texture[0][1] == 0x5612);
    REQUIRE(c->frame[0] == 0x5678 && c->frame[1] == 0x1234);
    REQUIRE(v2_host_write(c, V2_SWAP, 1, UINT32_MAX));
    REQUIRE(v2_host_write(c, V2_COLOR1, 17, UINT32_MAX));
    REQUIRE(v2_host_write(c, V2_INIT0, V2_GFX_RESET, UINT32_MAX));
    REQUIRE(!c->front && !c->pending && !c->host.used && v2_host_valid(c));
}

// The two boards interleave rows while the third page of each card
// alternates between a full Z value and a single alpha byte.
static void auxiliary_probes(V2Card *card)
{
    for (unsigned step = 1; step <= 2; ++step) {
        configure(card, 64, 16, step == 2);
        for (unsigned phase = 0; phase < step; ++phase) {
            V2Card *c = card + phase;
            V2Surface s;
            REQUIRE(v2_surface(c,&s));
            const unsigned both = V2_ALPHA_PLANES | V2_BACK | V2_RGB | V2_WRITE_Z | 1;
            REQUIRE(v2_put(c, V2_AX + 8, 64*16) && v2_put(c, V2_AX + 20, 64*16));
            REQUIRE(v2_put(c, V2_CLIP_X, (4 << 16) | 25) && v2_put(c, V2_CLIP_Y, (1 << 16) | 15));
            REQUIRE(v2_put(c, V2_COLOR_PATH, 2) && v2_put(c, V2_ZA, 0x4000beef));
            REQUIRE(v2_put(c, V2_A, 192 << 12));
            for (unsigned y = phase; y < 16; y += step) for (unsigned x = 0; x < 64; ++x) {
                c->frame[v2_index(&s,1,x,y)] = 0xbdef;
                c->frame[v2_index(&s,2,x,y)] = 0x7777;
            }
            for (unsigned k = 0; k < 9; ++k) {
                REQUIRE(v2_put(c,V2_FBZ,both) && v2_put(c,V2_COLOR1,255));
                REQUIRE(v2_put(c,V2_FILL,0));
                const unsigned rgb[] = {0x4017,0x4017,0x4017,0x4017,0xb808,31,31,0xc000,0xf800};
                const unsigned opacity[] = {0,192,64,255,64,192,64,192,192};
                unsigned fbz = (k == 4 ? both & ~V2_WRITE_Z : k == 5 ? both & ~V2_RGB : both);
                unsigned mode = k < 4 ? 0x7310 | ((k & 1) << 18) | ((k & 2) << 21) :
                                k == 4 ? 0x003710 : k == 5 ? 0 : k == 6 ? 0xc0047319 :
                                k == 7 ? 0x040f10 : 0;
                REQUIRE(v2_put(c,V2_FBZ,fbz) && v2_put(c,V2_COLOR1,0xff0000));
                REQUIRE(v2_put(c,V2_ALPHA,mode) && v2_put(c,V2_TRI,0));
                for (unsigned y = phase; y < 16; y += step) for (unsigned x = 0; x < 64; ++x) {
                    bool inside = x >= 4 && x < 25 && y >= 1 && y < 15;
                    REQUIRE(c->frame[v2_index(&s,1,x,y)] == (inside ? rgb[k] : 0xbdef));
                    REQUIRE(c->frame[v2_index(&s,2,x,y)] == (inside ? opacity[k] : 0x7777));
                }
            }
            REQUIRE(v2_put(c,V2_FBZ,both | V2_TEST_Z) && !v2_put(c,V2_TRI,0));
            REQUIRE(v2_put(c,V2_FBZ,both) && v2_put(c,V2_ALPHA,0x017310) && !v2_put(c,V2_TRI,0));
            unsigned z = v2_index(&s,2,4,2+phase);
            REQUIRE(c->frame[z] == 192);
            REQUIRE(v2_put(c,V2_FBZ,V2_WRITE_Z | V2_BACK | 1) && v2_put(c,V2_FILL,0));
            REQUIRE(c->frame[z] == 0xbeef);
            // The low byte of a depth value must not become a blend factor.
            // Destination alpha is opaque with the alpha plane disabled.
            unsigned dest = v2_index(&s,1,4,2+phase);
            const unsigned modes[] = {0x7310,0x3710,0x0f10,0xf010};
            const unsigned colors[] = {0xf800,31,0,0};
            REQUIRE(v2_put(c,V2_FBZ,V2_RGB | V2_BACK | 1));
            for (unsigned i = 0; i < sizeof modes / sizeof *modes; ++i) {
                REQUIRE(v2_put(c,V2_COLOR1,255) && v2_put(c,V2_FILL,0));
                REQUIRE(v2_put(c,V2_ALPHA,modes[i]) && v2_put(c,V2_COLOR1,0xff0000));
                REQUIRE(v2_put(c,V2_TRI,0) && c->frame[dest] == colors[i]);
                REQUIRE(c->frame[z] == 0xbeef);
            }
        }
    }
    puts("Voodoo2: auxiliary alpha, FASTFILL, saturate, masks, reject and Z reuse on 1 or 2 boards OK");
}

static void direct_test(void)
{
    V2Card *card = calloc(2, sizeof *card);
    REQUIRE(card);
    filter1555_test(card);
    posted_test(card);
    constant_probes(card);
    auxiliary_probes(card);
    chroma_probes(card);
    lfb_probes(card);
    lfb_pipeline_probes(card);
    fog_probes(card);
    uint32_t x = 42;
    REQUIRE(!v2_fixed(0x7fc12345, 12, &x) && !v2_fixed(0xff800000, 12, &x) && x == 42);
    REQUIRE(v2_fixed(0x80000001, 30, &x) && !x);
    REQUIRE(v2_fixed(0x7f7fffff, 30, &x) && !x);
    REQUIRE(v2_fixed(0xbfc00000, 4, &x) && x == (uint32_t)-24);
    REQUIRE(v2_argb(V2_4444, 0x1234) == 0x11223344);
    REQUIRE(v2_argb(V2_1555, 0x7c00) == 0x00ff0000);
    REQUIRE(v2_argb(V2_1555, 0x83ff) == 0xff00ffff);
    REQUIRE(v2_argb(V2_565, 0x07e0) == 0xff00ff00);
    REQUIRE(v2_blend(0x0210, 0, 0x4299ed, 0xf81f, 255, 0, 0x4299ed) == 0x4200ed);
    REQUIRE(v2_blend(0x0610, 0, 0x4299ed, 0xf81f, 255, 0, 0x4299ed) == 0x009900);
    REQUIRE(v2_blend(0x2010, 0, 0xff00ff, 0xffff, 255, 0, 0xff00ff) == 0xff00ff);
    REQUIRE(v2_blend(0x6010, 0, 0xff00ff, 0xffff, 255, 0, 0xff00ff) == 0x00ff00);
    REQUIRE(v2_blend(0x0210, 0, 0x808080, 0x8410, 255, 0, 0x808080) == 0x424142);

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
            REQUIRE(v2_put(c, V2_ALPHA, 0x00002310) && v2_put(c, V2_TRI, 0));
            REQUIRE(c->frame[back] == 0x800f && c->frame[z] == 100);
            REQUIRE(v2_put(c, V2_ALPHA, 0x00002810) && !v2_put(c, V2_TRI, 0));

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
            uint64_t prev = c->generation[0];
            REQUIRE(v2_put(c, V2_LFB + i * 2048, 0x001f001f));
            REQUIRE(c->generation[0] == prev + 1);
            REQUIRE(c->frame[back] == 0x07e0 && c->frame[v2_index(&s, 0, 0, i)] == 31);
        }
        REQUIRE(v2_vblank(card, count == 2 ? card + 1 : NULL));
        for (unsigned i = 0; i < count; ++i) REQUIRE(card[i].front == 1 && !card[i].pending);
    }
    free(card);
}
