// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Contract with the paging code in 0079. Never cache separate copies
// of the validity bits. TLB_SET_INVALID clears the complete tag.
#ifndef NP2A_RS_PAGE_H
#define NP2A_RS_PAGE_H
#include <stdint.h>

enum {
#if defined(NP2A_RS_SMALL_TLB)
    RS_TLB_BITS = 6,
#else
    RS_TLB_BITS = 10,
#endif
    RS_TLB_COUNT = 1 << RS_TLB_BITS,
    RS_TLB_MASK = RS_TLB_COUNT - 1,
    RS_TLB_DIRECT_MASK = 0x638
};

// Page bits 3,4,5,9,10 are unused in the internal tag. They correspond
// to SR, UR, SW, SW with WP, UW. The separate read/write direct bits
// exclude device memory. The normal permission flags already include
// the D bit check, so a first write cannot bypass a guest page walk.
static inline uint32_t rs_direct_permissions(uint32_t flags)
{
    uint32_t mask = flags & 0x100 ? (flags & 3) << 3 : 0;
    if (flags & 0x200) mask |= ((flags & 4) << 3) | ((flags & 24) << 6);
    return mask;
}

static inline unsigned rs_direct_bit(unsigned permission)
{
    return permission < 3 ? permission + 3 : permission + 6;
}
#endif
