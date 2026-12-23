// Inserted only in the temporary DOS test build. No guest code changes.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <time.h>

#define AT_PROFILE 1
static uint64_t at_draw_ns, at_commands, at_rejected;
static unsigned at_queue_peak, at_queued_swaps, at_missed_swaps;

static bool v2_draw(V2Card *c, bool triangle, uint32_t cmd)
{
    uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    bool ok = at_original_draw(c, triangle, cmd);
    at_draw_ns += clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - start;
    ++at_commands;
    at_rejected += !ok;
    return ok;
}

static void at_posted(const V2Card *c, unsigned off, bool accepted)
{
    if (c->host.used > at_queue_peak) at_queue_peak = c->host.used;
    unsigned n = c->pending + c->host.swaps;
    if (n > at_queued_swaps) at_queued_swaps = n;
    if (!accepted && off < 0x100000 && (off & 1023) == V2_SWAP) ++at_missed_swaps;
}
