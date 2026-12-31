/* Compare single and interleaved rendering, including independent checks
 * of addressing, clipping, texture units and vblank synchronization.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "transport.h"
#include "monitor.h"
#ifdef V2_TEXTURE_SCENE
#include "texture-scene.h"
#endif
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
    REQUIRE(v2_target(a, b->base, false) == 2);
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
    // Zero is RGB332. Formats 7 and 15 are reserved.
    REQUIRE(v2_put(a, V2_TEX_MODE, 7u << 8) && !v2_put(a, V2_TEX, 0));
    REQUIRE(v2_put(a, V2_TEX_MODE, 15u << 8) && !v2_put(a, V2_TEX, 0));
    REQUIRE(v2_put(a, V2_TEX_MODE, 0) && v2_put(a, V2_TEX, 0));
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
static void png_frames(const char *path, const uint16_t *pixels, unsigned w, unsigned h, unsigned frames)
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
    uint8_t *raw = malloc(n), *compressed = malloc(compressBound(n) + 4);
    REQUIRE(raw && compressed);
    unsigned sequence = 0;
    if (frames > 1) {
        uint8_t ac[8] = {0};
        be32(ac, frames);
        chunk(file, "acTL", ac, sizeof ac);
    }
    for (unsigned index = 0; index < frames; ++index) {
        uint8_t *p = raw;
        if (frames > 1) {
            uint8_t fc[26] = {0};
            be32(fc, sequence++);
            be32(fc+4, w);
            be32(fc+8, h);
            fc[21] = 1;
            fc[23] = 24; /* presentation rate only, not a benchmark */
            chunk(file, "fcTL", fc, sizeof fc);
        }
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
        uLongf bound = compressBound(n);
        REQUIRE(compress2(compressed+4, &bound, raw, n, frames == 1 ? 9 : 5) == Z_OK);
        if (!index) chunk(file, "IDAT", compressed+4, (unsigned)bound);
        else {
            be32(compressed, sequence++);
            chunk(file, "fdAT", compressed, (unsigned)bound+4);
        }
    }
    chunk(file, "IEND", NULL, 0);
    REQUIRE(!fclose(file));
    free(raw);
    free(compressed);
}

static void png(const char *path, const uint16_t *pixels, unsigned w, unsigned h)
{
    png_frames(path, pixels, w, h, 1);
}

#ifndef V2_STANDALONE
void v2_rs3d_image(const uint16_t *pixels, unsigned w, unsigned h, int demo)
{
    static const char *const names[] = {"rs3d.png", "rsdx7.png", "rstex.png"};
    REQUIRE((unsigned)demo < sizeof names/sizeof *names);
    png(names[demo], pixels, w, h);
}

void v2_wdm_reference(const uint16_t *pixels, int depth)
{
    V2Stream *cmd = calloc(1, sizeof *cmd);
    V2Card *one = calloc(1, sizeof *one);
    uint16_t *ref = malloc(800 * 600 * 2);
    REQUIRE(cmd && one && ref);
    configure(one, 800, 600, false);
    if (depth) v2_z_scene(cmd, 800, 600);
    else v2_scene(cmd, 800, 600);
    feed(one, cmd);
    REQUIRE(v2_vblank(one, NULL) && v2_scanout(one, NULL, ref, 800 * 600));
    REQUIRE(!memcmp(pixels, ref, 800 * 600 * 2));
    free(ref);
    free(one);
    free(cmd);
}

void v2_save_desktop(const uint16_t *pixels, int depth)
{
    png(depth ? "wdm-depth.png" : "wdm.png", pixels, 800, 600);
}

void v2_verify_monitor(const uint8_t *bgrx, unsigned pitch)
{
    enum { N = 1024 * 768 };
    V2Stream *cmd = calloc(1, sizeof *cmd);
    V2Card *one = calloc(1, sizeof *one);
    uint16_t *ref = malloc(N * 2), *out = malloc(N * 2);
    REQUIRE(cmd && one && ref && out && pitch >= 1024*4);
    configure(one, 1024, 768, false);
#ifdef V2_TEXTURE_SCENE
    texture_scene(cmd);
#else
    v2_scene(cmd, 1024, 768);
#endif
    feed(one, cmd);
    REQUIRE(v2_vblank(one, NULL) && v2_scanout(one, NULL, ref, N));
    unsigned diff = 0;
    for (unsigned y = 0; y < 768; ++y) {
        const uint8_t *src = bgrx + pitch * y;
        for (unsigned x = 0; x < 1024; ++x, src += 4) {
            unsigned i = y*1024+x;
            out[i] = ((src[2] & 248) << 8) | ((src[1] & 252) << 3) | (src[0] >> 3);
            diff += out[i] != ref[i];
        }
    }
    printf("WDM monitor: %u / %u pixels differ, CRC32=%08lx\n",
           diff, N, crc32(0, (const Bytef *)out, N * 2));
    REQUIRE(!diff);
    png("monitor.png", out, 1024, 768);
    free(out);
    free(ref);
    free(one);
    free(cmd);
}
#endif

/* Original per-pixel test. Retain it as an oracle independent of the
 * division and rounding in v2_span. Include both extreme signed 12.4
 * coordinates and vertices exactly on pixel centers. */
