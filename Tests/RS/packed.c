// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Run unchanged portable arithmetic against two independent backends.
// Only this test has an optional x86_64 slice, never the application.
#include "trace.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static const unsigned ops[] = {
    0x60, 0x61, 0x62, 0x64, 0x65, 0x66, 0x68, 0x69, 0x6a, 0x6c,
    0x6d, 0x6f, 0x74, 0x75, 0x76, 0x7f, 0xd4, 0xd5, 0xd8, 0xd9,
    0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf, 0xe0, 0xe3, 0xe4, 0xe5,
    0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf5, 0xf8,
    0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe,
};
static uint32_t seed = 0x7fece001;
static uint32_t draw(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

#if defined(__x86_64__)
static void actual(unsigned op, unsigned width, RSVector *x, RSVector y, bool same)
{
    // Select literal ModR/M, never assemble bytes obtained from a disk.
    // MOVQ/MOVDQA with opcode 7f has the direction bit reversed.
    if (same) y = *x;
#define X86(OP, MODRM) do { \
    if (width == 16) { \
        __asm__ volatile("movdqu %0, %%xmm0\nmovdqu %1, %%xmm1\n" \
                         ".byte 0x66,0x0f," #OP "," #MODRM "\nmovdqu %%xmm0, %0" \
                         : "+m"(*x) : "m"(y) : "xmm0", "xmm1"); \
    } else { \
        __asm__ volatile("movq %0, %%mm0\nmovq %1, %%mm1\n" \
                         ".byte 0x0f," #OP "," #MODRM "\nmovq %%mm0, %0\nemms" \
                         : "+m"(*x) : "m"(y) : "mm0", "mm1"); \
    } \
} while (0)
#define TEST(OP) case OP: \
    if (same) X86(OP, 0xc0); \
    else if (OP == 0x7f) X86(OP, 0xc8); \
    else X86(OP, 0xc1); \
    break;
    switch (op) {
    TEST(0x60) TEST(0x61) TEST(0x62) TEST(0x64) TEST(0x65) TEST(0x66)
    TEST(0x68) TEST(0x69) TEST(0x6a) TEST(0x6c) TEST(0x6d) TEST(0x6f)
    TEST(0x74) TEST(0x75) TEST(0x76) TEST(0x7f) TEST(0xd4) TEST(0xd5)
    TEST(0xd8) TEST(0xd9) TEST(0xda) TEST(0xdb) TEST(0xdc) TEST(0xdd)
    TEST(0xde) TEST(0xdf) TEST(0xe0) TEST(0xe3) TEST(0xe4) TEST(0xe5)
    TEST(0xe8) TEST(0xe9) TEST(0xea) TEST(0xeb) TEST(0xec) TEST(0xed)
    TEST(0xee) TEST(0xef) TEST(0xf5) TEST(0xf8) TEST(0xf9) TEST(0xfa)
    TEST(0xfb) TEST(0xfc) TEST(0xfd) TEST(0xfe)
    default: abort();
    }
#undef TEST
#undef X86
}
#endif

int main(int argc, char **argv)
{
    unsigned samples = argc == 2 ? (unsigned)strtoul(argv[1], NULL, 10) : 4096;
    if (!samples || samples > 1000000) return 2;
    unsigned count = 0;
    for (size_t i = 0; i < sizeof(ops) / sizeof(*ops); i++)
    for (unsigned width = 8; width <= 16; width += 8)
    for (unsigned same = 0; same < 2; ++same) {
        unsigned op = ops[i];
        if (width == 8 && (op == 0x6c || op == 0x6d)) continue;
        uint8_t code[] = {0x66, 0x0f, op, same ? 0xc0 : op == 0x7f ? 0xc8 : 0xc1, 0xeb, 0};
        unsigned offset = width == 8;
        RSOp decoded;
        assert(rs_decode(&decoded, code + offset, sizeof(code) - offset, 3) == 4 - offset);
        assert(decoded.kind == RS_PACK && decoded.width == width && !decoded.dst &&
               decoded.src == 1 - same);
#if defined(__aarch64__)
        RSBlock block = {0};
        RSCode out;
        rs_decode_block(&block, code + offset, sizeof(code) - offset, 3);
        assert(block.count == 2 && rs_lower(&block, &out));
        assert(block.plan.bank == width);
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
#endif
        for (unsigned j = 0; j < samples; ++j) {
            RSVector x, y;
            for (unsigned k = 0; k < 16; ++k) {
                x.lane[k] = draw() >> 24;
                y.lane[k] = draw() >> 24;
                if (j < 4) {
                    uint8_t edge[] = {0x00,0xff,0x7f,0x80};
                    x.lane[k] = edge[j];
                    y.lane[k] = edge[(k + j) & 3];
                }
                if (j == 4) x.lane[k] = y.lane[k] = (k & 1) ? 0x80 : 0;
            }
            RSVector expected = x;
            rs_packed_apply(&decoded, &expected, same ? &expected : &y);
#if defined(__aarch64__)
            RSFrame f = {.budget = 9};
            f.vectors[0] = x;
            f.vectors[1] = y;
            uint64_t before, after;
            __asm__ volatile("mrs %0, fpsr" : "=r"(before));
            run(&f);
            __asm__ volatile("mrs %0, fpsr" : "=r"(after));
            assert(before == after && f.taken && f.iterations == 1 && !f.budget);
            assert(!memcmp(&f.vectors[1], &y, sizeof(y)));
            x = f.vectors[0];
#elif defined(__x86_64__)
            actual(op, width, &x, y, same);
#else
#error Unsupported test architecture
#endif
            if (memcmp(&x, &expected, sizeof(x))) {
                fprintf(stderr, "opcode %02x width %u alias %u sample %u\n", op, width, same, j);
                return 1;
            }
            count++;
        }
    }
    printf("Packed integer arithmetic: %u cases OK\n", count);
    return 0;
}
