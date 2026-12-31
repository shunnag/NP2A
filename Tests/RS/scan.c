// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// In particular, bytewise inequality is not word/dword inequality in a
// REPNE loop. Vary the location of one equal (or unequal) element and
// leave just one byte different within every other unequal element.
#include "scan.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t state = 0xd17716a3u;
static uint32_t random_value(void)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

int main(void)
{
    unsigned samples = 0;
    for (unsigned w = 1; w <= 4; w *= 2) {
        for (unsigned count = 1; count <= 128; ++count) {
            for (unsigned mode = 0; mode < 16; ++mode) {
                bool reverse = mode & 1, equal = mode & 2, is_scan = mode & 4;
                unsigned extra = (mode & 8) ? random_value() % 16 : 0;
                unsigned bytes = count * w;
                uint8_t *a = malloc(bytes + extra);
                uint8_t *b = malloc(bytes + extra);
                assert(a && b);
                // Alternate placing the first or last byte against an
                // allocation boundary to catch reverse and forward reads.
                uint8_t *p = a + (reverse ? 0 : extra);
                uint8_t *q = b + (reverse ? extra : 0);
                uint32_t needle = random_value();
                for (unsigned i = 0; i < count; ++i) {
                    uint32_t value = is_scan ? needle : random_value();
                    memcpy(p + i*w, &value, w);
                    memcpy(q + i*w, &value, w);
                    if (!equal) p[i*w + i%w] ^= 0x40;
                }
                unsigned start = reverse ? bytes - w : 0;
                for (unsigned at = 0; at <= count; ++at) {
                    unsigned pos = at < count ? (reverse ? count - at - 1 : at) : 0;
                    unsigned index = pos * w + pos % w;
                    if (at < count) p[index] ^= 0x40;
                    unsigned got = rs_skip(p + start, is_scan ? NULL : q + start,
                                           count, w, needle, equal, reverse);
                    assert(got == (at < count ? at : count - 1));
                    if (at < count) p[index] ^= 0x40;
                    ++samples;
                }
                free(a);
                free(b);
            }
        }
    }
    printf("RS comparison spans (%u) OK\n", samples);
}
