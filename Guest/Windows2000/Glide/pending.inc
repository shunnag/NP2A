// The RS flip queue holds at most one pending presentation. H5 checks
// the previous queue depth before issuing a swap. A positive limit
// never needs a wait here. The setting outlives a rendering context.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
static int wait_previous_swap;

void WINAPI grSetNumPendingBuffers(int limit)
{
    if (limit >= 0) wait_previous_swap = !limit;
}

static int previous_swap_ready(void)
{
    if (!wait_previous_swap || !grBufferNumPending()) return 1;
    // The queued path waits for a single retrace. Avoid spinning on
    // stale status or blocking forever after a lost display or clock.
    DWORD start = GetTickCount();
    for (unsigned i = 0; i < 64 && GetTickCount() - start < 250; ++i) {
        Sleep(1);
        if (!grBufferNumPending()) return 1;
    }
    return 0;
}