static bool inside(V2Point a, V2Point b, V2Point p)
{
    int64_t d = v2_side(a, b, p);
    return d > 0 || (!d && (b.y < a.y || (b.y == a.y && b.x > a.x)));
}

static void compare_row(V2Point a, V2Point b, V2Point c, int y, unsigned l, unsigned r)
{
    if (v2_side(a, b, c) < 0) { V2Point t = c; c = b; b = t; }
    V2Point v[] = {a, b, c};
    unsigned first = l, end = r;
    bool visible = v2_span(v, y, &first, &end);
    REQUIRE(!visible || (first >= l && first < end && end <= r));
    for (unsigned x = l; x < r; ++x) {
        V2Point p = {(int)x*16 + 8, y};
        bool ref = inside(a, b, p) && inside(b, c, p) && inside(c, a, p);
        REQUIRE(ref == (visible && x >= first && x < end));
    }
}

static uint32_t next_value(void)
{
    static uint32_t n = 20261223;
    n = n * 1664525u + 1013904223u;
    return n;
}

static void check_edges(void)
{
    static const int positions[] = {-8, 7, 8, 9, 24};
    for (int a = 0; a < 25; ++a) for (int b = 0; b < 25; ++b)
        for (int c = 0; c < 25; ++c) {
            V2Point u = {positions[a%5], positions[a/5]};
            V2Point v = {positions[b%5], positions[b/5]};
            V2Point w = {positions[c%5], positions[c/5]};
            for (int y = 8; y <= 40; y += 16) compare_row(u, v, w, y, 0, 3);
        }
    for (int i = 0; i < 100000; ++i) {
        V2Point v[3];
        for (int j = 0; j < 3; ++j) {
            v[j].x = (int)(next_value() >> 16) - 32768;
            v[j].y = (int)(next_value() >> 16) - 32768;
            if (i % 3 == 0) v[j].x = (v[j].x & ~15) + 8;
        }
        unsigned first = (next_value() >> 16) % 928;
        unsigned end = first + 96;
        int y = (int)(next_value() >> 22)*16 + 8;
        if (i % 5 == 0) v[0].y = y;
        if (i % 7 == 0) v[1].y = y;
        if (i % 11 == 0) v[2].x = v[0].x;
        if (i % 13 == 0) { first = 0; end = 1024; }
        compare_row(v[0], v[1], v[2], y, first, end);
    }
    puts("146875 clipped rows matched the pixel-by-pixel edge tests");
}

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

