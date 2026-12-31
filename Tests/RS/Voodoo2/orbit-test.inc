/* Compare packed strips and independent triangles against register
 * writes for every pixel of every frame.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#define ORBIT_EMIT(context, index, value) v2_push((V2Stream *)(context), V2_CMD + 4*(index), value)
#include "orbit.h"
#undef ORBIT_EMIT
#include "list.h"

/* Standalone reference, independent of the Glide source. Use actual
   floating-point conversion to check the kernel's integer validation. */
static void orbit_point(unsigned *w, const Projection *p)
{
    float xy[] = {p->x/16.0f, p->y/16.0f}, z = p->z;
    memcpy(w, xy, sizeof xy);
    w[2] = ((unsigned)p->r << 16) | p->bg;
    memcpy(w+3, &z, sizeof z);
}

static unsigned orbit_list(V2Stream *out, const Projection *points, unsigned index, int strips)
{
    unsigned words[TRI_LIST_WORDS], count = 0;
    for (unsigned ring = 0; ring < 2; ++ring) {
        const Projection *base = points + ring * TUBE * RIM;
        for (unsigned row = 0; row < RIM; ++row) {
            const Projection *a = base + TUBE*row, *b = base + TUBE*((row+1)%RIM);
            if (strips) {
                words[count++] = 0x12001403u | (15u << 6) | 8u;
                for (unsigned y = 0; y <= TUBE; ++y) {
                    orbit_point(words+count, a + y%TUBE);
                    count += 4;
                    if (y == 7) words[count++] = 0x12001403u | (11u << 6) | 16u;
                    orbit_point(words+count, b + y%TUBE);
                    count += 4;
                }
                continue;
            }
            for (unsigned y = 0; y < TUBE; ++y) {
                unsigned n = (y+1)%TUBE;
                const Projection *v[] = {a+y, b+y, a+n, b+n};
                for (unsigned t = 0; t < 2; ++t) {
                    words[count++] = 0x120014c3u;
                    for (unsigned i = 0; i < 3; ++i) {
                        orbit_point(words+count, v[t+i]);
                        count += 4;
                    }
                }
            }
        }
    }
    REQUIRE(count == (strips ? ORBIT_WORDS : TRI_LIST_WORDS));
    unsigned size = count * sizeof(*words);
    REQUIRE(!v2_expected_list(points, NULL, size, strips));
    REQUIRE(!v2_expected_list(points, words, size - 4, strips));
    REQUIRE(!v2_expected_list(points, words, size + 4, strips));
    REQUIRE(!v2_expected_list(points, words, size, !strips));
    const unsigned corrupt[] = {0, 3, 61, count/2, count-1};
    for (unsigned i = 0; i < sizeof corrupt / sizeof *corrupt; ++i) {
        words[corrupt[i]] ^= 1;
        REQUIRE(!v2_expected_list(points, words, size, strips));
        words[corrupt[i]] ^= 1;
    }
    REQUIRE(v2_expected_list(points, words, size, strips));
    for (unsigned i = 0; i < count; ++i) v2_push(out, V2_CMD + 4*index++, words[i]);
    return index;
}

static void orbit_triangle(V2Stream *s, const Projection *a, const Projection *b, const Projection *d)
{
    V2Facet f = {.p = {{a->x,a->y}, {b->x,b->y}, {d->x,d->y}}, .z = {a->z,b->z,d->z}};
    if (!v2_z_plane(s, &f)) return;
    int64_t area = v2_side(f.p[0], f.p[1], f.p[2]);
    unsigned rgb[] = {(a->r << 16) | a->bg, (b->r << 16) | b->bg, (d->r << 16) | d->bg};
    for (unsigned k = 0; k < 3; ++k) {
        int64_t r = (rgb[0] >> (16-8*k)) & 255;
        int64_t g = (rgb[1] >> (16-8*k)) & 255;
        int64_t t = (rgb[2] >> (16-8*k)) & 255;
        int64_t dx = r*(b->y-d->y) + g*(d->y-a->y) + t*(a->y-b->y);
        int64_t dy = r*(d->x-b->x) + g*(a->x-d->x) + t*(b->x-a->x);
        v2_push(s, V2_RED+4*k, (uint32_t)r << 12);
        v2_push(s, V2_RED+4*k+32, (uint32_t)(dx * 65536 / area));
        v2_push(s, V2_RED+4*k+64, (uint32_t)(dy * 65536 / area));
    }
    v2_face(s, f.p[0], f.p[1], f.p[2]);
}

