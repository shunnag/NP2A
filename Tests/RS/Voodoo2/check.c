/* Compare single and interleaved rendering, including independent checks
 * of addressing, clipping, texture units and vblank synchronization.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "scene.h"
#include <stdio.h>
#include <zlib.h>
#define REQUIRE(e) do { if (!(e)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #e); exit(1); \
} } while (0)

#ifndef V2_STANDALONE
extern void v2_rs_render(unsigned, unsigned, const V2Stream *, uint16_t *);
#endif

static void feed(V2Card *c, const V2Stream *cmd)
{
    for (unsigned j = 0; j < cmd->n; ++j) {
        const V2Write *w = cmd->words + j;
        REQUIRE(v2_put(c, w->offset, w->value));
    }
}

static void configure(V2Card *cards, unsigned width, unsigned height, bool pair)
{
    V2Stream *cmd = calloc(1, sizeof *cmd);
    REQUIRE(cmd);
    v2_mode(cmd, width, height, pair);
    for (unsigned i = 0; i <= (unsigned)pair; ++i) {
        V2Card *c = cards + i;
        memset(c, 0, sizeof *c);
        c->base = 0xd0000000u + (i << 24);
        c->enabled = true;
        c->pci = V2_PCI_INIT | (i ? V2_PCI_SLAVE | V2_PCI_SNOOP | cards->base : 0);
        feed(c, cmd);
        REQUIRE(v2_put(c, V2_INIT6, i ? 0 : V2_MASTER));
    }
    free(cmd);
}

static void guards(V2Card *a)
{
    V2Card *b = a + 1;
    configure(a, 800, 600, true);
    REQUIRE(v2_target(a, 0xd0400000, true) == 3 && v2_target(a, 0xd1400000, true) == 2);
    REQUIRE(v2_target(a, 0xd0400000, false) == 1 && !v2_target(a, 0xd2400000, true));
    b->pci ^= V2_PCI_SNOOP;
    REQUIRE(v2_target(a, a->base, true) == 1 && !v2_linked(a, b));
    b->pci ^= V2_PCI_SNOOP;
    b->pci ^= 1u << 24;
    REQUIRE(v2_target(a, a->base, true) == 1 && !v2_linked(a, b));
    b->pci ^= 1u << 24;
    b->enabled = false;
    REQUIRE(v2_target(a, a->base, true) == 1 && !v2_linked(a, b));
    b->enabled = true;
    a->pci |= V2_PCI_SELECT;
    b->pci |= V2_PCI_SELECT;
    REQUIRE(v2_target(a, a->base, false) == 2);
    a->pci &= ~V2_PCI_SELECT;
    b->pci &= ~V2_PCI_SELECT;
    unsigned flags = a->pci;
    a->pci = 0;
    REQUIRE(!v2_put(a, V2_INIT2, 0));
    a->pci = flags;
    REQUIRE(!v2_put(b, 0x0904, 1));
    REQUIRE(!v2_put(a, V2_LFB + 1600, 0));
    REQUIRE(!v2_put(a, V2_LFB + 600 * 2048, 0));
    REQUIRE(!v2_put(a, V2_LFB + 2, 0));
    REQUIRE(!v2_put(a, V2_TEX, 0));
    REQUIRE(!v2_put(a, V2_TEX + 2 * V2_TMU_APERTURE, 0));
    REQUIRE(!v2_put(a, V2_TEX + 4 * V2_TMU_APERTURE, 0));
    uint32_t val;
    REQUIRE(!v2_get(a, V2_TEX, &val));
    REQUIRE(v2_put(a, V2_SWAP, 1) && !v2_put(a, V2_SWAP, 1));
    REQUIRE(!v2_vblank(a, b) && !a->front && !b->front);
    REQUIRE(v2_put(b, V2_SWAP, 1));
    REQUIRE(v2_put(b, V2_INIT6, V2_MASTER) && !v2_vblank(a, b));
    REQUIRE(v2_put(b, V2_INIT6, 0) && v2_vblank(a, b));
    REQUIRE(a->front && b->front && !a->pending && !b->pending);
    V2Surface view;
    REQUIRE(v2_surface(a, &view) && view.stride == 832 && view.words == 130 * 2048);
    REQUIRE(v2_put(a, V2_INIT2, 0) && !v2_surface(a, &view));
    REQUIRE(!v2_put(a, V2_LFB, 1234));
    REQUIRE(!v2_linked(a, b));
}

/* A scalar oracle for a clipped rectangle and two adjoining triangles.
   This catches parity inversions and shared errors in the two paths. */