// Cover one clipped rectangle with a single triangle. Keep the expected
// eight-bit rows explicit to catch both reversed X and a swapped Y origin.
static void stipple_test(void)
{
    enum { ON = 4, PATTERN = 4096, W = 64, H = 16 };
    const unsigned rows[] = {0x8b,0xd6,0x34,0x21};
    const uint32_t pattern = 0x2134d68b;
    V2Card *cards = calloc(2, sizeof *cards);
    V2Stream *s = calloc(1, sizeof *s);
    REQUIRE(cards && s);
    unsigned cases = 0;
    for (unsigned n=1; n<=2; ++n) {
        configure(cards,W,H,n==2);
        for (unsigned flip=0; flip<2; ++flip)
        for (unsigned mode=0; mode<4; ++mode)
        for (unsigned reject=0; reject<3; ++reject) {
            bool mask = mode & 1, spatial = mode & 2;
            unsigned fbz = 1 | V2_RGB | V2_WRITE_Z | (mask ? ON : 0) | (spatial ? PATTERN : 0);
            s->n = 0;
            v2_push(s, V2_INIT3, 15u << 22);
            v2_push(s, V2_STIPPLE, pattern);
            v2_push(s, V2_FBZ, fbz);
            v2_push(s, V2_ZA, 0x8777);
            v2_rect(s,0,0,W,H,0xff);
            v2_push(s, V2_NOP, 3);
            v2_push(s, V2_FBZ, fbz | (flip ? V2_Y_FLIP : 0) | (reject == 1 ? V2_TEST_Z : 0));
            v2_push(s, V2_ALPHA, reject == 2 ? 1 : 0);
            v2_push(s, V2_Z, 0x4567u << 12);
            v2_push(s, V2_COLOR_PATH, 2);
            v2_push(s, V2_COLOR1, 0xff0000);
            v2_push(s, V2_CLIP_X, (5u << 16) | 24);
            v2_push(s, V2_CLIP_Y, (2u << 16) | 11);
            v2_face(s, (V2Point){0,0}, (V2Point){64*16,0}, (V2Point){0,64*16});
            for (unsigned i=0; i<n; ++i) {
                V2Card *c = cards+i;
                feed(c, s);
                unsigned in = 0, passed = 0;
                for (unsigned line=0; line<H; ++line) {
                    unsigned y = flip ? H-1-line : line;
                    if (y%n != i) continue;
                    for (unsigned x=0; x<W; ++x) {
                        bool inside = x >= 5 && x < 24 && y >= 2 && y < 11;
                        bool bit = spatial ? (rows[y%4] & (128u >> (x%8))) != 0 :
                                             (pattern & (0x80000000u >> (in%32))) != 0;
                        bool keep = inside && (!mask || bit);
                        unsigned pos = (y/n)*W+x;
                        REQUIRE(c->frame[pos] == (keep && !reject ? 0xf800 : 0x1f));
                        REQUIRE(c->frame[4096+pos] == (keep && !reject ? 0x4567 : 0x8777));
                        in += inside;
                        passed += keep;
                    }
                }
                uint32_t expected = pattern, word;
                if (!spatial) for (unsigned j=0; j<in; ++j)
                    expected = expected*2 + (expected >> 31);
                REQUIRE(v2_get(c, V2_STIPPLE, &word) && word == expected);
                REQUIRE(v2_get(c, V2_PIX_IN, &word) && word == in);
                REQUIRE(v2_get(c, V2_Z_FAIL, &word) && word == (reject == 1 ? passed : 0));
                REQUIRE(v2_get(c, V2_ALPHA_FAIL, &word) && word == (reject == 2 ? passed : 0));
                REQUIRE(v2_get(c, V2_PIX_OUT, &word) && word == (!reject ? passed : 0));
            }
            ++cases;
        }
    }
    // Continue from a partial word through a disabled draw, a fixed
    // draw, an empty scissor and two turns by exactly 32 positions.
    configure(cards,W,H,false);
    const unsigned widths[] = {5,7,14,0,9,32,32,23};
    const unsigned flags[] = {ON,0,ON|PATTERN,ON,ON,0,ON,ON};
    unsigned phase = 0;
    REQUIRE(v2_put(cards, V2_STIPPLE, pattern));
    for (unsigned y=0; y<sizeof widths / sizeof *widths; ++y) {
        s->n = 0;
        v2_push(s, V2_FBZ, V2_RGB | 1 | flags[y]);
        v2_push(s, V2_COLOR_PATH, 2);
        v2_push(s, V2_COLOR1, 0xffffff);
        v2_push(s, V2_CLIP_X, widths[y]);
        v2_push(s, V2_CLIP_Y, (y << 16) | (y+1));
        v2_face(s, (V2Point){0,0}, (V2Point){64*16,0}, (V2Point){0,64*16});
        feed(cards,s);
        for (unsigned x=0; x<W; ++x) {
            unsigned pos = flags[y] & PATTERN ? 8*(y%4)+7-(x%8) : 31-x;
            bool keep = x < widths[y] && (!(flags[y] & ON) || ((pattern >> ((pos-phase)&31))&1));
            REQUIRE(cards->frame[y*W+x] == (keep ? 0xffff : 0));
        }
        if (!(flags[y] & PATTERN)) phase = (phase + widths[y]) & 31;
        uint32_t word;
        REQUIRE(v2_get(cards, V2_STIPPLE, &word));
        REQUIRE(word == ((pattern << phase) | (pattern >> ((32-phase)&31))));
    }
    free(s);
    free(cards);
    printf("Voodoo2: stipple, rotation, FASTFILL, Z and alpha, %u cases and 8 transitions OK\n", cases);
}

// Voodoo2 clipLowYHighY always uses screen coordinates for triangles.
// FASTFILL uses the programmed origin even if triangle clipping is off.
static void clip_origin(void)
{
    V2Card *cards = calloc(2, sizeof *cards);
    V2Stream *s = calloc(1, sizeof *s);
    REQUIRE(cards && s);
    for (unsigned n=1; n<=2; ++n) for (unsigned flipped=0; flipped<2; ++flipped) {
        configure(cards, 64, 32, n == 2);
        for (unsigned clip=0; clip<2; ++clip) {
            s->n = 0;
            v2_push(s, V2_INIT3, 31u << 22);
            v2_push(s, V2_FBZ, V2_RGB);
            v2_rect(s, 0, 0, 64, 32, 0);
            v2_push(s, V2_FBZ, V2_RGB | clip | (flipped ? V2_Y_FLIP : 0));
            v2_rect(s, 3, 2, 16, 5, 0xff);
            v2_push(s, V2_COLOR_PATH, 2);
            v2_push(s, V2_COLOR1, 0xff0000);
            v2_quad(s, 0, 0, 64, 32);
            for (unsigned i=0; i<n; ++i) feed(cards+i, s);
            for (unsigned y=0; y<32; ++y) for (unsigned x=0; x<64; ++x) {
                bool column = x >= 3 && x < 19;
                bool filled = column && (flipped ? (y >= 25 && y < 30) : (y >= 2 && y < 7));
                bool red = !clip || (column && y >= 2 && y < 7);
                uint16_t expected = red ? 0xf800 : filled ? 0x001f : 0;
                REQUIRE(cards[y%n].frame[(y/n)*64+x] == expected);
            }
        }
    }
    free(s);
    free(cards);
    puts("Voodoo2: triangle screen clip, FASTFILL origin, 1 or 2 cards, 16384 pixels OK");
}

/* A full-screen quad made from two triangles. The exact Z at each
 * pixel centre is base + 2*x - 4*y - 1. Read both planes through the
 * linear aperture and compare with the formula, independent of v2_plane. */
