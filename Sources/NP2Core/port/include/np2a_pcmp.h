// NP2A | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// SSE4.2 string comparisons. Intel SDM Vol. 2, Imm8 Control Byte Operation.
// The register and memory adapters each deliver two complete byte arrays.
// Do not write ECX or XMM0 until both inputs and the immediate have arrived.
#ifndef NP2A_PCMP_H
#define NP2A_PCMP_H
#include <stdint.h>
#include <string.h>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

typedef struct {
    unsigned bits, flags;
} NP2APcmp;

static inline unsigned np2a_text_length(uint32_t length, unsigned lanes)
{
    // Signed magnitude including INT_MIN, without signed overflow.
    uint32_t magnitude = length >> 31 ? 0u - length : length;
    return magnitude < lanes ? magnitude : lanes;
}

static inline unsigned np2a_text_lane(const uint8_t *p, unsigned i, unsigned word)
{
    return word ? p[2 * i] | ((unsigned)p[2 * i + 1] << 8) : p[i];
}

#if defined(__aarch64__)
static inline unsigned np2a_text_bytes(uint8x16_t x)
{
    const uint8x8_t weight = {1, 2, 4, 8, 16, 32, 64, 128};
    return vaddv_u8(vand_u8(vget_low_u8(x), weight)) |
           ((unsigned)vaddv_u8(vand_u8(vget_high_u8(x), weight)) << 8);
}

static inline unsigned np2a_text_words(uint16x8_t x)
{
    const uint16x8_t weight = {1, 2, 4, 8, 16, 32, 64, 128};
    return vaddvq_u16(vandq_u16(x, weight));
}
#endif

// Match an entire row to a value, an inclusive interval, or a second
// row. Signed ordering is needed only for intervals. A sign-bit XOR
// maps that order to an unsigned comparison, including reversed ranges.
static inline unsigned np2a_text_match(const uint8_t *p, unsigned word, const uint8_t *each,
                                       unsigned lo, unsigned hi, unsigned sign)
{
#if defined(__aarch64__)
    if (word) {
        uint16x8_t v = vreinterpretq_u16_u8(vld1q_u8(p));
        if (each) return np2a_text_words(vceqq_u16(v, vreinterpretq_u16_u8(vld1q_u8(each))));
        if (lo == hi) return np2a_text_words(vceqq_u16(v, vdupq_n_u16((uint16_t)lo)));
        v = veorq_u16(v, vdupq_n_u16((uint16_t)sign));
        return np2a_text_words(vandq_u16(vcgeq_u16(v, vdupq_n_u16((uint16_t)(lo ^ sign))),
                                         vcleq_u16(v, vdupq_n_u16((uint16_t)(hi ^ sign)))));
    }
    uint8x16_t v = vld1q_u8(p);
    if (each) return np2a_text_bytes(vceqq_u8(v, vld1q_u8(each)));
    if (lo == hi) return np2a_text_bytes(vceqq_u8(v, vdupq_n_u8((uint8_t)lo)));
    v = veorq_u8(v, vdupq_n_u8((uint8_t)sign));
    return np2a_text_bytes(vandq_u8(vcgeq_u8(v, vdupq_n_u8((uint8_t)(lo ^ sign))),
                                    vcleq_u8(v, vdupq_n_u8((uint8_t)(hi ^ sign)))));
#else
    unsigned mask = 0;
    for (unsigned i = 0; i < (16u >> word); ++i) {
        unsigned x = np2a_text_lane(p, i, word);
        if (each ? x == np2a_text_lane(each, i, word) :
                   (x ^ sign) >= (lo ^ sign) && (x ^ sign) <= (hi ^ sign))
            mask |= 1u << i;
    }
    return mask;
#endif
}

static inline NP2APcmp np2a_pcmp(const uint8_t *a, const uint8_t *b, unsigned control,
                                  unsigned implicit, uint32_t eax, uint32_t edx)
{
    unsigned word = control & 1, n = 16u >> word, all = (1u << n) - 1;
    unsigned na = implicit ? (unsigned)__builtin_ctz(np2a_text_match(a, word, NULL, 0, 0, 0) | (1u << n))
                           : np2a_text_length(eax, n);
    unsigned nb = implicit ? (unsigned)__builtin_ctz(np2a_text_match(b, word, NULL, 0, 0, 0) | (1u << n))
                           : np2a_text_length(edx, n);
    unsigned va = (1u << na) - 1, vb = (1u << nb) - 1;
    unsigned bits = 0;
    switch ((control >> 2) & 3) {
    case 0: // Equal any
        for (unsigned i = 0; i < na; ++i) {
            unsigned value = np2a_text_lane(a, i, word);
            bits |= np2a_text_match(b, word, NULL, value, value, 0);
        }
        bits &= vb;
        break;
    case 1: // Ranges. Ignore an incomplete final pair.
        for (unsigned i = 0; i + 1 < na; i += 2) {
            unsigned lo = np2a_text_lane(a, i, word), hi = np2a_text_lane(a, i + 1, word);
            unsigned sign = control & 2 ? (word ? 0x8000 : 0x80) : 0;
            bits |= np2a_text_match(b, word, NULL, lo, hi, sign);
        }
        bits &= vb;
        break;
    case 2: // Equal each. Two invalid elements compare equal.
        bits = (np2a_text_match(b, word, a, 0, 0, 0) & va & vb) | (all ^ (va | vb));
        break;
    case 3: // Equal ordered. A short suffix can start a match across
            // vectors. A terminator *inside* the vector still ends it.
        bits = all;
        for (unsigned i = 0; i < na && bits; ++i) {
            unsigned value = np2a_text_lane(a, i, word);
            unsigned mismatch = all ^ (vb & np2a_text_match(b, word, NULL, value, value, 0));
            bits &= ~(mismatch >> i);
        }
        break;
    }
    if (control & 16) bits ^= control & 32 ? vb : all;
    // CF, ZF, SF and OF. AF and PF are always cleared.
    unsigned flags = (bits != 0) | (nb < n ? 0x40u : 0) | (na < n ? 0x80u : 0) | ((bits & 1u) << 11);
    NP2APcmp result = {bits, flags};
    return result;
}

static inline unsigned np2a_pcmp_index(unsigned bits, unsigned control)
{
    if (!bits) return control & 1 ? 8 : 16;
    return control & 64 ? 31u - (unsigned)__builtin_clz(bits) : (unsigned)__builtin_ctz(bits);
}

static inline void np2a_pcmp_mask(uint8_t *out, unsigned bits, unsigned control)
{
    if (control & 64) {
        unsigned word = control & 1;
        for (unsigned j = 0; j < 16; ++j)
            out[j] = (uint8_t)(0u - ((bits >> (j >> word)) & 1u));
    } else {
        memset(out, 0, 16);
        out[0] = (uint8_t)bits;
        out[1] = (uint8_t)(bits >> 8);
    }
}
#endif
