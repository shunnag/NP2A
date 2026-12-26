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
    enum { COUNT = 200 };
    for (uint32_t cost = RS_BOOST_MIN; cost <= RS_BOOST_UNIT; ++cost) {
        rs_boost_reset();
        unsigned shift = 0;
        while ((cost << shift) < RS_BOOST_UNIT) ++shift;
        rs_boost.target = shift;
        rs_boost.next_cost = cost;
        rs_boost_begin(1);
        uint64_t progress[RS_BOOST_CPUS] = {0}, clock[RS_BOOST_CPUS] = {0};
        for (unsigned i = 1; i <= COUNT; ++i) {
            unsigned id = i % RS_BOOST_CPUS;
            int32_t room = (i * 6733u + cost * 137u) % 20001 + 1;
            if (i < 17) room = 1;
            int32_t want = rs_boost_budget(id, room);
            assert(want > 0 && want <= RS_BOOST_CHECK);
            assert(rs_boost_ticks(id, want - 1) < room);
            assert(rs_boost_ticks(id, want) <= room);
            if (want < RS_BOOST_CHECK) assert(rs_boost_ticks(id, want) == room);
            assert(rs_boost_budget(id, INT32_MAX) == RS_BOOST_CHECK);
            // The SMP job cap also bounds every rounded-up work request.
            int32_t window = (4096 << RS_BOOST_SHIFT) >> shift;
            assert(rs_boost_work(id, window) <= (4096u << RS_BOOST_SHIFT));
            int32_t work = i % 3 == 0 ? want : i % 3 == 1 ? want / 10 : want + 7;
            RSBoost snapshot = rs_boost;
            int32_t paid = rs_boost_ticks(id, work);
            assert(memcmp(&snapshot, &rs_boost, sizeof(snapshot)) == 0);
            assert(paid == rs_boost_debit(id, work));
            progress[id] += (uint64_t)work * cost;
            clock[id] += paid;
            assert(progress[id] / RS_BOOST_UNIT == clock[id]);
            assert(progress[id] % RS_BOOST_UNIT == rs_boost.fraction[id]);
        }
    }

    rs_boost_reset();
    for (unsigned i = 0; i < 40; ++i) advance(10, true);
    assert(rs_boost.target == RS_BOOST_SHIFT && rs_boost.next_cost == RS_BOOST_MIN);
    rs_boost_begin(5);
    rs_boost_limit(15500004);
    assert(rs_boost.shift && !rs_boost.late);
    rs_boost_limit(15500005);
    assert(!rs_boost.shift && rs_boost.late && rs_boost.limited == 1);
    rs_boost_finish(17000000, 16000000, true);
    assert(rs_boost.next_cost > RS_BOOST_MIN);
    for (unsigned i = 0; i < 12; ++i) advance(1, false);
    assert(rs_boost.target == 0 && rs_boost.next_cost == RS_BOOST_UNIT);
    for (unsigned i = 0; i < 16; ++i) advance(40000000, true);
    assert(rs_boost.target == 0);
    for (unsigned i = 0; i < 30; ++i)
        advance(11000000ull * RS_BOOST_UNIT / rs_boost.next_cost, true);
    assert(rs_boost.target == 1);
    assert(rs_boost.next_cost > RS_BOOST_UNIT * 3 / 4 && rs_boost.next_cost < RS_BOOST_UNIT * 5 / 6);
    rs_boost_begin(20);
    rs_boost_finish(42, 0, true);
    assert(!rs_boost.target && rs_boost.next_cost == RS_BOOST_UNIT);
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
    assert(!rs_boost.eligible && !rs_boost_busy(250000000, 16000000));
    rs_boost.eligible = 62499;
    assert(!rs_boost_busy(250000000, 16000000));
    ++rs_boost.eligible;
    assert(rs_boost_busy(250000000, 16000000));
    assert(!rs_boost_busy(250000001, 16000000));
    assert(!rs_boost_busy(UINT32_MAX, UINT64_MAX));
    assert(!rs_boost_busy(0, 16000000));
    rs_boost_begin(90);
    assert(!rs_boost.eligible);
    assert(rs_boost_scalable(true, false));
    rs_boost.sliced = true;
    assert(!rs_boost_scalable(true, false));
    assert(rs_boost_scalable(true, true) && rs_boost_scalable(false, false));
    rs_boost_suspend();
    assert(!rs_boost.sliced);
    rs_boost_reset();
    assert(!rs_boost_ratio(0));
    rs_boost_begin(10);
    assert(rs_boost.high == 1);
    rs_boost.next_cost = 22000;
    rs_boost.target = 2;
    rs_boost_begin(20);
    assert(rs_boost.high == 3);
    assert(rs_boost_ratio(RS_BOOST_MIN) == (1u << RS_BOOST_SHIFT));
    puts("RS turbo: all 65473 fractional costs, 8 independent phases, overload and idle controls OK");
}
