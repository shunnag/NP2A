// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Included after the CPU register definitions, from RS and patch 0081.
#ifndef NP2A_RS_REAL_H
#define NP2A_RS_REAL_H
#include "model.h"
#include <stdbool.h>
#include <stdint.h>

// Use the live, reset-time identity. A pending change in settings must
// not change instruction semantics halfway through an emulated session.
static inline bool rs_modern(void)
{
    return i386cpuid.cpu_family == RS_FAMILY && i386cpuid.cpu_model == RS_MODEL &&
           i386cpuid.cpu_stepping == RS_STEPPING;
}

// A 32-bit address override does not enlarge a real-mode segment.
// Conversely a cached wide descriptor may outlive CR0.PE (unreal
// mode). Use its actual limit and preserve legacy preset semantics.
// Width is nonzero. Do not form the overflowing last offset.
static inline bool rs_real_span(unsigned seg, uint32_t offset, unsigned width)
{
    uint32_t limit = CPU_STAT_SREG(seg).u.seg.limit;
    return (limit >= width - 1 && offset <= limit - (width - 1)) || !rs_modern();
}
#endif
