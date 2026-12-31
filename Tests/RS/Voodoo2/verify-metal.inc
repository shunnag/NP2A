/* CPU replay of a completed Metal job. Only linked into the disposable
 * host used by the PCI and Windows graphics tests.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#define V2_API __attribute__((visibility("default")))
#define V2_REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "Voodoo2 line %d: %s\n", __LINE__, #expr); (exit)(1); \
} } while (0)

static unsigned metal_checked, metal_declined;
enum { V2_TIMES = 1024 };
static uint64_t metal_times[V2_TIMES], cpu_times[V2_TIMES];

static V2Card *reference;
static unsigned submitted_hit, submitted_words, replays;
static uint64_t submit_ns;

static void compare_result(void)
{
    const uint8_t *a = (const uint8_t *)reference, *b = (const uint8_t *)v2_chip;
    size_t bytes = sizeof(*reference) * rs_v2_count;
    if (memcmp(a, b, bytes)) {
        size_t at = 0;
        while (at < bytes && a[at] == b[at]) ++at;
        fprintf(stderr, "GPU %u retry %u byte %zu CPU=%u actual=%u\n",
                metal_checked, metal_declined, at, a[at], b[at]);
        V2_REQUIRE(false);
    }
    free(reference);
    reference = NULL;
}

static bool v2_checked_bump(unsigned hit, unsigned words)
{
    if (words < 512 || !getenv("NP2A_RS_VERIFY_V2_METAL")) return v2_batch(hit, words);
    V2_REQUIRE(!reference && rs_v2_count && rs_v2_count <= 2);
    reference = malloc(sizeof(*reference) * rs_v2_count);
    V2_REQUIRE(reference);
    memcpy(reference, v2_chip, sizeof(*reference) * rs_v2_count);
    uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    bool used = v2_batch(hit, words);
    if (used) {
        submit_ns = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - start;
        submitted_hit = hit;
        submitted_words = words;
    } else {
        ++metal_declined;
        compare_result();
    }
    return used;
}

// Preserve the real interval of guest execution between submission and
// completion. Only time the two synchronous parts on the core thread.
static void v2_checked_finish(void)
{
    if (!reference) {
        v2_finish();
        return;
    }
    V2_REQUIRE(v2_submitted == submitted_words);
    uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    v2_finish();
    uint64_t middle = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    for (unsigned i = 0; i < rs_v2_count; ++i) {
        if (submitted_hit & (1 << i))
            V2_REQUIRE(v2_fifo_control(reference+i, V2_CMD_BUMP, submitted_words));
    }
    if (v2_force_retry) {
        V2_REQUIRE(v2_unavailable);
        ++replays;
    } else {
        V2_REQUIRE(!v2_unavailable && metal_checked < V2_TIMES);
        cpu_times[metal_checked] = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - middle;
        metal_times[metal_checked] = middle - start + submit_ns;
        ++metal_checked;
    }
    compare_result();
}

static int v2_time_cmp(const void *a, const void *b)
{
    uint64_t left = *(const uint64_t *)a, right = *(const uint64_t *)b;
    return (left > right) - (left < right);
}

V2_API void v2_median(const char *name, unsigned first, unsigned n)
{
    if (!getenv("NP2A_RS_VERIFY_V2_METAL")) return;
    V2_REQUIRE(first < metal_checked && n >= 2 && n <= metal_checked - first && !(n&1));
    qsort(metal_times + first, n, sizeof(uint64_t), v2_time_cmp);
    qsort(cpu_times + first, n, sizeof(uint64_t), v2_time_cmp);
    unsigned mid = first+n/2;
    double m = (metal_times[mid] + metal_times[mid-1]) / 2000.;
    double c = (cpu_times[mid] + cpu_times[mid-1]) / 2000.;
    printf("%s: median core time for %u publications, Metal %.1f us, CPU %.1f us, %.2fx\n", name,n,m,c,c/m);
}

V2_API void v2_verify_batches(unsigned expected, unsigned retries)
{
    if (!getenv("NP2A_RS_VERIFY_V2_METAL")) return;
    printf("Metal: %u batches matched all RGB, Z, padding, texture and device state (%u CPU fallbacks, %u replays)\n",
           metal_checked, metal_declined, replays);
    V2_REQUIRE(!reference && metal_checked == expected && replays == retries);
}
