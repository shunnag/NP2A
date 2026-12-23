/* Trace a real Windows edit control in the temporary RS test build.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
enum {
    SCROLL_WIDTH = 224, SCROLL_HEIGHT = 144, SCROLL_STEPS = 16,
    SCROLL_FRAMES = 12, SCROLL_TRIPS = 3, SCROLL_EVENTS = 2 * SCROLL_STEPS * SCROLL_TRIPS
};
typedef uint8_t ScrollView[SCROLL_HEIGHT][SCROLL_WIDTH][3];

static bool sample_scroll(ScrollView dst, bool first)
{
    np2a_framebuffer fb;
    CHECK(api->get_framebuffer(&fb) == NP2A_OK && fb.format == NP2A_PIXEL_FORMAT_BGRX8888);
    CHECK(fb.width == (npdisp ? 1024 : 800) && fb.height == (npdisp ? 768 : 600));
    if (!first && !fb.dirty) return false;
    // Exclude the caret, the pointer at (300,200), the window title and scrollbar.
    unsigned left = (status[16] & 65535) + 4, top = (status[16] >> 16) + 1;
    CHECK(left + SCROLL_WIDTH <= 280 && top + SCROLL_HEIGHT < (unsigned)fb.height &&
          fb.pixels && fb.bytes_per_row >= (unsigned)fb.width*4);
    for (unsigned y = 0; y < SCROLL_HEIGHT; ++y) {
        const uint8_t *src = (const uint8_t *)fb.pixels + (top + y)*fb.bytes_per_row + 4*left;
        for (unsigned x = 0; x < SCROLL_WIDTH; ++x)
            memcpy(dst[y][x], src + 4*x, 3);
    }
    return true;
}

static void distribution(const char *name, const unsigned *times)
{
    unsigned bins[SCROLL_FRAMES+1] = {0}, p50 = 0, p95 = 0, max = 0;
    for (unsigned i = 0; i < SCROLL_EVENTS; ++i) {
        CHECK(times[i] && times[i] <= SCROLL_FRAMES);
        ++bins[times[i]];
        if (times[i] > max) max = times[i];
    }
    printf("%s frames:", name);
    for (unsigned i = 1, n = 0; i <= SCROLL_FRAMES; ++i) {
        n += bins[i];
        if (bins[i]) printf(" %ux%u", i, bins[i]);
        if (!p50 && n*2 >= SCROLL_EVENTS) p50 = i;
        if (!p95 && n*100 >= SCROLL_EVENTS*95) p95 = i;
    }
    printf(" p50=%u p95=%u max=%u\n", p50, p95, max);
}

/* A wheel gesture can be the event that brings the Mac pointer into
   the guest. Do not pre-warm the new position with a separate move. */
static void check_entry(ScrollView *views, ScrollView screen)
{
    static const unsigned delays[] = {0, 1, 2, 3, 4, 8};
    const unsigned count = sizeof(delays) / sizeof(delays[0]);
    const unsigned width = npdisp ? 1024 : 800, height = npdisp ? 768 : 600;
    CHECK(!status[5] && !total_detents && count <= SCROLL_STEPS);
    for (unsigned i = 0; i < 2*count; ++i) {
        int step = i < count ? -1 : 1;
        unsigned first = i < count ? i+1 : 2*count-1-i;
        unsigned x = i & 1 ? 300 : 340, y = i & 1 ? 200 : 220;
        unsigned delay = delays[i % count], before = seen[4];
        api->mouse_position(false, 0, 0);
        run(16);
        CHECK(!api->mouse_position_used());
        api->mouse_position(true, (x*65536 + width/2)/width, (y*65536 + height/2)/height);
        run(delay);
        api->mouse_wheel(step);
        run(40);
        if (seen[4] != before+1 || status[5] != first*3 ||
            abs((int)(status[10] & 65535) - (int)x) > 1 || abs((int)(status[10] >> 16) - (int)y) > 1)
            fprintf(stderr, "entry %u delay %u: %u messages, first line %u at %u,%u\n",
                    i, delay, seen[4]-before, status[5], status[10] & 65535, status[10] >> 16);
        CHECK(api->mouse_position_used() && seen[4] == before+1 && (int)status[4] == step*120);
        CHECK(seen[10] == seen[4] && abs((int)(status[10] & 65535) - (int)x) <= 1 &&
              abs((int)(status[10] >> 16) - (int)y) <= 1);
        CHECK(total_detents == -(int)first && status[5] == first*3 && !status[6] && !seen[8]);
        CHECK(sample_scroll(screen, true) && !memcmp(screen, views[first], sizeof(ScrollView)));
    }
    printf("Entry: %u gestures, wheel coordinates, first lines and pixels match\n", 2*count);
}

