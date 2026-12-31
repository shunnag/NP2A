/* MesaFX must fit both uploads before it selects hardware drawing.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>

typedef int GLboolean;
enum { GL_FALSE, GL_TRUE, SLOTS = 12 };
typedef struct MemRange {
    struct MemRange *next;
    unsigned startAddr, endAddr;
} MemRange;
#include "../../../../Guest/Windows2000/OpenGL/texuma.inc"

// Independent reference: allocate and mark a run in a bitmap.
static int take(unsigned *available, unsigned size)
{
    for (unsigned pos = 0; pos + size <= SLOTS; ++pos) {
        unsigned mask = ((1u << size) - 1u) << pos;
        if ((*available & mask) == mask) {
            *available &= ~mask;
            return 1;
        }
    }
    return 0;
}

int main(void)
{
    unsigned cases = 0;
    for (unsigned freeBits = 0; freeBits < (1u << SLOTS); ++freeBits) {
        MemRange runs[SLOTS];
        unsigned count = 0;
        for (unsigned i = 0; i < SLOTS;) {
            if (!(freeBits & (1u << i))) {
                ++i;
                continue;
            }
            unsigned start = i++;
            while (i < SLOTS && (freeBits & (1u << i))) ++i;
            runs[count] = (MemRange){NULL, start, i};
            if (count) runs[count - 1].next = &runs[count];
            ++count;
        }
        // Zero-sized requests stand for textures already resident.
        for (unsigned a = 0; a <= SLOTS + 1; ++a)
            for (unsigned b = 0; b <= SLOTS + 1; ++b) {
                unsigned copy = freeBits;
                int fits = take(&copy, a) && take(&copy, b);
                assert(rs_uma_room(count ? runs : NULL, a, b) == fits);
                ++cases;
            }
    }
    printf("MesaFX UMA: %u pairs and gap layouts OK\n", cases);
    return 0;
}
