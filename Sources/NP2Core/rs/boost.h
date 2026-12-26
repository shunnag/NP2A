// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Optional, host-paced throughput for certified RAM/register-only code.
// Unit outside a translated run is ALWAYS one original board clock.
#ifndef NP2A_RS_BOOST_H
#define NP2A_RS_BOOST_H
#include <stdint.h>
#include <stdbool.h>

enum { RS_BOOST_SHIFT = 10, RS_BOOST_CPUS = 8, RS_BOOST_CHECK = 131072,
       RS_BOOST_UNIT = 1 << 16, RS_BOOST_MIN = RS_BOOST_UNIT >> RS_BOOST_SHIFT };
typedef struct {
    unsigned shift, target, high;
    uint32_t cost, next_cost;
    uint32_t fraction[RS_BOOST_CPUS];
    uint64_t started, allowance, last_period, next_check;
    uint64_t saved, frames, limited, eligible;
    bool active, late, sliced;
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
bool rs_boost_busy(uint32_t clock_hz, uint64_t duration);

// Round only for reporting. A zero cost denotes no active target.
static inline unsigned rs_boost_ratio(uint32_t cost)
{
    return cost ? (RS_BOOST_UNIT + cost / 2) / cost : 0;
}

// The optional idle-slice policy proves the tick cost of a paged
// kernel loop. Do not change that cost while executing the same code
// outside the proof. Keep real mode and flat, unpaged workloads fast.
static inline bool rs_boost_scalable(bool paged, bool application)
{
    return !rs_boost.sliced || !paged || application;
}

static inline void rs_boost_check(void)
{
    if (rs_boost.saved >= rs_boost.next_check) rs_boost_limit(rs_boost_time());
}

// Limit an individual run before scaling so an expensive loop cannot
// borrow an entire frame at the previous frame's throughput. Call with
// a positive budget. SMP caps its whole transaction before issuing jobs.
static inline uint64_t rs_boost_work(unsigned id, int32_t ticks)
{
    // Smallest positive amount of work that reaches this deadline.
    // At most one tick can be charged per unit of translated work.
    uint64_t limit = (uint64_t)ticks * RS_BOOST_UNIT - rs_boost.fraction[id];
    return (limit + rs_boost.cost - 1) / rs_boost.cost;
}

static inline int32_t rs_boost_budget(unsigned id, int32_t ticks)
{
    uint64_t work = rs_boost_work(id, ticks);
    return work < RS_BOOST_CHECK ? (int32_t)work : RS_BOOST_CHECK;
}

static inline uint64_t rs_boost_cycles(unsigned id, uint32_t work)
{
    return (uint64_t)work * rs_boost.cost + rs_boost.fraction[id];
}

static inline int32_t rs_boost_ticks(unsigned id, uint32_t work)
{
    return (int32_t)(rs_boost_cycles(id, work) / RS_BOOST_UNIT);
}

// No speculative job can affect a live phase. A worker group shares
// one immutable ratio through the last commit.
static inline int32_t rs_boost_debit(unsigned id, uint32_t work)
{
    uint64_t units = rs_boost_cycles(id, work);
    int32_t ticks = (int32_t)(units / RS_BOOST_UNIT);
    rs_boost.fraction[id] = units % RS_BOOST_UNIT;
    rs_boost.saved += work - ticks;
    return ticks;
}
#endif
