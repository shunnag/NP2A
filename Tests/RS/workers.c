// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "workers.h"
#include <stdint.h>
#include <stdio.h>
#include <stdatomic.h>
#include <sched.h>
#include <assert.h>
#include <time.h>

typedef struct {
    uint32_t start, count;
    struct {
        _Atomic unsigned calls;
        uint32_t value, rounds;
    } data[8];
} Work;

static uint32_t answer(uint32_t a, unsigned rounds)
{
    for (unsigned i = 0; i < rounds; ++i) {
        a ^= a >> 16;
        a *= 0xbad9821;
    }
    return a;
}

static void run(void *ctx, size_t i)
{
    Work *w = ctx;
    assert(i < w->count);
    assert(atomic_fetch_add(&w->data[i].calls, 1) == 0);
    if (!((w->start + i) & 127)) sched_yield();
    w->data[i].value = answer(w->data[i].value, w->data[i].rounds);
}

int main(void)
{
    assert(!rs_workers(0, NULL, run));
    assert(!rs_workers(1, NULL, run));
    assert(!rs_workers(9, NULL, run));
    assert(!rs_workers_ready(0) && !rs_workers_ready(1) && !rs_workers_ready(9));
    unsigned total = 0;
    rs_workers_stop();
    assert(!rs_workers_ready(2));
    for (uint32_t b = 0; b < 100000; ++b) {
        unsigned n = 2 + (b * 0x1234567u) % 7;
        Work w = {.start = b, .count = n};
        for (unsigned j = 0; j < n; ++j) {
            w.data[j].value = b ^ j;
            w.data[j].rounds = (b * 37 + j * 1337) % (!(b & 255) ? 20000 : 200);
        }
        assert(rs_workers(n, &w, run));
        for (unsigned i = 0; i < n; ++i) {
            assert(atomic_load(&w.data[i].calls) == 1);
            assert(w.data[i].value == answer(b ^ i, w.data[i].rounds));
        }
        total += n;
        (void)rs_workers_ready(n);
        if (!(b % 4093)) {
            rs_workers_stop();
            assert(!rs_workers_ready(n));
        }
        if (!(b % 127)) nanosleep(&(struct timespec){.tv_nsec=50000}, NULL);
    }
    rs_workers_stop();
    rs_workers_stop();
    printf("100000 batches, %u jobs executed exactly once\n", total);
    return 0;
}