static void depth_test(void)
{
    V2Card *c = calloc(2, sizeof *c);
    V2Stream *s = calloc(1, sizeof *s);
    REQUIRE(c && s);
    configure(c, 64, 33, true);
    unsigned cases = 0;
    for (unsigned constant = 0; constant < 5; ++constant)
    for (unsigned high = 0; high < 2; ++high)
    for (unsigned cmp = 0; cmp < 8; ++cmp)
    for (unsigned mask = 1; mask < 4; ++mask) {
        int base = high ? 65521 : 96, old = high ? 65520 : 127;
        int ref = constant == 1 ? old - 1 : constant == 2 ? old : constant == 3 ? old + 1 : 65531;
        unsigned source = constant ? V2_COMPARE_ZA : 0;
        if (constant == 4) source |= V2_Z_BIAS; // compare 65531, store iterated Z minus five
        unsigned fails[2] = {0};
        for (unsigned k = 0; k < 2; k++) {
            REQUIRE(v2_put(c+k, V2_NOP, 3));
            REQUIRE(!v2_put(c+k, V2_PIX_OUT, 0xffffffffu) && !v2_put(c+k, V2_TRI_OUT, 7));
        }
        s->n = 0;
        v2_push(s, V2_ZA, 0x9a0000 | old);
        v2_push(s, V2_FBZ, V2_RGB | V2_WRITE_Z | V2_TEST_Z | 1);
        v2_rect(s, 0, 0, 64, 33, 0x183a75);
        v2_push(s, V2_ZA, 0x750000 | ref);
        v2_push(s, V2_FBZ, 1 | source | V2_TEST_Z | (cmp << 5) | (mask << 9));
        v2_push(s, V2_Z, (uint32_t)base << 12);
        v2_push(s, V2_Z + 32, 2u << 12);
        v2_push(s, V2_Z + 64, (uint32_t)(-4 * 4096));
        v2_push(s, V2_COLOR_PATH, 2 | V2_CLAMP);
        v2_push(s, V2_COLOR1, 0x5ac7cd);
        v2_quad(s, 0, 0, 64, 33);
        feed(c, s);
        feed(c+1, s);
        for (unsigned y = 0; y < 33; ++y) {
            V2Card *chip = c + (y & 1);
            for (unsigned x = 0; x < 64; x += 2) {
                uint32_t rgb, depth;
                unsigned off = V2_LFB + y * 2048 + 2 * x;
                REQUIRE(v2_put(chip, V2_LFB_MODE, 0) && v2_get(chip, off, &rgb));
                REQUIRE(v2_put(chip, V2_LFB_MODE, V2_READ_Z) && v2_get(chip, off, &depth));
                for (int j = 0; j < 2; ++j) {
                    int z = base + 2*((int)x+j) - 4*(int)y - 1;
                    if (z < 0) z = 0;
                    if (z > 65535) z = 65535;
                    if (constant == 4) z = z < 5 ? 0 : z - 5;
                    int compare = constant ? ref : z;
                    bool pass = cmp & (compare < old ? 1 : compare == old ? 2 : 4);
                    if (!pass) ++fails[y & 1];
                    uint16_t expect = v2_rgb(pass && (mask & 1) ? 0x5ac7cd : 0x183a75);
                    REQUIRE((uint16_t)(rgb >> (16*j)) == expect);
                    REQUIRE((uint16_t)(depth >> (16*j)) == (pass && (mask & 2) ? z : old));
                    ++cases;
                }
            }
        }
        for (unsigned k = 0; k < 2; k++) {
            V2Card *chip = c+k;
            unsigned area = (17-k)*64;
            uint32_t n;
            REQUIRE(v2_get(chip, V2_TRI_OUT, &n) && n == 2);
            REQUIRE(v2_get(chip, V2_PIX_IN, &n) && n == area);
            REQUIRE(v2_get(chip, V2_Z_FAIL, &n) && n == fails[k]);
            REQUIRE(v2_get(chip, V2_PIX_OUT, &n) && n == 2*area - fails[k]);
            REQUIRE(v2_get(chip, V2_ALPHA_FAIL, &n) && !n);
            REQUIRE(v2_get(chip, V2_CHROMA_FAIL, &n) && !n);
            REQUIRE(v2_put(chip, V2_NOP, 1) && v2_get(chip, V2_TRI_OUT, &n) && n == 2);
            REQUIRE(v2_get(chip, V2_PIX_IN, &n) && !n);
            REQUIRE(v2_get(chip, V2_Z_FAIL, &n) && !n);
            REQUIRE(v2_get(chip, V2_PIX_OUT, &n) && !n);
            chip->reg[V2_PIX_OUT/4] = 0xffffffu;
            REQUIRE(v2_put(chip, V2_LFB_MODE, 0) && v2_put(chip, V2_LFB + 2048*k, 0));
            REQUIRE(v2_put(chip, V2_NOP, 2) && v2_get(chip, V2_TRI_OUT, &n) && !n);
            REQUIRE(v2_get(chip, V2_PIX_OUT, &n) && n == 1);
        }
    }
    puts("24-bit FBI counters: SLI ownership, Z, masks, RGB565 writes, rollover and NOP reset OK");
    /* Single-card double RGB at 1024x768 fits. Adding a third surface
       would exceed the installed 4 MiB framebuffer on that board. */
    configure(c, 1024, 768, false);
    uint32_t value;
    REQUIRE(v2_put(c, V2_LFB_MODE, V2_READ_Z) && !v2_get(c, V2_LFB, &value));
    REQUIRE(v2_put(c, V2_FBZ, V2_WRITE_Z) && !v2_put(c, V2_FILL, 0));
    configure(c, 1024, 768, true);
    REQUIRE(v2_put(c, V2_FBZ, V2_WRITE_Z) && v2_put(c, V2_FILL, 0));
    REQUIRE(v2_put(c, V2_LFB_MODE, 3 << 6) && !v2_get(c, V2_LFB, &value));
    printf("Z: %u pixels, iterated and constant comparisons, 3 masks, colour and depth readback OK\n", cases);
    free(c);
    free(s);
}

