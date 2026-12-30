// Test the Glide 3 pre-swap limit with a simulated retrace and NT ticks.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <assert.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>

#define WINAPI
typedef uint32_t DWORD;
static DWORD ticks, quantum;
static unsigned polls, sleeps, before_ready;

static DWORD GetTickCount(void) { return ticks; }
static void Sleep(DWORD ms)
{
    assert(ms == 1);
    ++sleeps;
    ticks += quantum;
}

static unsigned grBufferNumPending(void) { return polls++ < before_ready; }
#include "pending.inc"

int main(void)
{
    before_ready = UINT_MAX;
    assert(previous_swap_ready() && !polls);
    grSetNumPendingBuffers(0);
    before_ready = 0;
    assert(previous_swap_ready() && polls == 1 && !sleeps);
    grSetNumPendingBuffers(-1);
    polls = 0;
    before_ready = 3;
    quantum = 16;
    ticks = UINT32_MAX - 5;
    assert(previous_swap_ready() && polls == 4 && sleeps == 3 && ticks == 42);
    before_ready = UINT_MAX;
    sleeps = 0;
    assert(!previous_swap_ready() && sleeps == 16);
    quantum = sleeps = 0;
    assert(!previous_swap_ready() && sleeps == 64);
    polls = 0;
    grSetNumPendingBuffers(1);
    assert(previous_swap_ready() && !polls);
    grSetNumPendingBuffers(INT_MAX);
    assert(previous_swap_ready() && !polls);
    puts("Glide 3 swap limit: prior flip, tick rollover, stalled and stopped clocks OK");
    return 0;
}
