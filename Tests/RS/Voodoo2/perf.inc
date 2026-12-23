/* Same recorded writes, including texture downloads, on one, two
 * sequential and two concurrent boards. No emulated CPU or Windows.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <dispatch/dispatch.h>
#include <time.h>

struct work {
    V2Card *boards;
    const V2Stream *writes;
};

static void submit(void *context, size_t index)
{
    struct work *w = context;
    feed(w->boards + index, w->writes);
}

static void present(struct work *w, unsigned mode, uint16_t *output, unsigned n)
{
    V2Card *a = w->boards, *b = mode ? a + 1 : NULL;
    if (mode == 2) {
        dispatch_apply_f(2, DISPATCH_APPLY_AUTO, w, submit);
    } else {
        submit(w, 0);
        if (b) submit(w, 1);
    }
    REQUIRE(a->pending && v2_vblank(a, b) && v2_scanout(a, b, output, n));
}

static int compare_ns(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}

static void benchmark(unsigned width, unsigned height)
{
    enum { SAMPLES = 9, REPEATS = 12 };
    const unsigned n = width * height;
    uint64_t cpu[3][SAMPLES], wall[3][SAMPLES];
    V2Stream *cmd = calloc(1, sizeof *cmd);
    V2Card *cards = calloc(5, sizeof *cards);
    uint16_t *ref = malloc(n*2), *out = malloc(n*2);
    REQUIRE(cmd && cards && ref && out);
    v2_scene(cmd, width, height);
    struct work w[] = {{cards,cmd}, {cards+1,cmd}, {cards+3,cmd}};
    for (unsigned mode = 0; mode < 3; ++mode) {
        configure(w[mode].boards, width, height, mode != 0);
        present(w + mode, mode, out, n);
        if (!mode) memcpy(ref, out, n*2);
        else REQUIRE(!memcmp(out, ref, n*2));
    }
    for (unsigned i = 0; i < SAMPLES; ++i) {
        for (unsigned j = 0; j < 3; ++j) {
            unsigned m = (i+j) % 3;
            uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
            uint64_t used = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
            for (unsigned f = 0; f < REPEATS; ++f) present(w + m, m, out, n);
            cpu[m][i] = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - used;
            wall[m][i] = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - start;
            REQUIRE(!memcmp(out, ref, n*2));
        }
    }
    for (unsigned m = 0; m < 3; ++m) {
        qsort(cpu[m], SAMPLES, sizeof(uint64_t), compare_ns);
        qsort(wall[m], SAMPLES, sizeof(uint64_t), compare_ns);
        printf("render %ux%u %s wall=%.3f ms cpu=%.3f ms CRC32=%08lx\n",
               width, height, !m ? "single" : m == 1 ? "serial" : "parallel",
               (double)wall[m][SAMPLES/2] / (1e6 * REPEATS),
               (double)cpu[m][SAMPLES/2] / (1e6 * REPEATS),
               crc32(0, (const Bytef *)ref, n*2));
    }
    free(ref);
    free(out);
    free(cards);
    free(cmd);
}
