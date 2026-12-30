// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Independent C answer generator or an optional x86 host measurement.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct { _Alignas(16) uint32_t v[12]; } State;

static uint32_t rotate(uint32_t v, unsigned n)
{
    return (v << n) | (v >> (32 - n));
}

#if defined(HOST_X86)
extern void run_x86(State *, uint32_t);
#else
static void reference(State *s, unsigned groups, const char *name)
{
    unsigned n = groups * 65536u;
    uint32_t *mem = s->v + 4;
    uint32_t a = mem[0], b = mem[1], d = mem[2], result = mem[3];
    if (!strcmp(name, "integer")) {
        while (n--) {
            a += b;
            d = rotate(d ^ a, 5);
            result += d;
            b = rotate(b ^ result, 29);
            a -= result;
            d ^= b;
            b += 0x13579bdf;
            a ^= 0x98210531;
        }
    } else if (!strcmp(name, "ram")) {
        while (n--) {
            mem[0] += a;
            d = rotate(d ^ mem[0], 7);
            b = mem[1] + d;
            mem[2] = b;
            a = rotate(a, 21) ^ b;
            mem[1] += a;
            mem[3] = d;
        }
    } else if (!strcmp(name, "graph") || !strcmp(name, "tree")) {
        while (n--) {
            a = (a + b) ^ d;
            if (a >> 31) {
                d += 0x8a3e72d1u;
                result += a + (d < 0x8a3e72d1u);
                b ^= d;
                a += result + (b < 0x32cdd351u);
                b -= 0x32cdd351u;
            } else {
                d ^= a;
                b += 4*d + 147;
                result += b;
                a ^= result;
            }
            d += a;
            b ^= result;
        }
        if (!strcmp(name, "tree")) {
            mem[1] = b;
            mem[2] = d;
        }
    } else if (!strcmp(name, "table")) {
        while (n--) {
            a += 0x17860598;
            mem[0] ^= a;
            b = 0x42 + mem[0];
            mem[2] ^= b;
            a = rotate(a, 29);
        }
    } else if (!strcmp(name, "stream")) {
        uint32_t page[1024];
        for (unsigned j = 0; j < 1024; ++j) page[j] = a;
        result = 0;
        while (n--) {
            uint32_t previous = page[result];
            a = rotate(a + previous, 5);
            uint32_t tmp = previous ^ b;
            b ^= a;
            d = page[result] = tmp + b;
            result = (result + 37) & 1023;
        }
        memcpy(mem, page, 4 * sizeof(*page));
    } else if (!strcmp(name, "sparse")) {
        while (n--) {
            a += mem[0];
            b += a;
            mem[1] ^= b;
            a = rotate(a, 29);
        }
    } else if (!strcmp(name, "branch")) {
        while (n--) {
            a = a * 1664525u + 1013904223u;
            if ((int32_t)a < 0) {
                d ^= a;
                result += d;
            }
            if ((int32_t)b < (int32_t)a) b = a;
            d = rotate(d, 25);
        }
    } else if (!strcmp(name, "dot")) {
        uint32_t key[4];
        memcpy(key, mem, sizeof(key));
        while (n--) {
            uint32_t sum = 0, bits;
            for (unsigned i = 0; i < 4; ++i) {
                mem[i] += key[i];
                uint32_t q = 512 + ((mem[i] >> 14) & 511);
                sum += q * q;
            }
            float norm2 = (float)sum * 0x1p-18f;
            memcpy(&bits, &norm2, sizeof(bits));
            for (unsigned i = 0; i < 4; ++i) {
                s->v[i+8] += bits;
                mem[i] ^= bits;
            }
        }
    } else if (!strcmp(name, "fp-stream")) {
        // Recreate every input from the job ID and its lane index.
        // The four square roots and additions each round separately.
        uint32_t first = rotate(a, 19);
        float accum[4] = {0};
        for (unsigned i = 0; i < 4; ++i) mem[i] = first + 0x5003u * i;
        for (unsigned j = 0; j < n; ++j) {
            for (unsigned i = 0; i < 4; ++i) {
                uint32_t bits = first + 0x5003u * (4 * (j & 255) + i);
                float value;
                memcpy(&value, &bits, sizeof(value));
                for (unsigned k = 0; k < 4; ++k) {
                    value = sqrtf(value);
                    accum[i] += value;
                }
            }
        }
        result = 0;
        memcpy(s->v + 8, accum, sizeof(accum));
    } else if (!strcmp(name, "floating") || !strcmp(name, "lanes")) {
        uint32_t key[4];
        float accum[4] = {0};
        memcpy(key, mem, sizeof(key));
        while (n--) {
            for (unsigned i = 0; i < 4; ++i) {
                mem[i] += key[i];
                uint32_t bits = (mem[i] & 0x007fffffu) | 0x3f800000u;
                float value;
                memcpy(&value, &bits, sizeof(value));
                accum[i] = sqrtf(accum[i] * 0.5f + value);
                memcpy(&bits, &accum[i], sizeof(bits));
                mem[i] ^= bits;
            }
        }
        memcpy(s->v + 8, accum, sizeof(accum));
    } else if (!strcmp(name, "shuffle")) {
        uint32_t key[4], u[4], v[4];
        memcpy(key, mem, sizeof(key));
        const uint8_t *index = (const uint8_t *)key;
        while (n--) {
            for (unsigned i = 0; i < 4; i++) u[i] = mem[i] + key[i];
            for (unsigned i = 0; i < 16; i++)
                ((uint8_t *)v)[i] = index[i] & 128 ? 0 : ((uint8_t *)u)[index[i] & 15];
            for (unsigned i = 0; i < 4; i++) {
                s->v[8+i] += key[i];
                mem[i] += (v[i] ^ s->v[8+i]) * key[i];
                s->v[8+i] += mem[i];
            }
        }
    } else if (!strcmp(name, "pixels")) {
        unsigned char *pixel = (unsigned char *)mem;
        unsigned char *accum = (unsigned char *)(s->v + 8);
        unsigned char pattern[16];
        memcpy(pattern, pixel, sizeof(pattern));
        while (n--) {
            for (unsigned i = 0; i < 16; ++i) {
                unsigned char x = (unsigned char)(pixel[i] + pattern[i]) ^ accum[i];
                pixel[i] = (unsigned char)((x + pixel[i] + 1) / 2);
                accum[i] += pixel[i];
            }
        }
    } else abort();
    s->v[0] = a;
    s->v[1] = b;
    s->v[2] = d;
    s->v[3] = result;
}
#endif