static void flip_test(void)
{
    enum { N = 800 * 600 };
    V2Card *c = calloc(3, sizeof *c);
    V2Stream *s = calloc(1, sizeof *s);
    uint16_t *image = malloc(N*2), *first = malloc(N*2), *ref = malloc(N*2);
    REQUIRE(c && s && image && first && ref);
    configure(c, 800, 600, true);
    configure(c+2, 800, 600, false);
    for (unsigned i = 0; i < 3; ++i) {
        if (!i) v2_scene(s, 800, 600);
        if (i == 1) v2_z_scene(s, 800, 600);
        if (i == 2) { s->n = 0; v2_push(s, V2_SWAP, 1); }
        feed(c, s);
        REQUIRE(!v2_vblank(c, c+1));
        feed(c+1, s);
        feed(c+2, s);
        REQUIRE(v2_scanout(c, c+1, image, N));
        if (i) REQUIRE(!memcmp(image, ref, N*2)); /* Previous front is still visible. */
        REQUIRE(v2_vblank(c, c+1) && v2_vblank(c+2, NULL));
        REQUIRE(c[0].front == (1 - (i & 1)) && c[1].front == c[0].front);
        REQUIRE(v2_scanout(c, c+1, image, N) && v2_scanout(c+2, NULL, ref, N));
        REQUIRE(!memcmp(image, ref, N*2));
        if (!i) memcpy(first, image, N*2);
        if (i == 1) {
            REQUIRE(memcmp(first, image, N*2) && c[0].rejected && c[1].rejected);
            REQUIRE(c[0].rejected + c[1].rejected == c[2].rejected);
        }
        if (i == 2) REQUIRE(!memcmp(first, image, N*2));
        printf("flip %u: front %u CRC32=%08lx rejected=%llu\n", i+1, c[0].front,
               crc32(0, (const Bytef *)image, N*2), (unsigned long long)c[2].rejected);
    }
    free(image); free(first); free(ref); free(s); free(c);
}

/* Register words must remain invisible until the complete packet has
   arrived. The explicit bump path is independent of address order. */
#include "setup-test.inc"
#include "texture-test.inc"
#include "orbit-test.inc"

#ifndef V2_STANDALONE
void v2_verify_motion(const uint16_t *observed)
{
    uint32_t checksum = orbit_test(observed);
    FILE *file = fopen("motion.crc", "wx");
    REQUIRE(file && fprintf(file, "%08x\n", checksum) == 9 && !fclose(file));
    png("orbit.png", observed, 1024, 768);
    png_frames("motion.png", observed, 1024, 768, ORBIT_FRAMES);
}
#endif

