// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Build as one translation unit to compare internal rows without exporting
// either path or changing the app's dispatch. No ROM, driver or Windows.
#include "nd2.c"
#include <assert.h>
#include <stdio.h>
#include <time.h>

enum { N = 1024 * 768 };
static uint32_t src[N], dst[N], reference[N];

__attribute__((noinline))
static void portable(uint32_t *out, const uint32_t *in, unsigned n, unsigned scale, bool alpha)
{
    for (unsigned i = 0; i < n; ++i) out[i] = blend_pixel(in[i], out[i], scale, alpha);
}

__attribute__((noinline))
static void native(uint32_t *out, const uint32_t *in, unsigned n, unsigned scale, bool alpha)
{
    blend_row(out, in, n, scale, alpha);
}

static void compare(void)
{
    for (unsigned i = 0; i < N; ++i) {
        src[i] = i * 11963531u;
        dst[i] = i * 4125321u + 234u;
    }
    // Check all four X/B/G/R bytes, including malformed non-premultiplied
    // samples, unaligned vectors, short rows and untouched neighbours.
    for (unsigned i = 0; i < 512; ++i) {
        unsigned length = i < 16 ? i : 237 * 143 - (i & 3);
        unsigned scale = i < 256 ? i : 255;
        unsigned first = 1 + ((i >> 2) & 3);
        memcpy(reference, dst, (first + length + 1) * 4);
        portable(reference + first, src + first, length, scale, i >= 256);
        native(dst + first, src + first, length, scale, i >= 256);
        assert(!memcmp(reference, dst, (first + length + 1) * 4));
    }
}

static void time_case(unsigned width, unsigned height, bool alpha)
{
    unsigned n = width * height, loops = 10000000u / n;
    double ns[2][4];
    unsigned count[2] = {0};
    for (unsigned pass = 0; pass < 8; ++pass) {
        unsigned opt = (0x69u >> pass) & 1; // ABBA, BAAB
        void (*row)(uint32_t *, const uint32_t *, unsigned, unsigned, bool) = opt ? native : portable;
        for (unsigned i = 0; i < n; ++i) dst[i] = i * 4125321u + 234u;
        clock_t start = clock();
        for (unsigned k = 0; k < loops; ++k) for (unsigned y = 0; y < n; y += width)
            row(dst + y, src + y, width, alpha ? 255 : 117, alpha);
        double value = (double)(clock() - start) * 1e9 / CLOCKS_PER_SEC / n / loops;
        if (!pass) memcpy(reference, dst, n * 4);
        else assert(!memcmp(reference, dst, n * 4));
        unsigned i = count[opt]++;
        for (; i && ns[opt][i-1] > value; --i) ns[opt][i] = ns[opt][i-1];
        ns[opt][i] = value;
    }
    double old = (ns[0][1] + ns[0][2]) / 2, current = (ns[1][1] + ns[1][2]) / 2;
    printf("%-12s %4ux%3u portable %.3f native %.3f CPU ns/pixel, %.2fx\n",
           alpha ? "per-pixel" : "constant", width, height, old, current, old / current);
}

int main(void)
{
    compare();
    for (int alpha = 0; alpha < 2; ++alpha) {
        time_case(7, 128, alpha);
        time_case(216, 128, alpha);
        time_case(1024, 768, alpha);
    }
    return 0;
}
