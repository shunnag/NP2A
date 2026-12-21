// NP2A | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Intel SDM Vol. 2: compare the four aggregation rules lane by lane.
// The program also runs as x86_64 on Rosetta, where it cross-checks
// the oracle against the four actual SSE4.2 opcodes for each imm8.
#include <np2a_pcmp.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    unsigned index, flags;
    uint8_t mask[16];
} Result;

static int element(const uint8_t *p, unsigned i, unsigned control)
{
    int v;
    if (control & 1) {
        v = p[i * 2] + p[i * 2 + 1] * 256;
        if ((control & 2) && v >= 32768) v -= 65536;
    } else {
        v = p[i];
        if ((control & 2) && v >= 128) v -= 256;
    }
    return v;
}

static unsigned length(const uint8_t *p, unsigned control, int implicit, int32_t reg)
{
    unsigned n = (control & 1) ? 8 : 16, i = 0;
    if (!implicit) {
        long long count = llabs((long long)reg);
        return count < n ? (unsigned)count : n;
    }
    while (i < n && element(p, i, control)) i++;
    return i;
}

static Result oracle(const uint8_t *a, const uint8_t *b, unsigned c, int implicit, int32_t ax, int32_t dx)
{
    unsigned n = c & 1 ? 8 : 16;
    unsigned x = length(a, c, implicit, ax), y = length(b, c, implicit, dx);
    Result r = {.index = n, .flags = (x < n ? 128 : 0) + (y < n ? 64 : 0)};
    for (unsigned j = 0; j < n; ++j) {
        int v = element(b, j, c), bit = 0;
        switch (c & 12) {
        case 0:
            for (unsigned i = 0; i < x; ++i)
                bit |= j < y && element(a, i, c) == v;
            break;
        case 4:
            for (unsigned i = 1; i < x; i += 2)
                bit |= j < y && element(a, i - 1, c) <= v && v <= element(a, i, c);
            break;
        case 8:
            bit = (j >= x && j >= y) || (j < x && j < y && element(a, j, c) == v);
            break;
        case 12:
            bit = 1;
            for (unsigned i = 0; i < x && j + i < n; ++i)
                if (j + i >= y || element(b, j + i, c) != element(a, i, c)) bit = 0;
            break;
        }
        if ((c & 48) == 16 || ((c & 48) == 48 && j < y)) bit = !bit;
        if (!bit) continue;
        r.flags |= j ? 1 : 2049;
        if ((c & 64) || r.index == n) r.index = j;
        if (!(c & 64)) r.mask[j / 8] |= 1u << (j % 8);
        else if (n == 16) r.mask[j] = 255;
        else r.mask[2 * j] = r.mask[2 * j + 1] = 255;
    }
    return r;
}

#if defined(__x86_64__)
typedef uint8_t V16 __attribute__((vector_size(16)));
#define TEST(kind, i) __asm__ volatile ( \
    "pcmp" kind "stri %8, %5, %4\n\tpushfq\n\tpopq %0\n\t" \
    "pcmp" kind "strm %8, %5, %4\n\tpushfq\n\tpopq %2\n\tmovdqa %%xmm0, %3" \
    : "=&r"(fi), "=c"(r.index), "=r"(fm), "=x"(mask) \
    : "x"(lhs), "x"(rhs), "a"(ax), "d"(dx), "i"(i) : "cc", "xmm0")
#define PAIR(i) case i: if (implicit) TEST("i", i); else TEST("e", i); break;
#define FOUR(i) PAIR(i) PAIR(i+1) PAIR(i+2) PAIR(i+3)
#define ROW(i) FOUR(i) FOUR(i+4) FOUR(i+8) FOUR(i+12)
static Result native(const uint8_t *a, const uint8_t *b, unsigned c, int implicit, int32_t ax, int32_t dx)
{
    Result r;
    V16 lhs, rhs, mask;
    uint64_t fi, fm;
    memcpy(&lhs, a, 16);
    memcpy(&rhs, b, 16);
    switch (c) {
    ROW(0) ROW(16) ROW(32) ROW(48) ROW(64) ROW(80) ROW(96) ROW(112)
    ROW(128) ROW(144) ROW(160) ROW(176) ROW(192) ROW(208) ROW(224) ROW(240)
    default: abort();
    }
    if ((fi ^ fm) & 0x8d5) abort();
    r.flags = fi & 0x8d5;
    memcpy(r.mask, &mask, 16);
    return r;
}
#endif

static uint32_t seed = 0x9821;
static uint32_t next(void)
{
    seed = seed * 1664525u + 1013904223u;
    return seed;
}

static void check(const char *name, unsigned row, unsigned c, int implicit, int ax, int dx,
                  Result want, Result got)
{
    if (got.flags == want.flags && got.index == want.index && !memcmp(got.mask, want.mask, 16)) return;
    fprintf(stderr, "%s row=%u imm=%02x implicit=%d EAX=%d EDX=%d flags=%x/%x index=%u/%u\n",
            name, row, c, implicit, ax, dx, want.flags, got.flags, want.index, got.index);
    exit(1);
}

int main(int argc, char **argv)
{
    int cases = argc > 1 ? atoi(argv[1]) : 512;
    if (cases < 1 || cases > 1000000) return 2;
    static const int32_t sizes[] = {0, 1, -1, 2, 7, -7, -8, 8, 9, -9, 15, -15, 16, -16,
                                    17, -17, 0x10000, -0x10000, INT32_MIN, INT32_MAX};
    unsigned count = sizeof(sizes) / sizeof(*sizes);
    for (unsigned row = 0; row < (unsigned)cases; ++row) {
        uint8_t x[19], y[21], out[18];
        uint8_t *a = x + 3, *b = y + 5;
        for (unsigned j = 0; j < 16; ++j) {
            unsigned mask = row % 4 == 0 ? 15 : 255;
            a[j] = (next() >> 24) & mask;
            b[j] = row % 7 == 0 ? a[j] : (next() >> 24) & mask;
        }
        if (row % 3 == 1) a[row % 16] = b[(row >> 4) % 16] = 0;
        if (row % 3 == 2) {
            a[2 * (row % 8)] = a[2 * (row % 8) + 1] = 0;
            b[2 * ((row >> 3) % 8)] = b[2 * ((row >> 3) % 8) + 1] = 0;
        }
        if (row % 5 == 1) memcpy(b + 13, a, 3);
        int32_t ax = sizes[row % count], dx = sizes[(row / count) % count];
        for (unsigned c = 0; c < 256; ++c) for (int implicit = 0; implicit < 2; ++implicit) {
            Result want = oracle(a, b, c, implicit, ax, dx);
            NP2APcmp r = np2a_pcmp(a, b, c, implicit, ax, dx);
            Result got = {.index = np2a_pcmp_index(r.bits, c), .flags = r.flags};
            out[0] = 21;
            out[17] = 98;
            np2a_pcmp_mask(out + 1, r.bits, c);
            if (out[0] != 21 || out[17] != 98) abort();
            memcpy(got.mask, out + 1, 16);
            check("C", row, c, implicit, ax, dx, want, got);
#if defined(__x86_64__)
            check("x86", row, c, implicit, ax, dx, want, native(a, b, c, implicit, ax, dx));
#endif
        }
    }
    printf("%u index/mask pairs, 256 controls, flags and destinations OK\n", (unsigned)cases * 512);
    return 0;
}
