// Exercise the same reset path as the DLL, including a lost page handshake.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "nd2_lfb.h"
#include "voodoo2/glide8.h"

#define RS_GLIDE3
#define SUCCEEDED(hr) ((hr) >= 0)
typedef int HRESULT, BOOL;
enum { FALSE, TRUE, D3DSWAPEFFECT_FLIP, D3DERR_DEVICELOST = -1, D3DERR_DEVICENOTRESET = -2 };
typedef struct { unsigned BackBufferWidth, BackBufferHeight, Windowed, SwapEffect; } D3DPRESENT_PARAMETERS;
static struct {
    D3DPRESENT_PARAMETERS pp;
    unsigned dev, device_thread, used, page, rotation, swap_phase, raw_writes, samples;
    BOOL resetting, restore_pending, locked, scene, lost, dirty, aux_detached, rgba, argb1555;
    BOOL timing, stats_incomplete, pixel_stats, swap_history, pages, video_filter, gamma_changed;
    unsigned current_gamma;
    struct {
        unsigned width, height, left, top, right, bottom, front;
        struct { unsigned x, y, width, height; } transform;
    } state;
    struct { unsigned inputs; } combine;
} g;
static struct {
    unsigned thread, polls, resets, releases, programs, pages, failures, gamma, stipple, filter;
    HRESULT level, result;
    D3DPRESENT_PARAMETERS request;
} sim;

static BOOL available(void);
static unsigned GetCurrentThreadId(void) { return sim.thread; }
static HRESULT IDirect3DDevice8_TestCooperativeLevel(unsigned dev)
{
    assert(dev && sim.thread == g.device_thread);
    ++sim.polls;
    return sim.level;
}
static HRESULT IDirect3DDevice8_Reset(unsigned dev, D3DPRESENT_PARAMETERS *pp)
{
    assert(dev && g.lost && g.resetting && !g.scene && !g.used && !available());
    ++sim.resets;
    assert(sim.releases == sim.resets && sim.programs == sim.resets);
    sim.request = *pp;
    memset(pp, 0, sizeof *pp);
    return sim.result;
}
static void IDirect3DDevice8_SetGammaRamp(unsigned dev, int flags, unsigned *ramp)
{
    assert(dev && !flags && ramp == &g.current_gamma);
    assert(g.resetting && !available());
    ++sim.gamma;
}
static BOOL success(HRESULT hr)
{
    if (hr == D3DERR_DEVICELOST || hr == D3DERR_DEVICENOTRESET) g.lost = TRUE;
    return SUCCEEDED(hr);
}
static void invalidate_linear(void) {}
static void release_buffers3(void) { ++sim.releases; }
static void free_programs(void) { ++sim.programs; }
static BOOL enable_special_page(void)
{
    assert(g.lost && g.resetting && !available());
    ++sim.pages;
    if (sim.failures) { --sim.failures; return FALSE; }
    return TRUE;
}
static BOOL virtual_screen(void) { return TRUE; }
static void open_stipple(void) { ++sim.stipple; }
static unsigned display_query(unsigned query)
{
    assert(g.resetting && !available());
    switch (query) {
    case RS8_GLIDE_BEAM_QUERY: return RS8_GLIDE_BEAM_TAG;
    case RS8_GLIDE_STATS_ON: return RS8_GLIDE_STATS_REPLY;
    case RS8_GLIDE_HISTORY_ON: return RS8_GLIDE_HISTORY_REPLY;
    case RS8_GLIDE_PAGE_QUERY: return RS8_GLIDE_PAGE_REPLY;
    case ND2_FILTER_ON: ++sim.filter; return 1;
    default: assert(0); return 0;
    }
}
#include "recovery.inc"

static void start(void)
{
    memset(&g, 0, sizeof g);
    memset(&sim, 0, sizeof sim);
    g.dev = g.device_thread = sim.thread = 1;
    g.pp = (D3DPRESENT_PARAMETERS){640, 480, 0, D3DSWAPEFFECT_FLIP};
    g.state.width = g.state.right = 640;
    g.state.height = g.state.bottom = 480;
    g.rotation = g.page = g.swap_phase = g.raw_writes = g.used = g.combine.inputs = 1;
    g.gamma_changed = g.video_filter = g.stats_incomplete = TRUE;
}

int main(void)
{
    // D3D_OK on the next poll is not an acknowledgement of the page format.
    for (unsigned mode = 0; mode < 5; ++mode) {
        start();
        g.rgba = mode == 0;
        g.argb1555 = mode == 1;
        g.samples = mode < 2 ? 0 : 1u << (mode - 1);
        sim.level = D3DERR_DEVICENOTRESET;
        sim.failures = 2;
        assert(!available() && g.lost && !g.resetting && sim.pages == 1);
        sim.level = 0;
        sim.thread = 2;
        assert(!available() && sim.polls == 1);
        sim.thread = 1;
        g.locked = TRUE;
        assert(!available() && sim.polls == 1);
        g.locked = FALSE;
        assert(!available() && g.lost && sim.pages == 2 && !sim.gamma && !sim.stipple);
        assert(available() && !g.lost && g.dirty && !g.combine.inputs);
        assert(!g.stats_incomplete && !g.page && !g.rotation && !g.raw_writes && !g.swap_phase);
        assert(g.pages && g.pixel_stats && g.swap_history && g.timing);
        assert(available() && sim.resets == 1 && sim.pages == 3);
        assert(sim.gamma == 1 && sim.stipple == 1 && sim.filter == 1);
    }

    // Reset may change the input structure. Keep the requested dimensions
    // after success even if the adapter drops out again during the handshake.
    start();
    g.pp.Windowed = g.rgba = TRUE;
    sim.result = D3DERR_DEVICELOST;
    assert(!prepare_device(800, 600) && g.pp.BackBufferWidth == 640 && g.state.height == 480);
    assert(!sim.pages && !sim.gamma);
    sim.result = 0;
    sim.level = D3DERR_DEVICENOTRESET;
    sim.failures = 1;
    assert(!prepare_device(800, 600) && g.state.width == 800 && g.pp.BackBufferHeight == 600);
    sim.level = D3DERR_DEVICELOST;
    assert(!available() && g.lost && sim.pages == 1 && sim.resets == 2);
    sim.level = D3DERR_DEVICENOTRESET;
    assert(available() && sim.resets == 3 && sim.pages == 2 && sim.gamma == 1);
    assert(sim.request.BackBufferWidth == 800 && sim.request.BackBufferHeight == 600);
    assert(g.state.transform.width == 800 && g.state.bottom == 600 && !g.timing && !g.pages);

    start();
    g.pp.Windowed = g.rgba = TRUE;
    sim.failures = 1;
    assert(!prepare_device(640, 400) && g.lost && g.pp.BackBufferHeight == 400);
    assert(prepare_device(960, 540) && sim.resets == 2 && sim.pages == 2);
    assert(g.state.transform.width == 960 && g.state.transform.height == 540 && !g.resetting);
    assert(available() && sim.gamma == 1);

    start();
    sim.level = D3DERR_DEVICENOTRESET;
    assert(available() && !sim.pages && sim.gamma == 1 && sim.resets == 1);
    puts("Glide 3 recovery: page retries, 1555/8888, 2/4/8 samples, resize, repeated loss and RGB565");
}
