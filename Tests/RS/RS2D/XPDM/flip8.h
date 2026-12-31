// RS-GPU | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The primary flip chain shares one scanout and one queue with Direct3D.
// The register is read once under the driver's existing device lock.
#pragma once
#include "nd2.h"

// RS-GPU returns one coherent X/Y sample. Reject absent and open-bus
// registers, and reject any bits reserved by the escape protocol.
static inline bool rs_beam_supported(uint32_t sample)
{
    return (sample & 0xf8007c00u) == ND2_RASTER_VALID;
}

// A wait started in the requested phase must cross its next edge.
// The sequence changes at line zero. It also distinguishes a missed
// edge (for example after preemption) from an unchanged status.
static inline bool rs_raster_edge(uint32_t first, uint32_t sample, bool begin)
{
    if (!(first & sample & ND2_RASTER_VALID) || !!(sample & ND2_VBLANK) != begin) return false;
    return !!(first & ND2_VBLANK) != begin || (first >> 16) != (sample >> 16);
}

static inline bool rs_blank_due(uint32_t previous, uint32_t sample, unsigned interval)
{
    if (!(sample & ND2_RASTER_VALID) || !(sample & ND2_VBLANK)) return false;
    if (!(previous & ND2_RASTER_VALID)) return true;
    return (uint16_t)((sample >> 16) - (previous >> 16)) >= interval;
}

// One outstanding switch at the upcoming blank. Wait synchronously
// for longer intervals which are not due at that edge.
static inline bool rs_can_queue(uint32_t previous, uint32_t sample, unsigned interval, bool no_wait)
{
    return !no_wait && !(sample & ND2_VBLANK) && rs_blank_due(previous, sample | ND2_VBLANK, interval);
}

static inline bool rs_can_switch(uint32_t state, uint32_t target, bool no_wait)
{
    // An older host reads zero. A transfer into this exact page can
    // accept the switch now. A different target needs a blocking fence.
    if (state == ND2_GPU_FLIP) return false;
    return !no_wait || !state || state == (ND2_GPU_IMAGE | target);
}

static inline bool rs_flip_ready(uint32_t state, bool can_flip)
{
    // A submitted render without a page switch does not count as
    // an outstanding flip. CanFlip also asks if a new page can queue.
    return state != ND2_GPU_FLIP && !(can_flip && state == ND2_GPU_DRAW);
}
