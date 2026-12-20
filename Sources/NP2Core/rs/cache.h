// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_CACHE_H
#define NP2A_RS_CACHE_H
#include "block.h"
#include <string.h>

enum { RS_ENTRIES = 4096, RS_VICTIM_BITS = 9, RS_VICTIMS = 1 << RS_VICTIM_BITS };
extern RSBlock rs_victims[RS_VICTIMS];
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

// Leave the hot direct lookup and linked transfers alone. On a tag
// collision only, give a warm block a second home with an independent
// hash. A miss on the current tag (modified bytes, short fetch or new
// mode) always goes through the decoder. Never keep guest pointers.
static inline RSBlock *rs_victim(uint32_t key)
{
    return &rs_victims[(key * 2654435769u) >> (32 - RS_VICTIM_BITS)];
}

static inline bool rs_recover(RSBlock *slot, const uint8_t *code, unsigned size,
                              uint32_t key, unsigned mode)
{
    if (slot->tag == key) return false;
    RSBlock *in = rs_victim(key), *out = rs_victim(slot->tag);
    if (in->tag == key && in->mode == mode && in->count &&
        in->size <= size && rs_same(in, code)) {
        if (in == out) {
            RSBlock tmp = *in;
            *out = *slot;
            *slot = tmp;
        } else {
            if (slot->heat) *out = *slot;
            *slot = *in;
        }
        // rs_native still requires a matching code arena generation.
        return true;
    }
    if (slot->heat) *out = *slot;
    return false;
}
#endif
