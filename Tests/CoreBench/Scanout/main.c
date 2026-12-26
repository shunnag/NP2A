/*
 * Link the unchanged build 16 scanout next to the candidate. Only the
 * destination surface is mocked. Each implementation owns its persistent
 * screen, packed shadow, palette and two-plane cursor snapshot.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include <pccore.h>
#include <scrnmng.h>
#include <wab/wab.h>
#include <wab/cirrus_vga_extern.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

extern void old_scanout(const CIRRUS_SCANOUT *);
extern void old_invalidate(void);
NP2WAB np2wab;
NP2WABWND np2wabwnd;

enum { pixels = 1024 * 768, size = CIRRUS_VRAM_SIZE_1MB };
typedef struct {
    UINT32 output[pixels], shadow[pixels];
    int dirty;
} Screen;
static Screen screen[2], *active;
static SCRNSURF surface;
static UINT8 vram[size], palette[768], hidden[48], arrow[512];
static void (*const scan[2])(const CIRRUS_SCANOUT *) = {old_scanout, cirrus_scanout};
static void (*const reset[2])(void) = {old_invalidate, np2a_cirrus_invalidate};

void np2wab_setScreenSizeMT(int w, int h)
{
    np2wab.wndWidth = w;
    np2wab.wndHeight = h;
}

void scrnmng_setsize(int x, int y, int w, int h)
{
    assert(!x && !y && w * h <= pixels);
    surface = (SCRNSURF){(UINT8 *)active->output, 4, w * 4, w, h, 32, 0};
}

const SCRNSURF *scrnmng_surflock(void) { return &surface; }
void scrnmng_surfunlock(const SCRNSURF *s) { assert(s == &surface); active->dirty++; }

static void select_screen(int which)
{
    active = &screen[which];
    np2wabwnd.pBuffer = active->shadow;
}

static UINT32 step(UINT32 *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return *seed >> 8;
}

static CIRRUS_SCANOUT configure(int w, int h, int depth, int padding, UINT32 start)
{
    return (CIRRUS_SCANOUT){.width = w, .height = h, .depth = depth,
        .pitch = w * ((depth + 7) / 8) + padding, .start = start, .size = size,
        .vram = vram, .palette = palette, .cursor_limit = size, .cursor_palette = hidden};
}

static int verify(void)
{
    const int depths[] = {8, 15, 16, 24, 32};
    const int widths[] = {1, 15, 17, 32, 63, 64, 65, 173, 800, 1024};
    UINT32 seed = 17;
    int count = 0;
    for (unsigned d = 0; d < 5; d++) for (int layout = 0; layout < 4; layout++) {
        for (unsigned i = 0; i < sizeof(widths) / sizeof(widths[0]); ++i) {
            int w = widths[i], h = (w < 200 ? 89 : w == 800 ? 600 : 768);
            CIRRUS_SCANOUT f = configure(w, h, depths[d], layout == 1 ? 7 : layout == 3 ? -1 : 0,
                                         layout < 2 ? 0 : size - 1);
            if (f.pitch <= 0) f.pitch = 1;
            reset[0]();
            reset[1]();
            for (int n = 0; n < 80; ++n) {
                if (n % 8 == 0) {
                    f.cursor_size = n % 32 < 16 ? 32 : 64;
                    f.cursor_bank = step(&seed) % 64;
                    f.arrow = n % 32 == 8 ? arrow : NULL;
                    if (n % 32 == 24) f.cursor_size = 0;
                }
                if (n % 4 != 3) {
                    f.cursor_x = (int)(step(&seed) % (w + 82)) - 70;
                    f.cursor_y = (int)(step(&seed) % (h + 82)) - 70;
                }
                if (n % 4 == 1) {
                    hidden[0] ^= 21;
                    vram[size - 16384 + f.cursor_bank * 256] ^= 255;
                }
                if (n % 4 == 2) {
                    UINT32 y = step(&seed) % h;
                    vram[(f.start + y * f.pitch + step(&seed) % (w * ((depths[d] + 7) / 8))) % size] ^= 53;
                }
                if (n % 19 == 4) f.start += 17;
                if (n % 23 == 5) palette[4] ^= 31;
                if (n == 42) { reset[0](); reset[1](); }
                for (int which = 0; which < 2; ++which) {
                    select_screen(which);
                    active->dirty = 0;
                    scan[which](&f);
                }
                size_t length = (size_t)w * h;
                if (screen[0].dirty != screen[1].dirty ||
                    memcmp(screen[0].output, screen[1].output, length * 4) ||
                    memcmp(screen[0].shadow, screen[1].shadow, length * ((f.depth + 7) / 8))) {
                    fprintf(stderr, "Mismatch: %dx%d@%d pitch=%d start=%u frame=%d\n",
                            w, h, f.depth, f.pitch, f.start, n);
                    return 0;
                }
                count++;
            }
        }
    }
    printf("%d frames, packed bytes, display and dirty notifications match\n", count);
    return 1;
}

static int ascending(const void *p, const void *q)
{
    double a = *(const double *)p, b = *(const double *)q;
    return (a > b) - (a < b);
}

static double measure(int candidate, int scenario, int padding)
{
    enum { frames = 112 };
    CIRRUS_SCANOUT f = configure(800, 600, 16, padding, 0);
    f.cursor_size = scenario == 1 ? 64 : scenario == 2 ? 32 : 0;
    select_screen(candidate);
    reset[candidate]();
    scan[candidate](&f);
    UINT64 begin = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    for (int i = 0; i < frames; ++i) {
        if (scenario == 1 || scenario == 2) {
            f.cursor_x = i * 13 % 720;
            f.cursor_y = i * 17 % 520;
        } else if (scenario == 3) {
            vram[(i * 37 % 600) * f.pitch + i] ^= 5;
        } else if (scenario == 4) {
            f.start = (i & 1) ? 0 : 2; // pan the whole screen
        }
        scan[candidate](&f);
    }
    return (clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - begin) / (1000.0 * frames);
}

static void timings(void)
{
    const char *name[] = {"static", "cursor64", "cursor32", "pixel", "pan"};
    for (int pad = 0; pad <= 8; pad += 8) for (int scenario = 0; scenario < 5; ++scenario) {
        enum { samples = 12 };
        double us[2][samples];
        for (int i = 0; i < samples; i++) for (int j = 0; j < 2; j++) {
            int k = (i & 1) ^ j;
            us[k][i] = measure(k, scenario, pad);
        }
        printf("pitch=%d %-8s ", 1600 + pad, name[scenario]);
        for (int k = 0; k < 2; k++) {
            qsort(us[k], samples, sizeof(double), ascending);
            printf(" %8.2f", .5 * (us[k][samples/2] + us[k][samples/2 - 1]));
        }
        puts(" us");
    }
}

int main(int argc, char **argv)
{
    UINT32 seed = 42;
    for (unsigned i = 0; i < size; ++i) vram[i] = (UINT8)step(&seed);
    for (unsigned i = 0; i < 768; ++i) palette[i] = step(&seed) & 63;
    for (unsigned i = 0; i < 512; ++i) arrow[i] = step(&seed) % 3;
    for (unsigned i = 0; i < 48; ++i) hidden[i] = step(&seed) & 63;
    if (!verify()) return 1;
    if (argc == 2 && !strcmp(argv[1], "time")) timings();
    return 0;
}