static void fifo_guards(void)
{
    V2Card *c = calloc(1, sizeof *c);
    V2Stream *s = calloc(1, sizeof *s);
    REQUIRE(c && s);
    configure(c, 800, 600, false);
    uint32_t color = (1u << 16) | (V2_COLOR1 << 1) | 1, read;
    REQUIRE(!v2_put(c, V2_CMD, color));
    v2_fifo_setup(s, false);
    feed(c, s);
    REQUIRE(!v2_put(c, V2_COLOR1, 99)); /* no direct register escape */
    REQUIRE(!v2_put(c, V2_CMD, color)); /* PCI FIFO writes still disabled */
    c->pci |= V2_PCI_FIFO;
    REQUIRE(!v2_get(c, V2_CMD, &read) && !v2_get(c, V2_CMD_BUMP, &read));
    REQUIRE(!v2_put(c, V2_CMD_BUMP, 1));
    REQUIRE(!v2_put(c, V2_CMD + 65536, 0) && !v2_put(c, V2_CMD + 2, 0));
    REQUIRE(!v2_put(c, V2_CMD + 0x80000, 0));
    REQUIRE(v2_put(c, V2_CMD, color));
    REQUIRE(!c->reg[V2_COLOR1/4] && c->reg[V2_CMD_DEPTH/4] == 1);
    REQUIRE(!v2_put(c, V2_INIT7, 0) && !v2_put(c, V2_CMD_READ, 0));
    REQUIRE(v2_put(c, V2_CMD + 12, 42) && !v2_put(c, V2_CMD + 12, 42));
    REQUIRE(c->reg[V2_CMD_HOLES/4] == 2);
    REQUIRE(v2_put(c, V2_CMD + 8, color) && c->reg[V2_CMD_HOLES/4] == 1);
    REQUIRE(!c->reg[V2_COLOR1/4] && c->reg[V2_CMD_MIN/4] == V2_RING_BASE);
    REQUIRE(v2_put(c, V2_CMD + 4, 123));
    REQUIRE(c->reg[V2_COLOR1/4] == 42 && !c->reg[V2_CMD_HOLES/4] && !c->reg[V2_CMD_DEPTH/4]);
    REQUIRE(c->reg[V2_CMD_MIN/4] == V2_RING_BASE + 12 && c->reg[V2_CMD_READ/4] == V2_RING_BASE + 16);
    REQUIRE(!v2_put(c, V2_CMD, 0)); /* old slots require a local jump */
    REQUIRE(v2_put(c, V2_CMD + 16, (V2_RING_BASE << 4) | 0x18));
    REQUIRE(v2_put(c, V2_CMD, (2u << 16) | (V2_COLOR1 << 1) | 1));
    REQUIRE(v2_put(c, V2_CMD + 4, 0xabcdef) && c->reg[V2_COLOR1/4] == 42);
    REQUIRE(v2_put(c, V2_CMD + V2_SWIZZLE + 8, 0x12345678) && c->reg[V2_COLOR1/4] == 0x78563412);
    REQUIRE(v2_put(c, V2_CMD + 12, (2u << 29) | (5 << 15) | (V2_RED << 1) | 4));
    REQUIRE(v2_put(c, V2_CMD + 16, 10) && v2_put(c, V2_CMD + 20, 20));
    REQUIRE(v2_put(c, V2_CMD + 24, 7) && !c->reg[V2_RED/4]);
    REQUIRE(v2_put(c, V2_CMD + 28, 7) && c->reg[V2_RED/4] == 10 &&
            c->reg[V2_RED/4+1] == 0 && c->reg[V2_RED/4+2] == 20);
    REQUIRE(v2_put(c, V2_INIT7, 0));
    /* Never put the FIFO over colour or Z. */
    REQUIRE(v2_put(c, V2_CMD_BASE, 1u << 16));
    REQUIRE(v2_put(c, V2_CMD_READ, 0) && v2_put(c, V2_CMD_MIN, UINT32_MAX) &&
            v2_put(c, V2_CMD_MAX, UINT32_MAX));
    REQUIRE(!v2_put(c, V2_INIT7, V2_EN | V2_OFFSCREEN));
    v2_fifo_setup(s, true);
    feed(c, s);
    REQUIRE(v2_put(c, V2_CMD + 4, 0x4411));
    REQUIRE(!v2_put(c, V2_CMD_BUMP, 2) && !v2_put(c, V2_CMD_BUMP, UINT32_MAX));
    REQUIRE(v2_put(c, V2_CMD, color) && !c->reg[V2_CMD_DEPTH/4]);
    REQUIRE(v2_put(c, V2_CMD_BUMP, 1) && c->reg[V2_COLOR1/4] == 0x78563412);
    REQUIRE(v2_put(c, V2_CMD_BUMP, 1) && c->reg[V2_COLOR1/4] == 0x4411);
    REQUIRE(v2_put(c, V2_INIT7, 0));
    const uint32_t invalid[] = {
        1, 4, 7, 8, 0x18, 0x80000000, (1u << 16) | (V2_INIT7 << 1) | 1,
        (1u << 16) | (V2_CMD_BUMP << 1) | 1, 0xffff8001, 0xffff0001,
        5, 13, 0x4000000d, 0xc0000005, 0x8040000d, 0xc400000d, 0x803ffffd,
        3, 0x43, 0xdb, 0x100c3, 0x200c3, 0x400c3, 0x040000c3 /* W1, ST1, reserved */
    };
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
        configure(c, 800, 600, false);
        feed(c, s);
        c->pci |= V2_PCI_FIFO;
        REQUIRE(v2_put(c, V2_CMD, invalid[i]) && v2_put(c, V2_CMD + 4, 0));
        REQUIRE(!v2_put(c, V2_CMD_BUMP, 2));
        REQUIRE(v2_put(c, V2_INIT0, V2_FIFO_RESET) && !v2_put(c, V2_INIT7, 0));
        REQUIRE(v2_put(c, V2_INIT0, V2_GFX_RESET | V2_FIFO_RESET) && v2_put(c, V2_INIT7, 0));
        REQUIRE(!c->fifo.stored && !c->reg[V2_CMD_DEPTH/4] && !c->reg[V2_CMD_HOLES/4]);
        REQUIRE(v2_put(c, V2_INIT0, 0));
        feed(c, s);
        REQUIRE(v2_put(c, V2_CMD, color) && v2_put(c, V2_CMD+4, 0x102030) &&
                v2_put(c, V2_CMD_BUMP, 2) && c->reg[V2_COLOR1/4] == 0x102030);
    }
    free(s);
    free(c);
    puts("FIFO: publication, holes, swizzle, masked writes, bounds and wrap OK");
}

