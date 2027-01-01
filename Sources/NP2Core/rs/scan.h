// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Only for already validated, ordinary RAM. Return how many comparisons
// can be skipped. The deciding (or last) element is always compared for
// real so that all arithmetic flags, including AF and PF, survive an exit.
#ifndef NP2A_RS_SCAN_H
#define NP2A_RS_SCAN_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#if defined(__aarch64__) && !defined(RS_NO_NEON)
#include <arm_neon.h>
#endif

// p and q point at the *first* element in execution order. A NULL q
// selects SCAS. All addresses in [0,n) must be readable without faults,
// waits or device effects. Form no pointer outside this interval.
static inline unsigned rs_skip(const uint8_t *p, const uint8_t *q,
                               unsigned n, unsigned w, uint32_t needle,
                               bool equal, bool reverse)
{
    if (n <= 1) return 0;
    --n;
    if (!q && w == 1 && !equal && !reverse) {
        const uint8_t *found = memchr(p, (uint8_t)needle, n);
        return found ? (unsigned)(found - p) : n;
    }
    // Apple silicon's libc can compare a long equal span more cheaply
    // than reducing a lane mask on every vector. On a mismatch use the
    // directional path below to locate the exact first differing element.
    if (q && equal && n * w >= 128) {
        ptrdiff_t at = reverse ? -(ptrdiff_t)((n - 1) * w) : 0;
        if (memcmp(p + at, q + at, n * w) == 0) return n;
    }
    unsigned done = 0;
#if defined(__aarch64__) && !defined(RS_NO_NEON)
    unsigned lanes = 16 / w;
    if (n >= lanes) {
        uint8x16_t target = w == 1 ? vdupq_n_u8((uint8_t)needle) :
            w == 2 ? vreinterpretq_u8_u16(vdupq_n_u16((uint16_t)needle)) :
                     vreinterpretq_u8_u32(vdupq_n_u32(needle));
        do {
            ptrdiff_t at = reverse ? -(ptrdiff_t)((done + lanes - 1) * w) : (ptrdiff_t)(done * w);
            uint8x16_t a = vld1q_u8(p + at);
            uint8x16_t b = q ? vld1q_u8(q + at) : target;
            uint8x16_t same;
            if (w == 1) same = vceqq_u8(a, b);
            else if (w == 2)
                same = vreinterpretq_u8_u16(vceqq_u16(vreinterpretq_u16_u8(a), vreinterpretq_u16_u8(b)));
            else
                same = vreinterpretq_u8_u32(vceqq_u32(vreinterpretq_u32_u8(a), vreinterpretq_u32_u8(b)));
            // The high nibble of each even byte and low nibble of each
            // odd byte fit together in a single little-endian register.
            uint8x8_t compact = vshrn_n_u16(vreinterpretq_u16_u8(same), 4);
            uint64_t stop = vget_lane_u64(vreinterpret_u64_u8(compact), 0);
            if (equal) stop = ~stop;
            if (stop) {
                unsigned bit = reverse ? __builtin_clzll(stop) : __builtin_ctzll(stop);
                return done + bit / (4 * w);
            }
            done += lanes;
        } while (n - done >= lanes);
    }
#endif
    while (done < n) {
        ptrdiff_t at = reverse ? -(ptrdiff_t)(done * w) : (ptrdiff_t)(done * w);
        uint32_t a = 0, b = 0;
        memcpy(&a, p + at, w);
        if (q) memcpy(&b, q + at, w);
        else memcpy(&b, &needle, w);
        if ((a == b) != equal) break;
        ++done;
    }
    return done;
}
#endif
