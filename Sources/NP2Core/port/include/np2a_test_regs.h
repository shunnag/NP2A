// NP2A | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Intel 386 PRM 10.6 and Embedded Intel486 Developer's Manual, App. B.
// These arrays serve explicit diagnostic commands only. In particular,
// TR7 must never be accepted as a mapping by the normal page walker.
#ifndef NP2A_TEST_REGS_H
#define NP2A_TEST_REGS_H
#include <stdint.h>
#include <string.h>

typedef struct {
    uint32_t tag, data;
} NP2ATestTranslation;
typedef struct {
    uint32_t tag, word[4];
} NP2ATestLine;
typedef struct {
    NP2ATestTranslation translation[8][4];
    uint8_t tlru[8];
    NP2ATestLine line[128][4];
    uint8_t clru[128];
    uint32_t fill[4], read[4];
} NP2ATestBanks;

// B0 points to the older pair, B1 and B2 to the older entry in
// each pair. An access changes only two bits on this path.
static inline unsigned np2a_test_oldest(unsigned bits)
{
    return (bits & 1) ? 2 + ((bits >> 2) & 1) : ((bits >> 1) & 1);
}
static inline unsigned np2a_test_used(unsigned bits, unsigned entry)
{
    if (entry < 2) return (bits & 4) | 1 | (entry == 0 ? 2 : 0);
    return (bits & 2) | (entry == 2 ? 4 : 0);
}

static inline void np2a_test_translate(NP2ATestBanks *b, uint32_t *tr, int i486)
{
    const uint32_t tag = tr[6], data = tr[7];
    const unsigned set = (tag >> 12) & 7;
    NP2ATestTranslation *ways = b->translation[set];
    unsigned lru = b->tlru[set];
    if (!(tag & 1)) {
        unsigned way = (data >> 2) & 3;
        if (i486 && !(data & 16)) way = np2a_test_oldest(lru);
        ways[way].tag = tag & 0xfffffd40u; // linear, V, D, U, W
        ways[way].data = data & (i486 ? 0xfffffc00u : 0xfffff000u);
        b->tlru[set] = (uint8_t)np2a_test_used(lru, way);
        return;
    }
    // D/D#, U/U#, W/W# select the acceptable value of each bit.
    // A pair of ones selects both values on a 486, zeroes select none.
    // The 386 only defines the complementary encodings.
    for (unsigned way = 0; way < 4; ++way) {
        uint32_t t = ways[way].tag;
        if ((tag ^ t) & 0xfffff800u) continue;
        uint32_t match = (tag & t) | ((tag << 1) & ~t);
        if ((match & 0x540) != 0x540) continue;
        tr[7] = ways[way].data | 16 | (way << 2) | (i486 ? lru << 7 : 0);
        b->tlru[set] = (uint8_t)np2a_test_used(lru, way);
        return;
    }
    tr[7] = 0; // HT=0, other bits unspecified
}

static inline void np2a_test_invalidate(NP2ATestBanks *b, uint32_t linear, int all)
{
    unsigned first = all ? 0 : (linear >> 12) & 7;
    unsigned count = all ? 8 : 1;
    for (unsigned i = first; i < first + count; ++i) {
        for (unsigned j = 0; j < 4; ++j) {
            uint32_t *tag = &b->translation[i][j].tag;
            if (all || !((*tag ^ linear) & 0xfffff000u)) *tag &= ~0x800u;
        }
    }
}

static inline void np2a_test_flush_cache(NP2ATestBanks *b)
{
    // The data array and tag survive a test flush.
    for (unsigned i = 0; i < 128; ++i) {
        b->clru[i] = 0;
        for (unsigned j = 0; j < 4; ++j) b->line[i][j].tag &= ~0x400u;
    }
}

static inline void np2a_test_control(NP2ATestBanks *b, uint32_t *tr)
{
    // Original 8 KiB, four-way i486SX/DX. Not the IntelDX4 format.
    unsigned set = (tr[5] >> 4) & 127, way = (tr[5] >> 2) & 3;
    NP2ATestLine *line = b->line[set] + way;
    switch (tr[5] & 3) {
    case 0: return; // TR3 will transfer one of the four words.
    case 1:
        line->tag = tr[4] & 0xfffffc00u;
        memcpy(line->word, b->fill, sizeof(b->fill));
        break;
    case 2:
        tr[4] = line->tag | ((unsigned)b->clru[set] << 7);
        for (unsigned i = 0; i < 4; ++i)
            if (b->line[set][i].tag & 0x400) tr[4] |= 8u << i;
        memcpy(b->read, line->word, sizeof(b->read));
        break;
    case 3:
        np2a_test_flush_cache(b);
        return;
    }
    b->clru[set] = (uint8_t)np2a_test_used(b->clru[set], way);
}

static inline void np2a_test_write(NP2ATestBanks *b, uint32_t *tr, unsigned index,
                                   uint32_t value, int i486)
{
    tr[index] = value;
    if (index == 6) np2a_test_translate(b, tr, i486);
    if (index == 5) np2a_test_control(b, tr);
    if (index == 3 && !(tr[5] & 3)) b->fill[(tr[5] >> 2) & 3] = value;
}
static inline uint32_t np2a_test_read(const NP2ATestBanks *b, uint32_t *tr, unsigned index)
{
    if (index == 3 && !(tr[5] & 3)) tr[3] = b->read[(tr[5] >> 2) & 3];
    return tr[index];
}
#endif
