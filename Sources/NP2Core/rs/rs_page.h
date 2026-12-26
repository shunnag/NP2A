// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Contract with 0079 and 0133. The user view belongs to the same DTLB.
// Replacing or invalidating a tag must revoke both of its offsets.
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

// The sparse arrays mirror the user permissions in one CPU's DTLB.
// Each holds one offset per linear page so a scaled pointer load can
// index it directly. Zero always means retry. Only the DTLB fill and
// invalidation paths grant or revoke these offsets.
enum { RS_USER_PAGES = 1u << 20 };
typedef struct { uintptr_t read[RS_USER_PAGES], write[RS_USER_PAGES]; } RSUserMap;

static inline void rs_user_revoke(RSUserMap *base, unsigned page)
{
    base->read[page] = base->write[page] = 0;
}

static inline uint32_t rs_user_bits(void)
{
    return (1u << rs_direct_bit(1)) | (1u << rs_direct_bit(4));
}
static inline void rs_user_grant(RSUserMap *base, uint32_t tag, const void *host)
{
    uintptr_t offset = (uintptr_t)host - (tag & ~4095u);
    unsigned page = tag >> 12;
    base->read[page] = (host && (tag & (1u << rs_direct_bit(1)))) ? offset : 0;
    base->write[page] = (host && (tag & (1u << rs_direct_bit(4)))) ? offset : 0;
}
#endif