static void fifo_downloads(void)
{
    V2Card *c = calloc(1, sizeof *c);
    V2Stream *s = calloc(1, sizeof *s);
    REQUIRE(c && s);
    v2_fifo_setup(s, true);
    /* Relative, BAR-relative and mapped addresses. The final two spans
       begin in range but would cross a scanline or mip-level boundary. */
    const unsigned addresses[] = {0, 0x01400000, 0x00a00000, 3, 0x2000000, 1596, 0x81fffc};
    for (unsigned i = 0; i < sizeof addresses / sizeof addresses[0]; ++i) {
        configure(c, 800, 600, false);
        bool tex = i == 2 || i == 6;
        REQUIRE(v2_put(c, V2_TEX_MODE, V2_565));
        c->pci |= V2_PCI_FIFO;
        feed(c, s);
        REQUIRE(v2_put(c, V2_CMD, (tex ? 0xc0000000 : 0x80000000) | (2u << 3) | 5));
        REQUIRE(v2_put(c, V2_CMD+4, addresses[i]));
        REQUIRE(v2_put(c, V2_CMD+8, 0x11223344) && v2_put(c, V2_CMD_BUMP, 3));
        REQUIRE(!c->stores && !c->downloads && !c->fifo.packets[5]);
        REQUIRE(v2_put(c, V2_CMD+12, 0xabcd1234));
        REQUIRE(v2_put(c, V2_CMD_BUMP, 1) == (i < 3));
        if (i >= 3) {
            REQUIRE(!c->stores && !c->downloads && !c->fifo.packets[5]);
            continue;
        }
        const uint16_t *p = tex ? c->texture[1] : c->frame;
        REQUIRE(c->fifo.packets[5] == 1 && c->stores + c->downloads == 4);
        REQUIRE(p[0] == 0x3344 && p[1] == 0x1122 && p[2] == 0x1234 && p[3] == 0xabcd && !p[4]);
    }
    free(s);
    free(c);
    puts("FIFO packet 5: ordered LFB and TMU pairs, incomplete spans and boundaries OK");
}

static void fifo_scene(bool depth)
{
    enum { N = 800 * 600 };
    V2Card *c = calloc(3, sizeof *c);
    V2Stream *draw = calloc(1, sizeof *draw), *cmd = calloc(1, sizeof *cmd);
    uint16_t *ref = malloc(N * 2), *image = malloc(N * 2);
    REQUIRE(c && draw && cmd && ref && image);
    if (depth) v2_z_scene(draw, 800, 600);
    else v2_scene(draw, 800, 600);
    configure(c+2, 800, 600, false);
    feed(c+2, draw);
    REQUIRE(v2_vblank(c+2, NULL) && v2_scanout(c+2, NULL, ref, N));
    for (int manual = 0; manual <= 1; manual++) {
        configure(c, 800, 600, true);
        unsigned end = v2_pack(cmd, draw, manual);
        for (int board = 0; board < 2; board++) {
            V2Card *b = c + board;
            b->pci |= V2_PCI_FIFO;
            feed(b, cmd);
            REQUIRE(b->fifo.packets[1] && b->fifo.packets[4] && b->fifo.jumps && !b->fifo.stored);
            REQUIRE(b->fifo.packets[5] == (depth ? 0u : 48u));
            REQUIRE(b->downloads == c[2].downloads && !memcmp(b->texture, c[2].texture, sizeof b->texture));
            REQUIRE(b->reg[V2_CMD_READ/4] == end && !b->reg[V2_CMD_DEPTH/4] && !b->reg[V2_CMD_HOLES/4]);
            REQUIRE(b->triangles == c[2].triangles);
        }
        REQUIRE(v2_vblank(c, c+1) && v2_scanout(c, c+1, image, N));
        REQUIRE(!memcmp(image, ref, N * 2));
        REQUIRE(c[0].rejected + c[1].rejected == c[2].rejected);
#ifndef V2_STANDALONE
        memset(image, 0, N * 2);
        v2_rs_render(800, 600, cmd, image);
        REQUIRE(!memcmp(image, ref, N * 2));
#endif
        printf("FIFO %s: %u words, %u runs, %u masked, %u spans, %u wraps, read=%08x, CRC32=%08lx\n",
               manual ? "bump" : "automatic", c->fifo.writes, c->fifo.packets[1],
               c->fifo.packets[4], c->fifo.packets[5], c->fifo.jumps, end, crc32(0, (const Bytef *)image, N*2));
    }
    free(image); free(ref); free(cmd); free(draw); free(c);
}

