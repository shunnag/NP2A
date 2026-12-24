// RS-GPU | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The primary flip chain shares one scanout and one queue with Direct3D.
// The register is read once under the driver's existing device lock.
#pragma once
#include "nd2.h"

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
