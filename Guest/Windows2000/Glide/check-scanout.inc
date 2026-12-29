/* Observe the CRT counters and time real page switches through the
 * decorated Win32 exports. Copyright (c) 2026 shunnag. MIT licence. */
#ifndef RS_GLIDE3
API(unsigned, grSstStatus, void);
API(unsigned, grSstVideoLine, void);
API(BOOL, grSstVRetraceOn, void);
API(BOOL, grSstIsBusy, void);
API(unsigned, grBufferNumPending, void);
API(void, grSstIdle, void);
#endif

static BOOL wait_swap(unsigned page)
{
#ifdef RS_GLIDE3
    (void)page;
    int pending = -1, busy = -1;
    if (grGet(0x14, 4, &pending) != 4 || (unsigned)pending > 1 ||
        grGet(0x08, 4, &busy) != 4 || (unsigned)busy > 1) return FALSE;
    grFinish();
    return grGet(0x14, 4, &pending) == 4 && !pending && grGet(0x08, 4, &busy) == 4 && !busy;
#else
    if (grBufferNumPending() > 1) return FALSE;
    grSstIdle();
    unsigned status = grSstStatus();
    return (status & 63) && !(status & 0x70000380) && ((status >> 10) & 3) == page &&
           !grSstIsBusy() && !grBufferNumPending();
#endif
}

#ifdef RS_GLIDE3
// Check at completion. Merely reading the counters must not advance
// the history, nor should a delay between two reads create a swap.
static BOOL sample_history(int *previous, unsigned interval)
{
    if (!history_test) return TRUE;
    int recent[9] = {0};
    recent[8] = -1;
    if (grGet(0x22, 32, recent) != 32 || recent[8] != -1) return FALSE;
    if ((unsigned)recent[0] > 15 || (unsigned)recent[0] < interval) return FALSE;
    for (unsigned j = 1; j < 8; ++j) if (recent[j] != previous[j-1]) return FALSE;
    for (unsigned j = 0; j < 8; ++j) previous[j] = recent[j];
    return TRUE;
}
#endif

static BOOL check_scanout(unsigned mode)
{
    static const unsigned lines[] = {525, 628, 806};
    step = "Video position";
    unsigned height = width * 3 / 4, seen = 0;
#ifdef RS_GLIDE3
    static const unsigned clocks[] = {800, 1056, 1344};
    int xy[2] = {-1, -1}, past[8] = {0};
    if (history_test) {
        step = "Swap history";
        int size = -1;
        if (grGet(0x12, 8, past) || grGet(0x22, 28, past) ||
            grGet(0x12, 4, &size) != 4 || size != 8 ||
            grGet(0x22, 32, past) != 32) return FALSE;
        for (unsigned j = 0; j < 8; ++j) if (past[j]) return FALSE;
        step = "Video position";
    }
    if (grGet(0x25, 4, xy) || grGet(0x14, 8, xy) || grGet(0x08, 8, xy) ||
        xy[0] != -1 || xy[1] != -1) return FALSE;
#endif
    DWORD start = GetTickCount();
    do {
#ifdef RS_GLIDE3
        if (grGet(0x25, 8, xy) != 8 || (unsigned)xy[1] >= clocks[mode]) return FALSE;
        unsigned y = (unsigned)xy[0];
        seen |= (unsigned)xy[1] < width ? 4 : 8;
#else
        unsigned y = grSstVideoLine();
        seen |= grSstVRetraceOn() ? 4 : 8;
        seen |= (grSstStatus() & 64) ? 16 : 32;
#endif
        if (y >= lines[mode]) return FALSE;
        seen |= y < height ? 1 : 2;
#ifdef RS_GLIDE3
        wanted = 15;
#else
        wanted = 63;
#endif
        if (seen == wanted) break;
    } while (GetTickCount() - start < 250);
    actual = seen;
    if (seen != wanted) return FALSE;
    if (mode) return TRUE;

    // Anchor each group at a known blank. An immediate group followed
    // by a default group also catches stale per-context overrides.
    static const unsigned intervals[] = {1, 2, 3, 4, 0, 1};
    unsigned page = 0;
    grBufferSwap(-1);
    grBufferSwap(256);
    for (unsigned k = 0; k < sizeof intervals / sizeof *intervals; ++k) {
        step = "Swap status";
        grBufferClear(0, 0, 65535);
        grBufferSwap(1);
        if (!wait_swap(page ^= 1)) return FALSE;
#ifdef RS_GLIDE3
        step = "Swap history anchor";
        if (!sample_history(past, 0)) return FALSE;
#endif
        start = GetTickCount();
        unsigned n = intervals[k];
        for (unsigned i = 0; i < 12; ++i) {
            grBufferClear(i & 1 ? 0xff0000 : 0x00ff00, 0, 65535);
            grBufferSwap(n);
            if (!wait_swap(page ^= 1)) return FALSE;
#ifdef RS_GLIDE3
            step = "Swap history sequence";
            if (!sample_history(past, n)) return FALSE;
#endif
        }
        // 12 * 1000 / 60 ms per interval. Allow for coarse NT ticks,
        // scheduler latency and the cost of the immediate clears.
        step = "Swap interval (ms)";
        failed_x = k;
        failed_y = n;
        actual = GetTickCount() - start;
        wanted = 200 * n;
        if (actual + 40 < wanted || actual > wanted + 140) return FALSE;
    }
    return TRUE;
}
