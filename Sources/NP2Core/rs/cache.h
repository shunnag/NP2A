// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_CACHE_H
#define NP2A_RS_CACHE_H
#include "block.h"
#include <string.h>

enum { RS_ENTRIES = 4096 };
extern RSBlock rs_blocks[RS_ENTRIES];
static inline RSBlock *rs_slot(uint32_t key)
{
    return &rs_blocks[(key ^ (key >> 12)) & (RS_ENTRIES - 1)];
}

// Byte identity must be checked after every intervening guest store,
// including stores from a previous block in the same dispatch. Unaligned
// loads use memcpy and never read even one byte beyond the validated span.
static inline bool rs_same(const RSBlock *b, const uint8_t *p)
{
    unsigned n = b->size;
    if (n > 16) return memcmp(p, b->original, n) == 0;
    if (n >= 8) {
        uint64_t a, x, y, z;
        memcpy(&a, p, 8);
        memcpy(&x, b->original, 8);
        memcpy(&y, p + n - 8, 8);
        memcpy(&z, b->original + n - 8, 8);
        return a == x && y == z;
    }
    if (n >= 4) {
        uint32_t a, x, y, z;
        memcpy(&a, p, 4);
        memcpy(&x, b->original, 4);
        memcpy(&y, p + n - 4, 4);
        memcpy(&z, b->original + n - 4, 4);
        return a == x && y == z;
    }
    return n && p[0] == b->original[0] && (n == 1 || p[1] == b->original[1]) &&
           (n != 3 || p[2] == b->original[2]);
}
#endif
