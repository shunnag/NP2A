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

static BOOL check_fifo(unsigned vertices, BOOL drain)
{
    step = "Memory FIFO";
    unsigned words = vertices * 8;
    grCheckForRoom(-1);
    grCheckForRoom(drain ? 0x7fffffff : 32);
#ifdef RS_GLIDE3
    int size[3] = {-1, -1, -1};
    if (!grGetProcAddress("grCheckForRoom") || grGet(3, 4, size) || grGet(3, 12, size) ||
        size[0] != -1 || size[1] != -1 || size[2] != -1 || grGet(3, 8, size) != 8) return FALSE;
    actual = size[1];
    wanted = words;
    if (actual != wanted || (unsigned)size[0] != 256 * words + words / 256 || size[2] != -1)
        return FALSE;
    return grGet(3, 8, size) == 8 && !size[0] && !size[1] && size[2] == -1;
#else
    unsigned status = grSstStatus();
    actual = (status >> 12) & 65535;
    wanted = 65535 - words;
    if (actual != wanted || (status & 63) != 63 || (words && !(status & 512))) return FALSE;
    return ((grSstStatus() >> 12) & 65535) == 65535;
#endif
}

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
#ifdef RS_GLIDE3
    if (mode && history_test && rgba_test) {
        // Rotate through all three pages at 800 and through a pair
        // at 1024. The initial zero history was checked above.
        step = "RGBA swap history";
        for (unsigned n = 1; n <= 3; ++n) {
            grBufferClear(0x123456 * n, 0x77, 0);
            grBufferSwap(n);
            if (!wait_swap(0) || !sample_history(past, n)) return FALSE;
        }
    }
#endif
    if (mode) return TRUE;

    // Anchor each group at a known blank. An immediate group followed
    // by a default group also catches stale per-context overrides.
    static const unsigned intervals[] = {1, 2, 3, 4, 0, 1};
    unsigned page = 0;
    grBufferSwap(-1);
    grBufferSwap(256);
    for (unsigned k = 0; k < sizeof intervals / sizeof *intervals; ++k) {
#ifdef RS_GLIDE3
        // Exercise both the imported symbol and bare-name lookup.
        if (k & 1) grSetNumPendingBuffers(2);
        else {
            typedef void (WINAPI *SetLimit)(int);
            SetLimit limit = (SetLimit)grGetProcAddress("grSetNumPendingBuffers");
            if (!limit) return FALSE;
            limit(0);
        }
#endif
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
#ifdef RS_GLIDE3
    if (history_test) {
        // Submit again without a draw, status read or finish in between.
        // Both flips should appear in order in the completed history.
        step = "Back-to-back swaps";
        int recent[8] = {0};
        grSetNumPendingBuffers(0);
        grBufferSwap(1);
        grBufferSwap(2);
        if (!wait_swap(page) || grGet(0x22, 32, recent) != 32 ||
            recent[0] < 2 || recent[0] > 15 || recent[1] < 1 || recent[1] > 15) return FALSE;
        for (unsigned j = 2; j < 8; ++j) if (recent[j] != past[j-2]) return FALSE;
    }
    grSetNumPendingBuffers(1);
#endif
    return TRUE;
}
