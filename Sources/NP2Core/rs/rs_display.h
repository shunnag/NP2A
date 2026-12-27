// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_DISPLAY_H
#define NP2A_RS_DISPLAY_H

#include "nd2.h"

extern uint8_t rs_nd2_requested;
extern ND2 rs_nd2;

struct TagStatFlagHandle;
void rs_nd2_reset(void);
void rs_mix_bind(void);
bool rs_nd2_save(struct TagStatFlagHandle *file);
bool rs_nd2_load(struct TagStatFlagHandle *file, unsigned size, bool restore);
static inline bool rs_nd2_mmio(uint32_t address)
{
    return (nd2_contains(address) || (address - ND2_BASE < ND2_APERTURE && rs_nd2.vram)) && rs_nd2.pixels;
}
#endif