static void orbit_direct(V2Stream *s, const Projection *points)
{
    orbit_background(s);
    for (unsigned ring = 0; ring < 2; ++ring) {
        for (unsigned x = 0; x < RIM; ++x) {
            const Projection *a = points + TUBE*x;
            const Projection *b = points + TUBE*((x+1)%RIM);
            for (unsigned y = 0; y < TUBE; ++y) {
                unsigned n = (y+1)%TUBE;
                orbit_triangle(s, a+y, b+y, a+n);
                orbit_triangle(s, b+y, a+n, b+n);
            }
        }
        points += TUBE*RIM;
    }
    v2_push(s, V2_SWAP, 1);
}

enum { ORBIT_PIXELS = 1024 * 768 };

/* When a guest capture is present it is the candidate. Without Windows,
   compare both the colour and auxiliary buffers directly on both boards. */
static uint32_t orbit_test(const uint16_t *observed)
{
    V2Stream *s = calloc(1, sizeof *s), *packet = calloc(1, sizeof *packet);
    V2Card *cards = calloc(observed ? 2 : 8, sizeof *cards);
    uint16_t *expected = malloc(2 * ORBIT_PIXELS), *actual = malloc(2 * ORBIT_PIXELS);
    REQUIRE(cards && s && packet && actual && expected);
    configure(cards, 1024, 768, true);
    if (!observed) {
        configure(cards+2, 1024, 768, true);
        configure(cards+4, 1024, 768, true);
        configure(cards+6, 1024, 768, true);
    }
    Projection points[ORBIT_POINTS];
    uLong combined = 0;
    uint32_t seen[ORBIT_FRAMES];
    for (unsigned f = 0; f < ORBIT_FRAMES; ++f) {
        orbit_project(points, f);
        orbit_direct(s, points);
        feed(cards, s);
        feed(cards+1, s);
        REQUIRE(v2_vblank(cards, cards+1));
        REQUIRE(v2_scanout(cards, cards+1, expected, ORBIT_PIXELS));
        seen[f] = (uint32_t)crc32(0, (const Bytef *)expected, 2*ORBIT_PIXELS);
        for (unsigned i = 0; i < f; ++i) REQUIRE(seen[i] != seen[f]);
        combined = crc32(combined, (const Bytef *)expected, 2*ORBIT_PIXELS);
        if (observed) {
            REQUIRE(!memcmp(observed+f*ORBIT_PIXELS, expected, 2*ORBIT_PIXELS));
            continue;
        }
        for (unsigned mode = 0; mode < 3; ++mode) {
            V2Card *pair = cards + 2 + 2*mode;
            bool list = mode == 1;
            unsigned ring = list ? V2_LIST_BASE : V2_RING_BASE;
            unsigned words = list ? TRI_LIST_WORDS : ORBIT_WORDS;
            unsigned base = orbit_prefix(packet, s, ring, words);
            unsigned end = mode ? orbit_list(packet, points, base, mode == 2) : orbit_emit(packet, points, base);
            REQUIRE(end == base + words);
            v2_push(packet, V2_CMD + 4*end++, (1u << 16) | (V2_SWAP << 1) | 1);
            v2_push(packet, V2_CMD + 4*end++, 1);
            v2_push(packet, V2_CMD_BUMP, end);
            v2_push(packet, V2_INIT7, 0);
            for (unsigned i = 0; i < 2; ++i) {
                V2Card *b = pair + i;
                b->pci |= V2_PCI_FIFO;
                feed(b, packet);
                REQUIRE(!b->fifo.stored && b->fifo.packets[3] == (list ? TRI_LIST_COUNT : ORBIT_PACKETS));
                REQUIRE(b->reg[V2_CMD_READ/4] == ring + 4*end);
                REQUIRE(b->triangles == cards[i].triangles && b->rejected == cards[i].rejected);
                V2Surface view;
                REQUIRE(v2_surface(b, &view));
                REQUIRE(!memcmp(cards[i].frame, b->frame, view.words*6));
            }
            REQUIRE(v2_vblank(pair, pair+1));
            REQUIRE(v2_scanout(pair, pair+1, actual, ORBIT_PIXELS));
            REQUIRE(!memcmp(actual, expected, 2*ORBIT_PIXELS));
        }
    }
    printf("%s: %u distinct frames, %u pixels, %s, CRC32=%08lx\n",
           observed ? "WDM orbit" : "FIFO orbit", ORBIT_FRAMES, ORBIT_FRAMES * ORBIT_PIXELS,
           observed ? "register reference" : "two strip layouts and independent triangles", combined);
    free(actual);
    free(expected);
    free(cards);
    free(packet);
    free(s);
    return (uint32_t)combined;
}