static void analytic(V2Card *cards, unsigned width, unsigned height, V2Stream *s)
{
    const unsigned n = width * height;
    uint16_t *out = malloc(n * sizeof *out);
    REQUIRE(out);
    s->n = 0;
    v2_push(s, V2_FBZ, V2_RGB | 1);
    v2_rect(s, 0, 0, width, height, 0x0000ff);
    v2_rect(s, 15, 29, 401, 315, 0xff0000);
    v2_push(s, V2_COLOR_PATH, 2);
    v2_push(s, V2_COLOR1, 0x00ff00);
    v2_quad(s, 0, 0, 311, 311);
    v2_push(s, V2_LFB + 12, 0x1234abcd);
    v2_push(s, V2_LFB + 2048 + 12, 0x56789abc);
    for (unsigned i = 0; i < 2; ++i) feed(cards+i, s);
    REQUIRE(!v2_scanout(cards, cards+1, out, n-1));
    REQUIRE(v2_scanout(cards, cards+1, out, n));
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width; ++x) {
            uint16_t want = 31;
            if (x >= 15 && x < 416 && y >= 29 && y < 344)
                want = x < 311 && y < 311 ? 0x07e0 : 0xf800;
            if (y < 2 && x == 6) want = y ? 0x9abc : 0xabcd;
            if (y < 2 && x == 7) want = y ? 0x5678 : 0x1234;
            REQUIRE(out[y * width + x] == want);
        }
    }
    REQUIRE(cards[0].frame[6] == 0xabcd && cards[1].frame[6] == 0x9abc);
    REQUIRE(cards[0].stores == 2 && cards[1].stores == 2);
    REQUIRE(cards[0].fragments + cards[1].fragments == n + 401*315 + 296*282);
    free(out);
}

static void be32(uint8_t *p, uint32_t n)
{
    p[0] = (uint8_t)(n >> 24);
    p[1] = (uint8_t)(n >> 16);
    p[2] = (uint8_t)(n >> 8);
    p[3] = (uint8_t)n;
}

static void chunk(FILE *out, const char *type, const uint8_t *bytes, unsigned n)
{
    uint8_t dword[4];
    be32(dword, n);
    REQUIRE(fwrite(dword, 1, 4, out) == 4 && fwrite(type, 1, 4, out) == 4);
    uLong sum = crc32(0, (const Bytef *)type, 4);
    if (n) {
        REQUIRE(fwrite(bytes, 1, n, out) == n);
        sum = crc32(sum, bytes, n);
    }
    be32(dword, (uint32_t)sum);
    REQUIRE(fwrite(dword, 1, 4, out) == 4);
}

/* Lossless output of the tested 565 scanout. No overlay or filtering. */
static void png(const char *path, const uint16_t *pixels, unsigned w, unsigned h)
{
    uint8_t ihdr[13] = {0};
    FILE *file = fopen(path, "wbx");
    REQUIRE(file && fwrite("\211PNG\r\n\032\n", 1, 8, file) == 8);
    be32(ihdr, w);
    be32(ihdr + 4, h);
    ihdr[8] = 8;
    ihdr[9] = 2;
    chunk(file, "IHDR", ihdr, sizeof ihdr);
    unsigned n = (w * 3 + 1) * h;
    uLongf bound = compressBound(n);
    uint8_t *raw = malloc(n), *compressed = malloc(bound), *p = raw;
    REQUIRE(raw && compressed);
    for (unsigned y = 0; y < h; ++y) {
        *p++ = 0;
        for (unsigned x = 0; x < w; ++x) {
            unsigned color = *pixels++;
            unsigned r = color >> 11, g = (color >> 5) & 63, b = color & 31;
            *p++ = (uint8_t)((r << 3) | (r >> 2));
            *p++ = (uint8_t)((g << 2) | (g >> 4));
            *p++ = (uint8_t)((b << 3) | (b >> 2));
        }
    }
    REQUIRE(compress2(compressed, &bound, raw, n, 9) == Z_OK);
    chunk(file, "IDAT", compressed, (unsigned)bound);
    chunk(file, "IEND", NULL, 0);
    REQUIRE(!fclose(file));
    free(raw);
    free(compressed);
}

