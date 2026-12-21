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

static inline bool rs_386(void)
{
    return i386cpuid.cpu_family == CPU_80386_FAMILY &&
           i386cpuid.cpu_model == CPU_80386_MODEL &&
           i386cpuid.cpu_stepping == CPU_80386_STEPPING;
}

// Both opt in to the checked real-mode bus and prefix/operand
// validation. The 386 does not acquire the RS feature set.
static inline bool rs_checked(void) { return rs_modern() || rs_386(); }

// The two components of a far pointer use the same address size.
// Each read must still fit the segment. No wrapping within a field.
static inline uint32_t rs_far_field(uint32_t offset)
{
    return !CPU_STAT_PM && !CPU_INST_AS32 && rs_386() ? (uint16_t)offset : offset;
}

// A 32-bit address override does not enlarge a real-mode segment.
// Conversely a cached wide descriptor may outlive CR0.PE (unreal
// mode). Use its actual limit and preserve legacy preset semantics.
// Width is nonzero. Do not form the overflowing last offset.
static inline bool rs_real_span(unsigned seg, uint32_t offset, unsigned width)
{
    uint32_t limit = CPU_STAT_SREG(seg).u.seg.limit;
    return (limit >= width - 1 && offset <= limit - (width - 1)) || !rs_checked();
}
#endif
