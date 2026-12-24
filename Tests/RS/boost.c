// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "boost.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void advance(uint64_t cost, bool busy)
{
    rs_boost_begin(1000);
    rs_boost_finish(1000 + cost, 16000000, busy);
    assert(!rs_boost.shift);
}

int main(void)
{
    for (unsigned shift = 0; shift <= RS_BOOST_SHIFT; ++shift) {
        rs_boost_reset();
        rs_boost.target = shift;
        rs_boost_begin(1);
        uint64_t progress[RS_BOOST_CPUS] = {0}, clock[RS_BOOST_CPUS] = {0};
        const unsigned scale = 1u << shift;
        for (unsigned i = 1; i <= 100000; i++) {
            unsigned id = i % RS_BOOST_CPUS;
            int32_t room = (i * 6733u) % 20001 + 1;
            int32_t want = rs_boost_budget(id, room);
            assert(want > 0 && want <= RS_BOOST_CHECK);
            assert(rs_boost_ticks(id, want) <= room);
            if (want < RS_BOOST_CHECK) assert(rs_boost_ticks(id, want) == room);
            assert(rs_boost_budget(id, INT32_MAX) == RS_BOOST_CHECK);
            // Include a short exit, an overrun and a complete run. A
            // preflight for a discarded SMP group has no side effects.
            int32_t work = i % 3 == 0 ? want : i % 3 == 1 ? want / 10 : want + 7;
            RSBoost snapshot = rs_boost;
            int32_t paid = rs_boost_ticks(id, work);
            assert(memcmp(&snapshot, &rs_boost, sizeof(snapshot)) == 0);
            assert(paid == rs_boost_debit(id, work));
            progress[id] += work;
            clock[id] += paid;
            assert(progress[id] / scale == clock[id]);
            assert(progress[id] % scale == rs_boost.fraction[id]);
        }
    }

    rs_boost_reset();
    for (unsigned i = 0; i < 40; ++i) advance(10, true);
    assert(rs_boost.target == RS_BOOST_SHIFT);
    rs_boost_begin(5);
    rs_boost_limit(12000004);
    assert(rs_boost.shift && !rs_boost.late);
    rs_boost_limit(12000005);
    assert(!rs_boost.shift && rs_boost.late && rs_boost.limited == 1);
    rs_boost_finish(17000000, 16000000, true);
    assert(rs_boost.target == RS_BOOST_SHIFT - 2);
    for (unsigned i = 0; i < 12; ++i) advance(1, false);
    assert(rs_boost.target == 0);
    for (unsigned i = 0; i < 16; ++i) advance(40000000, true);
    assert(rs_boost.target == 0);
    advance(1, true);
    advance(1, true);
    assert(rs_boost.target == 1);
    rs_boost_begin(20);
    rs_boost_finish(42, 0, true);
    assert(!rs_boost.target);
    rs_boost_begin(70);
    rs_boost.saved = 12345;
    uint64_t frames = rs_boost.frames, limited = rs_boost.limited;
    unsigned high = rs_boost.high;
    rs_boost_suspend();
    assert(!rs_boost.active && !rs_boost.target && !rs_boost.shift);
    assert(!rs_boost.last_period && rs_boost.saved == 12345);
    assert(rs_boost.frames == frames && rs_boost.limited == limited && rs_boost.high == high);
    rs_boost_begin(80);
    assert(!rs_boost.shift && rs_boost.active);
    puts("RS turbo: 1100000 clock conversions, 8 independent phases, overload and idle controls OK");
}