#ifndef V2_STANDALONE
void v2_wdm_reference(const uint16_t *pixels)
{
    V2Stream *cmd = calloc(1, sizeof *cmd);
    V2Card *one = calloc(1, sizeof *one);
    uint16_t *ref = malloc(800 * 600 * 2);
    REQUIRE(cmd && one && ref);
    configure(one, 800, 600, false);
    v2_scene(cmd, 800, 600);
    feed(one, cmd);
    REQUIRE(v2_vblank(one, NULL) && v2_scanout(one, NULL, ref, 800 * 600));
    REQUIRE(!memcmp(pixels, ref, 800 * 600 * 2));
    free(ref);
    free(one);
    free(cmd);
}

void v2_save_desktop(const uint16_t *pixels)
{
    png("wdm.png", pixels, 800, 600);
}
#endif

static void exercise(unsigned width, unsigned height, const char *dump)
{
    const unsigned n = width * height;
    V2Stream *s = calloc(1, sizeof *s);
    V2Card *cards = calloc(3, sizeof *cards);
    V2Card *reference = cards + 2;
    uint16_t *out = malloc(n * sizeof *out);
    uint16_t *single = malloc(n * sizeof *single);
    REQUIRE(s && cards && out && single);
    guards(cards);
    configure(cards, width, height, true);
    analytic(cards, width, height, s);
    configure(cards, width, height, true);
    configure(reference, width, height, false);
    v2_scene(s, width, height);
    feed(reference, s);
    REQUIRE(v2_vblank(reference, NULL) && v2_scanout(reference, NULL, single, n));
    for (unsigned i = 0; i < s->n; ++i) {
        const V2Write *w = &s->words[i];
        unsigned mask = v2_target(cards, cards->base + w->offset, true);
        REQUIRE(mask == 3);
        for (unsigned board = 0; board < 2; ++board)
            REQUIRE(v2_put(cards + board, w->offset, w->value));
    }
    REQUIRE(v2_scanout(cards, cards+1, out, n));
    for (unsigned i = 0; i < n; ++i) REQUIRE(out[i] == 0);
    REQUIRE(v2_vblank(cards, cards+1) && v2_scanout(cards, cards+1, out, n));
    REQUIRE(!memcmp(out, single, n * 2));
    REQUIRE(cards[0].fragments + cards[1].fragments == reference->fragments);
    REQUIRE(cards[0].stores + cards[1].stores == reference->stores);
    unsigned w = (width / 5) & ~3u, d = width / 20, y = height - w/4 - d/2;
    REQUIRE(out[(y+1)*width + d+1] == v2_rgb(0x223651));
    REQUIRE(out[(y+1)*width + d + w/16+1] == v2_rgb(0x51d9fd));
    REQUIRE(out[(y+1)*width + width-d-w + w/16+1] == v2_rgb(0xff8b54));
    for (unsigned i = 0; i < 2; ++i) {
        REQUIRE(cards[i].downloads == 2048 && cards[i].triangles == reference->triangles);
        REQUIRE(cards[i].texture[0][5] == v2_rgb(0x51d9fd));
        REQUIRE(cards[i].texture[1][65536+5] == v2_rgb(0xff8b54));
        REQUIRE(cards[i].texture[1][5] == 0 && cards[i].texture[0][65536+5] == 0);
    }
#ifndef V2_STANDALONE
    memset(out, 0, n * 2);
    v2_rs_render(width, height, s, out);
    REQUIRE(!memcmp(out, single, n * 2));
#endif
    printf("%ux%u: %u pixels, %llu triangles, %u writes, CRC32=%08lx, 1 board = 2 boards OK\n",
           width, height, n, (unsigned long long)reference->triangles, s->n,
           crc32(0, (const Bytef *)out, n * 2));
    if (dump) png(dump, out, width, height);
    free(out); free(single); free(s); free(cards);
}

void v2_check(const char *dump)
{
    exercise(640, 480, NULL);
    exercise(800, 600, NULL);
    exercise(1024, 768, dump);
}
#ifdef V2_STANDALONE
#ifdef V2_BENCH
#include "perf.inc"
#endif
int main(int argc, char **argv)
{
    v2_check(argc == 2 ? argv[1] : NULL);
#ifdef V2_BENCH
    benchmark(640, 480);
    benchmark(800, 600);
    benchmark(1024, 768);
#endif
    return 0;
}
#endif
