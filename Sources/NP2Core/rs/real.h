// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_REAL_H
#define NP2A_RS_REAL_H
#include "trace.h"

// Straight-line paths with dependent addresses. Unlike a loop trace,
// an exit here can be in the middle, just before a guard that failed.
// The separate virtual-8086 form reads the live user DTLB. Neither
// form is eligible for an Arm VM transition or a single step.
enum { RS_LOW_SIZE = 0xa0000, RS_DF_KEEP = 0, RS_DF_CLEAR, RS_DF_SET };
typedef struct {
    RSFrame frame;
    const void *ram; // conventional RAM, or the active V86 data TLB
    const uint8_t *code;
    uint32_t base[6];
    uint16_t selector[6];
    uint32_t pc, push_flags, prev_sp;
} RSReal;

// Constant at each guard. "writer" is a 1-based index. Segments is
// the set that must be reloaded through the machine's descriptor ABI.
typedef struct {
    unsigned count, size, writer, segments, direction;
    bool prev;
} RSProgress;
static inline uint32_t rs_pack(RSProgress p)
{
    return p.count | (p.size << 5) | (p.writer << 12) | (p.segments << 17)
           | (p.direction << 23) | ((unsigned)p.prev << 25);
}
static inline RSProgress rs_unpack(uint32_t tag)
{
    return (RSProgress){tag & 31, tag >> 5 & 127, tag >> 12 & 31,
                        tag >> 17 & 63, tag >> 23 & 3, (tag >> 25 & 1) != 0};
}
bool rs_lower_real(RSBlock *, RSCode *, bool vm86);
bool rs_real_execute(const RSBlock *, uint32_t pc, const uint8_t *code);
#endif
