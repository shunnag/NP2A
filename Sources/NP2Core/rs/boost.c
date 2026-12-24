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

// A period measured while pacing was enabled cannot predict capacity
// after an unpaced run. Keep completed statistics visible across it.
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
    rs_boost.shift = rs_boost.target;
    memset(rs_boost.fraction, 0, sizeof(rs_boost.fraction));
    rs_boost.next_check = rs_boost.saved + RS_BOOST_CHECK;
    rs_boost.allowance = rs_boost.last_period * 3 / 4;
    if (rs_boost.shift > rs_boost.high) rs_boost.high = rs_boost.shift;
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

void rs_boost_finish(uint64_t now, uint64_t emulated, bool busy)
{
    if (!rs_boost.active) return;
    rs_boost.shift = 0; // Single stepping between frames is never boosted.
    rs_boost.frames++;
    if (emulated < 2000000 || emulated > 50000000) {
        rs_boost.target = rs_boost.streak = 0;
        return;
    }
    rs_boost.last_period = emulated;
    uint64_t took = now - rs_boost.started;
    if (rs_boost.late || took * 4 >= emulated * 3) {
        unsigned drop = took > emulated ? 2 : 1;
        rs_boost.target = rs_boost.target > drop ? rs_boost.target - drop : 0;
        rs_boost.streak = 0;
    } else if (!busy) {
        // Avoid ramping up while every CPU is halted.
        if (rs_boost.target) --rs_boost.target;
        rs_boost.streak = 0;
    } else if (took * 3 < emulated && rs_boost.target < RS_BOOST_SHIFT) {
        if (++rs_boost.streak >= 2) {
            ++rs_boost.target;
            rs_boost.streak = 0;
        }
    } else rs_boost.streak = 0;
}