static void monitor_test(void)
{
    V2Monitor *m = calloc(1, sizeof *m);
    V2Card *a = calloc(2, sizeof *a), *b = a ? a+1 : NULL;
    REQUIRE(a && m && !v2_monitor(m, NULL));
    configure(a, 1024, 768, true);
    REQUIRE(!v2_monitor(m, a) && v2_put(a, V2_INIT0, 2));
    REQUIRE(v2_put(a, V2_INIT0, V2_3D) && !v2_monitor(m, a));
    unsigned mode = a->reg[V2_INIT1/4];
    REQUIRE(v2_put(a, V2_INIT1, mode | V2_OUTPUT) && v2_linked(a, b));
    a->frame[0] = 0xf800; b->frame[0] = 0x07e0;
    b->frame[1024*384-1] = 0x001f;
    REQUIRE(v2_monitor(m, a) == 1 && m->width == 1024 && m->height == 768 && m->resized && m->dirty);
    REQUIRE(m->pixels[0] == 0xff0000 && m->pixels[1024] == 0x00ff00 && m->pixels[1024*768-1] == 0xff);
    REQUIRE(v2_monitor(m, a) == 1 && !m->dirty && !m->resized);
    REQUIRE(v2_put(b, V2_LFB+2048, 0xffff));
    REQUIRE(v2_monitor(m, a) == 1 && m->dirty && !m->resized && m->pixels[1024] == 0xffffff);
    REQUIRE(v2_put(a, V2_LFB_MODE, 16) && v2_put(a, V2_LFB, 0x001f));
    REQUIRE(v2_put(b, V2_TEX_MODE, V2_565) && v2_put(b, V2_TEX, 0x07e0));
    REQUIRE(v2_put(b, V2_FBZ, V2_WRITE_Z) && v2_put(b, V2_CLIP_X, 1024) &&
            v2_put(b, V2_CLIP_Y, 768) && v2_put(b, V2_FILL, 0));
    REQUIRE(v2_monitor(m, a) == 1 && !m->dirty && m->pixels[0] == 0xff0000);
    REQUIRE(v2_put(a, V2_SWAP, 1) && v2_put(b, V2_SWAP, 1));
    REQUIRE(v2_monitor(m, a) == 1 && !m->dirty && m->pixels[0] == 0xff0000);
    REQUIRE(v2_vblank(a, b) && v2_monitor(m, a) == 1 && m->dirty && m->pixels[0] == 0xff);
    REQUIRE(v2_put(a, V2_SWAP, 0) && v2_put(b, V2_SWAP, 0));
    REQUIRE(v2_monitor(m, a) == 1 && m->dirty && m->pixels[0] == 0xff0000);
    REQUIRE(v2_put(b, V2_INIT1, mode | V2_OUTPUT) && v2_monitor(m, a) == -1 && !v2_monitor(m, a));
    REQUIRE(v2_put(b, V2_INIT1, mode) && v2_monitor(m, a) == 1);
    b->pending = 1;
    REQUIRE(v2_monitor(m, a) == -1);
    b->pending = 0;
    for (unsigned flag = V2_VIDEO_RESET; flag <= V2_VIDEO_BLANK; flag <<= 4) {
        REQUIRE(v2_put(a, V2_INIT1, mode | V2_OUTPUT | flag));
        REQUIRE(v2_put(b, V2_INIT1, mode | flag) && !v2_monitor(m, a));
    }
    REQUIRE(v2_put(a, V2_INIT1, mode | V2_OUTPUT) && v2_put(b, V2_INIT1, mode));
    REQUIRE(v2_monitor(m, a) == 1 && v2_put(a, V2_INIT0, 0));
    REQUIRE(v2_monitor(m, a) == -1 && !v2_monitor(m, a));
    free(a); free(m);
    puts("Monitor: primary pins, interleave, stale frames, blank, lost link and 2D restore OK");
}

#ifdef V2_TEXTURE_SCENE
static void filter_scene(const char *dump)
{
    enum { N = 1024*768 };
    V2Card *cards = calloc(3,sizeof(*cards));
    V2Stream *s = malloc(sizeof(*s)), *fifo = malloc(sizeof(*fifo));
    uint16_t *one = malloc(2*N), *pair = malloc(2*N);
    REQUIRE(cards && s && fifo && one && pair);
    configure(cards,1024,768,true);
    configure(cards+2,1024,768,false);
    texture_scene(s);
    feed(cards+2,s);
    REQUIRE(v2_vblank(cards+2,NULL) && v2_scanout(cards+2,NULL,one,N));
    v2_pack(fifo,s,true);
    for (int i = 0; i < 2; ++i) {
        cards[i].pci |= V2_PCI_FIFO;
        feed(cards+i,fifo);
        REQUIRE(cards[i].downloads == 2*3*96*96);
        REQUIRE(cards[i].fifo.packets[5] == 2*192);
    }
    REQUIRE(v2_vblank(cards,cards+1) && v2_scanout(cards,cards+1,pair,N));
    REQUIRE(!memcmp(one,pair,2*N));
#ifndef V2_STANDALONE
    v2_rs_render(1024,768,fifo,pair);
    REQUIRE(!memcmp(one,pair,2*N));
#endif
    if (dump) png(dump,pair,1024,768);
    printf("Perspective: 2 x 3 texture patches, %u FIFO writes, %u SLI pixels, CRC32=%08lx\n",
           fifo->n, N, crc32(0, (const Bytef *)pair, N*2));
    free(one);
    free(pair);
    free(fifo);
    free(s);
    free(cards);
}
#endif

#include "video-test.inc"
#include "upload-test.inc"
#include "chroma-test.inc"
#include "lfb-test.inc"
#include "fog-test.inc"
#include "direct-test.inc"

void v2_check(const char *dump)
{
    check_edges();
    clip_origin();
    stipple_test();
    monitor_test();
    video_probes();
    direct_test();
    upload_test();
    fifo_guards();
    fifo_downloads();
    packet3();
    texture_test();
    orbit_test(NULL);
    fifo_scene(true);
    fifo_scene(false);
    depth_test();
    flip_test();
    exercise(640, 480, NULL);
    exercise(800, 600, NULL);
#ifdef V2_TEXTURE_SCENE
    exercise(1024, 768, NULL);
    filter_scene(dump);
#else
    exercise(1024, 768, dump);
#endif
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
