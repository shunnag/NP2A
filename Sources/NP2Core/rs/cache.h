// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_CACHE_H
#define NP2A_RS_CACHE_H
#include "block.h"
#include <string.h>
#if defined(__aarch64__) && !defined(RS_NO_NEON)
#include <arm_neon.h>
#endif

enum { RS_INDEX_BITS = 16, RS_ENTRIES = 1 << RS_INDEX_BITS,
       RS_VICTIM_BITS = 13, RS_VICTIMS = 1 << RS_VICTIM_BITS };
extern RSBlock rs_victims[RS_VICTIMS];
extern RSBlock rs_blocks[RS_ENTRIES];
static inline RSBlock *rs_slot(uint32_t key)
{
    return &rs_blocks[(key ^ (key >> 12)) & (RS_ENTRIES - 1)];
}

// Two fixed-size comparisons let Clang inline the frequent medium-sized
// blocks and regions. Overlap is safe. Neither end may cross a page or
// read a byte outside the span already validated by the caller.
static inline bool rs_same_span(const uint8_t *a, const uint8_t *b, unsigned n)
{
    if (n >= 16 && n <= 32)
        return !memcmp(a, b, 16) && !memcmp(a + n - 16, b + n - 16, 16);
#if defined(__aarch64__) && !defined(RS_NO_NEON)
    // Recheck every byte even on a linked hit. The last two loads
    // may overlap the previous pair but never read past the mapping.
    if (n > 32 && n <= 128) {
        uint8x16_t d0 = veorq_u8(vld1q_u8(a), vld1q_u8(b));
        uint8x16_t d1 = veorq_u8(vld1q_u8(a + 16), vld1q_u8(b + 16));
        for (unsigned i = 32; i < n - 32; i += 32) {
            d0 = vorrq_u8(d0, veorq_u8(vld1q_u8(a + i), vld1q_u8(b + i)));
            d1 = vorrq_u8(d1, veorq_u8(vld1q_u8(a + i + 16), vld1q_u8(b + i + 16)));
        }
        d0 = vorrq_u8(d0, veorq_u8(vld1q_u8(a + n - 32), vld1q_u8(b + n - 32)));
        d1 = vorrq_u8(d1, veorq_u8(vld1q_u8(a + n - 16), vld1q_u8(b + n - 16)));
        return vmaxvq_u8(vorrq_u8(d0, d1)) == 0;
    }
#else
    if (n > 32 && n <= 64)
        return !memcmp(a, b, 32) && !memcmp(a + n - 32, b + n - 32, 32);
#endif
    return !memcmp(a, b, n);
}

// Byte identity must be checked after every intervening guest store,
// including stores from a previous block in the same dispatch. Unaligned
// loads use memcpy and never read even one byte beyond the validated span.
static inline bool rs_same(const RSBlock *b, const uint8_t *p)
{
    unsigned n = b->size;
    if (n > 16) return rs_same_span(p, b->original, n);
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

// The direct fetch view covers 'room' bytes of plain readable RAM.
// Compare exactly the block's instructions. Nothing outside the window
// may be loaded, even by lanes excluded from the identity check.
static inline bool rs_same_window(const RSBlock *b, const uint8_t *p, unsigned room)
{
    unsigned n = b->size;
    if (!n || n > room) return false;
#if defined(__aarch64__) && !defined(RS_NO_NEON)
    if (n <= 32 && room >= 32) {
        _Static_assert(RS_MAX_BYTES >= 32, "short block window");
        // The 32 bytes starting at 32 - n keep the first n lanes.
        // The second half of the table is implicitly zero.
        static const uint8_t valid[64] = {
            255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,
            255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255
        };
        uint8x16_t first = veorq_u8(vld1q_u8(p), vld1q_u8(b->original));
        uint8x16_t last = veorq_u8(vld1q_u8(p + 16), vld1q_u8(b->original + 16));
        first = vandq_u8(first, vld1q_u8(valid + (32 - n)));
        last = vandq_u8(last, vld1q_u8(valid + (48 - n)));
        return vmaxvq_u8(vorrq_u8(first, last)) == 0;
    }
#endif
    return rs_same(b, p);
}

// Leave the hot direct lookup and linked transfers alone. A displaced
// warm block gets a second home with an independent hash. This also
// handles remapping the same linear address between two programs.
// Never keep guest pointers or compare past the current mapping.
static inline RSBlock *rs_victim(uint32_t key)
{
    return &rs_victims[(key * 2654435769u) >> (32 - RS_VICTIM_BITS)];
}

// Only count instructions were decoded. The cache slots are distinct
// and the plan, original bytes and return prediction precede this prefix.
static inline void rs_copy_block(RSBlock *dst, const RSBlock *src)
{
    memcpy(dst, src, offsetof(RSBlock, op) + src->count * sizeof(src->op[0]));
}

static inline RSBlock *rs_recover(RSBlock *slot, const uint8_t *code, unsigned size,
                                  uint32_t key, unsigned mode)
{
    RSBlock *in = rs_victim(key), *out = rs_victim(slot->tag);
    if (in->tag == key && in->mode == mode && in->count &&
        in->size <= size && rs_same(in, code)) {
        // A direct call can use either version. Repeatedly swapping the
        // whole decode and plan on every page switch costs more than a
        // fresh decode of a short routine. Links only see the first slot.
        if (slot->tag == key) return in;
        if (in == out) {
            RSBlock tmp;
            rs_copy_block(&tmp, in);
            rs_copy_block(out, slot);
            rs_copy_block(slot, &tmp);
        } else {
            if (slot->heat) rs_copy_block(out, slot);
            rs_copy_block(slot, in);
        }
        // rs_native still requires a matching code arena generation.
        return slot;
    }
    if (slot->heat) rs_copy_block(out, slot);
    return NULL;
}
#endif