int main(int argc, char **argv)
{
    if (argc != 3 && argc != 4) return 2;
    unsigned groups = (unsigned)atoi(argv[2]);
    if (groups < 1 || groups > 65534) return 2;
    State s = {{0x139ac574, 0x9bb80395, 0x681dbb27, 0x52685201}};
    if (argc == 4) s.v[0] += (unsigned)atoi(argv[3]);
    memcpy(&s.v[4], s.v, 16);
    unsigned count = strcmp(argv[1], "pixels") && strcmp(argv[1], "shuffle") &&
                     strcmp(argv[1], "floating") && strcmp(argv[1], "lanes") && strcmp(argv[1], "dot") &&
                     strcmp(argv[1], "fp-stream") ? 8 : 12;
    uint64_t elapsed = 0;
#if defined(HOST_X86)
    run_x86(&s, 1);
    uint64_t start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
    run_x86(&s, groups);
    elapsed = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - start;
#else
    reference(&s, groups + 1, argv[1]);
#endif
    uint32_t checksum = 0x98210198;
    for (unsigned i = 0; i < count; ++i) checksum = rotate(checksum, 5) ^ s.v[i];
    printf("%llu %08x", (unsigned long long)elapsed, checksum);
    for (unsigned i = 0; i < count; ++i) printf(" %08x", s.v[i]);
    puts("");
    return 0;
}
