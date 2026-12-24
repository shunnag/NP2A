// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Optional, host-paced throughput for certified RAM/register-only code.
// Unit outside a translated run is ALWAYS one original board clock.
#ifndef NP2A_RS_BOOST_H
#define NP2A_RS_BOOST_H
#include <stdint.h>
#include <stdbool.h>

enum { RS_BOOST_SHIFT = 10, RS_BOOST_CPUS = 8, RS_BOOST_CHECK = 131072 };
typedef struct {
    unsigned shift, target, high, streak;
    uint32_t fraction[RS_BOOST_CPUS];
    uint64_t started, allowance, last_period, next_check;
    uint64_t saved, frames, limited;
    bool active, late;
} RSBoost;

extern RSBoost rs_boost;
// Calls and counters are confined to the machine thread. Sample time
// at frame edges and infrequently after *committing* translated work.
uint64_t rs_boost_time(void);
void rs_boost_reset(void);
void rs_boost_suspend(void);
void rs_boost_begin(uint64_t now);
void rs_boost_finish(uint64_t now, uint64_t emulated, bool busy);
void rs_boost_limit(uint64_t now);

static inline void rs_boost_check(void)
{
    if (rs_boost.saved >= rs_boost.next_check) rs_boost_limit(rs_boost_time());
}

// Limit an individual run before scaling so an expensive loop cannot
// borrow an entire frame at the previous frame's throughput. Call with
// a positive budget. SMP caps its whole transaction before issuing jobs.
static inline int32_t rs_boost_budget(unsigned id, int32_t ticks)
{
    uint64_t work = ((uint64_t)ticks << rs_boost.shift) - rs_boost.fraction[id];
    return work < RS_BOOST_CHECK ? (int32_t)work : RS_BOOST_CHECK;
}

static inline int32_t rs_boost_ticks(unsigned id, uint32_t work)
{
    return (int32_t)((work + rs_boost.fraction[id]) >> rs_boost.shift);
}

// Discarded transactions must not call this. Keep the fractional tick
// on the originating CPU until the end of the frame.
static inline int32_t rs_boost_debit(unsigned id, uint32_t work)
{
    int32_t ticks = rs_boost_ticks(id, work);
    rs_boost.fraction[id] = (rs_boost.fraction[id] + work) & ((1u << rs_boost.shift) - 1);
    rs_boost.saved += work - ticks;
    return ticks;
}
#endif
