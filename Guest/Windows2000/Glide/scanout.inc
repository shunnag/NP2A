/* Full-screen timing for the application-local Glide adapter.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */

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

void WINAPI grSstIdle(void)
{
    // A read lock also orders a clear or a scene with no triangles.
    Mapping2 view = {.size = sizeof view};
    if (grLfbLock(READ_BUFFER, BACK, 0, 0, FALSE, &view)) grLfbUnlock(READ_BUFFER, BACK);
}

unsigned WINAPI grSstStatus(void)
{
    // Submit software batches on the first query, so a polling caller
    // can make progress without issuing any further draws.
    if (g.used || g.scene) end_scene();
    unsigned sample = display_sample();
    unsigned pending = !!(sample & RS8_GLIDE_PENDING);
    unsigned visible = g.page ^ pending;
    // Command FIFOs have room. VRETRACE is active low on the SST.
    return 0x0ffff03fu | ((sample & RS8_GLIDE_BLANK) ? 0 : 1u << 6) |
           ((sample & RS8_GLIDE_BUSY) ? (1u << 9) | (1u << 7) : 0) |
           (visible << 10) | (pending << 28);
}

BOOL WINAPI grSstIsBusy(void) { return !!(grSstStatus() & (1u << 9)); }

void WINAPI grBufferSwap(int interval)
{
    GLIDE_EVENT("swap %d", interval);
    if ((unsigned)interval > 255 || !end_scene() || !available()) return;
    // Leave the normal one-blank path untouched. The private marker
    // travels with this context's Present even after a clear-only frame.
    if (g.timing && interval != 1) {
        g.swap_phase ^= 1;
        if (!success(IDirect3DDevice8_SetRenderState(g.dev, D3DRS_ZBIAS,
                                                    rs8_glide_swap(interval, g.swap_phase)))) return;
    }
    if (success(IDirect3DDevice8_Present(g.dev, NULL, NULL, NULL, NULL))) g.page ^= 1;
}
