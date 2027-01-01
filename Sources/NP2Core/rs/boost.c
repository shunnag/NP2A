// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "boost.h"
#include <string.h>
#include <time.h>

RSBoost rs_boost;

uint64_t rs_boost_time(void)
{
#if defined(__APPLE__)
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
#endif
}

void rs_boost_reset(void)
{
    rs_boost = (RSBoost){0};
}

void rs_boost_suspend(void)
{
    rs_boost = (RSBoost){.high = rs_boost.high, .saved = rs_boost.saved,
                         .frames = rs_boost.frames, .limited = rs_boost.limited};
}

void rs_boost_begin(uint64_t now)
{
    rs_boost.active = true;
    rs_boost.late = false;
    rs_boost.started = now;
    rs_boost.eligible = 0;
    rs_boost.shift = rs_boost.target;
    rs_boost.cost = rs_boost.next_cost ? rs_boost.next_cost : RS_BOOST_UNIT;
    memset(rs_boost.fraction, 0, sizeof(rs_boost.fraction));
    rs_boost.next_check = rs_boost.saved + RS_BOOST_CHECK;
    rs_boost.allowance = rs_boost.last_period * 31 / 32;
    unsigned ratio = rs_boost_ratio(rs_boost.cost);
    if (ratio > rs_boost.high) rs_boost.high = ratio;
}

void rs_boost_limit(uint64_t now)
{
    if (now - rs_boost.started >= rs_boost.allowance) {
        // Fall back for the rest of this frame, never drop work or
        // shorten a PC-98 timer to compensate for a missed deadline.
        rs_boost.shift = 0;
        rs_boost.late = true;
        rs_boost.limited++;
    }
    rs_boost.next_check = rs_boost.saved + RS_BOOST_CHECK;
}

// When coalescing idle loops a kernel can retire many instructions
// while there is no application to accelerate. Require some actual
// scalable work (1/64 of one CPU's unboosted frame), across all CPUs.
bool rs_boost_busy(uint32_t clock_hz, uint64_t duration)
{
    if (!clock_hz || duration < 2000000 || duration > 50000000) return false;
    return rs_boost.eligible >= (clock_hz * duration + 63999999999ull) / 64000000000ull;
}

void rs_boost_finish(uint64_t now, uint64_t emulated, bool busy)
{
    if (!rs_boost.active) return;
    rs_boost.shift = 0; // Single stepping between frames is never boosted.
    rs_boost.frames++;
    if (emulated < 2000000 || emulated > 50000000) {
        rs_boost.target = 0;
        rs_boost.next_cost = RS_BOOST_UNIT;
        return;
    }
    rs_boost.last_period = emulated;
    uint64_t took = now - rs_boost.started;
    // Keep headroom for the frontend. Filter small fluctuations and
    // ramp up more slowly than we retreat. A stalled device or a long
    // pause can only lower the next issue rate, never run a timer early.
    uint32_t cost = rs_boost.cost;
    uint64_t goal = emulated * 7 / 8;
    if (!busy || took >= emulated * 2) cost *= 2;
    else if (rs_boost.late || took >= emulated * 15 / 16) {
        uint64_t estimate = (cost * took + goal - 1) / goal;
        cost = estimate > cost + cost / 16 ? (uint32_t)estimate : cost + cost / 16;
    } else if (took < emulated * 27 / 32) {
        cost = (uint32_t)((cost + cost * took / goal) / 2);
    }
    if (cost > RS_BOOST_UNIT) cost = RS_BOOST_UNIT;
    if (cost < RS_BOOST_MIN) cost = RS_BOOST_MIN;
    rs_boost.next_cost = cost;
    // Round up for the existing SMP job cap, never for billing.
    unsigned shift = 0;
    while ((cost << shift) < RS_BOOST_UNIT) ++shift;
    rs_boost.target = shift;
}