static void check_scroll(void)
{
    static ScrollView views[SCROLL_STEPS+1], samples[SCROLL_FRAMES];
    unsigned message[SCROLL_EVENTS] = {0}, paint[SCROLL_EVENTS] = {0}, ready[SCROLL_EVENTS] = {0};
    CHECK(seen[16] == 1 && seen[6] == 1 && !seen[8]);
    CHECK(sample_scroll(views[0], true));
    unsigned dirty = 0;
    uint64_t start = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID);
    for (unsigned i = 0, line = 0; i < SCROLL_EVENTS; ++i) {
        int down = (i / SCROLL_STEPS) % 2 == 0;
        int step = down ? -1 : 1;
        line = down ? line+1 : line-1;
        CHECK(line <= SCROLL_STEPS);
        api->mouse_wheel(step);
        for (unsigned n = 0; n < SCROLL_FRAMES; ++n) {
            run(1);
            if (seen[4] == i+1 && !message[i]) message[i] = n+1;
            if (seen[6] == i+2 && !paint[i]) paint[i] = n+1;
            // Include repeated frames. A missed dirty notification must
            // not be mistaken for an image already visible on screen.
            if (sample_scroll(samples[n], false)) ++dirty;
            else memcpy(samples[n], n ? samples[n-1] : views[down ? line-1 : line+1], sizeof(ScrollView));
        }
        CHECK(message[i] && paint[i] >= message[i] && seen[4] == i+1 && (int)status[4] == step*120);
        CHECK(seen[10] == i+1 && abs((int)(status[10] & 65535) - 300) <= 1 &&
              abs((int)(status[10] >> 16) - 200) <= 1);
        CHECK(seen[5] == i+2 && seen[6] == i+2 && status[5] == line*3 && !status[6] && !seen[8]);
        if (i < SCROLL_STEPS) {
            // Learn each distinct view on the first downward sweep.
            for (unsigned k = 0; k < line; ++k)
                CHECK(memcmp(views[k], samples[SCROLL_FRAMES-1], sizeof(ScrollView)) != 0);
            memcpy(views[line], samples[SCROLL_FRAMES-1], sizeof(ScrollView));
        }
        // Count from the last image that differs, excluding intermediate
        // partial paints. Each position must settle before the next step.
        unsigned tick = SCROLL_FRAMES;
        while (tick && !memcmp(views[line], samples[tick-1], sizeof(ScrollView))) --tick;
        ready[i] = tick+1;
        CHECK(ready[i] < SCROLL_FRAMES);
    }
    uint64_t elapsed = clock_gettime_nsec_np(CLOCK_PROCESS_CPUTIME_ID) - start;
    FILE *file = fopen("scroll.bgr", "wbx");
    CHECK(file && fwrite(views, 1, sizeof views, file) == sizeof views && fclose(file) == 0);
    printf("Scroll %s: %u wheel messages, top=0, 17 views, %u dirty frames, cpu_ns=%llu\n",
           npdisp ? "NPDISP" : "Xe10", SCROLL_EVENTS, dirty, (unsigned long long)elapsed);
    distribution("WM_MOUSEWHEEL", message);
    distribution("GdiFlush", paint);
    distribution("Final pixels", ready);

    /* Trackpad-style bursts. A delayed consumer may receive several
       detents in one packet. Compare the sum AND the visible endpoints
       before reversing, so opposite losses cannot cancel each other. */
    CHECK(!total_detents);
    unsigned before = seen[4];
    for (unsigned leg = 0; leg < 2 * SCROLL_TRIPS; ++leg) {
        int down = !(leg & 1);
        int expected = down ? SCROLL_STEPS : 0;
        for (unsigned n = 0; n < SCROLL_STEPS; ++n) {
            api->mouse_wheel(down ? -1 : 1);
            run(1);
        }
        run(SCROLL_STEPS * SCROLL_FRAMES);
        if (total_detents != -expected || status[5] != (unsigned)expected*3)
            fprintf(stderr, "burst %u: cumulative %d detents, %u messages, first line %u\n",
                    leg + 1, total_detents, seen[4]-before, status[5]);
        CHECK(total_detents == -expected && seen[5] == seen[4]+1 && seen[6] == seen[5]);
        CHECK(status[5] == (unsigned)expected*3 && !status[6] && !seen[8]);
        CHECK(sample_scroll(samples[0], true) && !memcmp(samples[0], views[expected], sizeof(ScrollView)));
    }
    printf("Burst: %u detents in %u messages, all six endpoints match\n", SCROLL_EVENTS, seen[4]-before);
    check_entry(views, samples[0]);
}
