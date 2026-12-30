/* Full-screen timing for the application-local Glide adapter.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

#include "fifo.h"

_Static_assert(sizeof g.list <= 65535 * sizeof(DWORD), "Glide memory FIFO capacity");

#ifndef RS_GLIDE21
void WINAPI grCheckForRoom(int bytes)
{
    if (!g.dev || !g.used || g.lost || g.locked) return;
    unsigned space = sizeof g.list - g.used * sizeof g.list[0];
    // A large request drains pending vertices once. Future primitives
    // are already split at the batch boundary by emit().
    if (glide_fifo_needs_room(space, bytes)) flush();
}
#endif

static unsigned display_sample(void)
{
    if (!g.dev || g.lost) return 0;
    if (g.timing) {
        unsigned sample = display_query(RS8_GLIDE_BEAM_QUERY);
        if (rs8_glide_beam_valid(sample)) return sample;
    }
    // Older adapters may still supply the vertical counter through D3D.
    D3DRASTER_STATUS status;
    if (FAILED(IDirect3DDevice8_GetRasterStatus(g.dev, &status))) return 0;
    return status.InVBlank ? RS8_GLIDE_BLANK | g.state.height : status.ScanLine & 1023;
}

unsigned WINAPI grSstVideoLine(void) { return display_sample() & 1023; }
BOOL WINAPI grSstVRetraceOn(void) { return !!(display_sample() & RS8_GLIDE_BLANK); }
unsigned WINAPI grBufferNumPending(void) { return !!(display_sample() & RS8_GLIDE_PENDING); }

// D3D8 draws into back buffer zero. Reach the displayed page with
// one or two private Presents that rotate only DirectDraw's chain.
// Keep track after each success, including a failure partway through.
// The shared depth surface stays bound. Only a real swap advances g.page.
static BOOL select_display_page(BOOL front)
{
    if (!g.dev || !g.pp.BackBufferCount || g.pp.BackBufferCount > 2 ||
        g.rotation > g.pp.BackBufferCount) return FALSE;
    unsigned goal = front ? g.pp.BackBufferCount : 0;
#ifdef RS_GLIDE21
    if (g.lfb21.extra && !front && g.pp.BackBufferCount == 2) goal = 1;
#endif
    if (g.rotation == goal) return TRUE;
    if (!g.pages || g.scene || g.locked || g.lost) return FALSE;
    while (g.rotation != goal) {
        unsigned next = g.rotation == g.pp.BackBufferCount ? 0 : g.rotation + 1;
        unsigned marker = !next ? RS8_GLIDE_PAGE_TAG :
                          next == g.pp.BackBufferCount ? RS8_GLIDE_PAGE_TAG | 1 : RS8_GLIDE_PAGE_STEP;
        if (!success(IDirect3DDevice8_SetRenderState(g.dev, D3DRS_ZBIAS, marker)) ||
            !success(IDirect3DDevice8_Present(g.dev, NULL, NULL, NULL, NULL))) return FALSE;
        g.rotation = next;
    }
    return TRUE;
}

static BOOL select_page(BOOL front)
{
#ifdef RS_GLIDE3
    if (g.tb.color_on || g.tb.depth_on)
        return (!front || !g.tb.color_on) && select_display_page(front) && bind_buffers3();
#endif
    return select_display_page(front);
}

void WINAPI grRenderBuffer(unsigned buffer)
{
    GLIDE_EVENT("render %u", buffer);
#ifdef RS_GLIDE3
    if (buffer == TEXTURE_BUFFER3 || g.tb.color_on || g.tb.depth_on) {
        render_buffer3(buffer);
        return;
    }
#endif
    if (buffer > BACK || !g.dev || g.locked || (buffer == FRONT && !g.pages) ||
        g.state.front == (buffer == FRONT)) return;
    if (end_scene()) g.state.front = buffer == FRONT;
}

static BOOL wait_pixels(void)
{
    // A read lock also orders a clear or a scene with no triangles.
    Mapping2 view = {.size = sizeof view};
    unsigned page = g.state.front ? FRONT : BACK;
#ifdef RS_GLIDE3
    if (g.tb.color_on) page = TEXTURE_BUFFER3;
    else if (g.tb.depth_on) page = TEXTURE_AUX3;
#endif
    return grLfbLock(READ_BUFFER, page, 0, 0, FALSE, &view) && grLfbUnlock(READ_BUFFER, page);
}

void WINAPI grSstIdle(void) { wait_pixels(); }

#ifdef RS_GLIDE3
static BOOL set_stipple(ND2Stipple next, BOOL reload)
{
    if (!g.dev || !g.stipple_supported || g.locked || g.lost) return FALSE;
    if (next.mode == g.stipple.mode && !reload) return TRUE;
    // EndScene can leave primitives queued in the D3D8 runtime. A
    // read lock orders the escape without changing the visible page.
    if (!wait_pixels() || !write_stipple(next, reload)) return FALSE;
    g.stipple = next;
    return TRUE;
}

void WINAPI grStippleMode(unsigned mode)
{
    if (mode > ND2_STIPPLE_ROTATE || (!mode && !g.stipple.mode)) return;
    ND2Stipple next = g.stipple;
    next.mode = mode ? mode : ND2_STIPPLE_TRACK;
    set_stipple(next, FALSE);
}

void WINAPI grStipplePattern(DWORD word)
{
    ND2Stipple next = {g.stipple.mode ? g.stipple.mode : ND2_STIPPLE_TRACK, word};
    set_stipple(next, TRUE);
}
#endif

// Clear commands can still be queued in the D3D8 runtime even after
// EndScene. Order them with a read lock without presenting a new page.
static BOOL read_pixel_stats(DWORD *out)
{
    if (!g.pixel_stats || g.stats_incomplete || g.lost || g.locked || !wait_pixels()) return FALSE;
    HDC dc = GetDC(NULL);
    if (!dc) return FALSE;
    int result = ExtEscape(dc, RS8_GLIDE_STATS_QUERY, 0, NULL,
                           RS8_STAT_COUNT * sizeof(DWORD), (LPSTR)out);
    ReleaseDC(NULL, dc);
    if (result != RS8_GLIDE_STATS_REPLY) return FALSE;
    out[RS8_STAT_OUT] = (out[RS8_STAT_OUT] + g.raw_writes) & 0xffffffu;
    return TRUE;
}

static BOOL reset_pixel_stats(void)
{
    if (!g.pixel_stats || g.lost || g.locked || !wait_pixels() ||
        display_query(RS8_GLIDE_STATS_ON) != RS8_GLIDE_STATS_REPLY) return FALSE;
    g.raw_writes = 0;
    g.stats_incomplete = FALSE;
    return TRUE;
}

#ifndef RS_GLIDE3
void WINAPI grSstPerfStats(void *out)
{
    DWORD values[RS8_STAT_COUNT];
    if (out && read_pixel_stats(values)) memcpy(out, values, sizeof values);
}

void WINAPI grSstResetPerfStats(void) { reset_pixel_stats(); }
#endif

unsigned WINAPI grSstStatus(void)
{
    // Sample before draining the queue. A polling caller can then
    // observe a pending batch and make progress without another draw.
    unsigned fifo = glide_fifo_status(g.used * (sizeof g.list[0] / sizeof(DWORD)));
    if (g.used || g.scene) end_scene();
    unsigned sample = display_sample();
    unsigned pending = !!(sample & RS8_GLIDE_PENDING);
    unsigned visible = !pending ? g.page : g.page ? g.page - 1 : g.pp.BackBufferCount;
    // VRETRACE is active low on the SST.
    return fifo | ((sample & RS8_GLIDE_BLANK) ? 0 : 1u << 6) |
           ((sample & RS8_GLIDE_BUSY) ? (1u << 9) | (1u << 7) : 0) |
           (visible << 10) | (pending << 28);
}

BOOL WINAPI grSstIsBusy(void) { return !!(grSstStatus() & (1u << 9)); }

void WINAPI grBufferSwap(int interval)
{
    GLIDE_EVENT("swap %d", interval);
#ifdef RS_GLIDE21
    if (g.lfb21.active) grLfbEnd();
#endif
    if ((unsigned)interval > 255 || !end_scene() || !available()) return;
#ifdef RS_GLIDE3
    if (g.timing && !previous_swap_ready()) {
        glide_error("grBufferSwap: previous flip did not complete", FALSE);
        return;
    }
#endif
#ifdef RS_GLIDE3
    if (!store_buffers3()) return;
#endif
    if (!select_display_page(FALSE)) return;
    // Leave the normal one-blank path untouched. The private marker
    // travels with this context's Present even after a clear-only frame.
    if (g.timing && interval != 1) {
        g.swap_phase ^= 1;
        if (!success(IDirect3DDevice8_SetRenderState(g.dev, D3DRS_ZBIAS,
                                                    rs8_glide_swap(interval, g.swap_phase)))) return;
    }
    if (success(IDirect3DDevice8_Present(g.dev, NULL, NULL, NULL, NULL)))
        g.page = g.page == g.pp.BackBufferCount ? 0 : g.page + 1;
}
