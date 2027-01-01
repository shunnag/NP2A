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
    // 0x1xx denotes the three-byte 0f 38 xx map.
    0x100, 0x101, 0x102, 0x103, 0x104, 0x105, 0x106, 0x107, 0x108, 0x109,
    0x10a, 0x10b, 0x11c, 0x11d, 0x11e, 0x128, 0x129, 0x12b, 0x137, 0x138,
    0x139, 0x13a, 0x13b, 0x13c, 0x13d, 0x13e, 0x13f, 0x140, 0x141,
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
#define X38(OP, MODRM) do { \
    if (width == 16) { \
        __asm__ volatile("movdqu %0, %%xmm0\nmovdqu %1, %%xmm1\n" \
                         ".byte 0x66,0x0f,0x38," #OP "," #MODRM "\nmovdqu %%xmm0, %0" \
                         : "+m"(*x) : "m"(y) : "xmm0", "xmm1"); \
    } else { \
        __asm__ volatile("movq %0, %%mm0\nmovq %1, %%mm1\n" \
                         ".byte 0x0f,0x38," #OP "," #MODRM "\nmovq %%mm0, %0\nemms" \
                         : "+m"(*x) : "m"(y) : "mm0", "mm1"); \
    } \
} while (0)
#define TEST38(OP) case 0x100 + OP: \
    if (same) X38(OP, 0xc0); \
    else X38(OP, 0xc1); \
    break;
    switch (op) {
    TEST38(0x00) TEST38(0x01) TEST38(0x02) TEST38(0x03) TEST38(0x04)
    TEST38(0x05) TEST38(0x06) TEST38(0x07) TEST38(0x08) TEST38(0x09)
    TEST38(0x0a) TEST38(0x0b) TEST38(0x1c) TEST38(0x1d) TEST38(0x1e)
    TEST38(0x28) TEST38(0x29) TEST38(0x2b) TEST38(0x37) TEST38(0x38)
    TEST38(0x39) TEST38(0x3a) TEST38(0x3b) TEST38(0x3c) TEST38(0x3d)
    TEST38(0x3e) TEST38(0x3f) TEST38(0x40) TEST38(0x41)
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
#undef TEST38
#undef X38
}
#endif

#if defined(__aarch64__)
// Different virtual windows, repeated loads from the same physical
// data and a store back to the first operand. The last subcase forces
// a partial alias that must leave the entire frame uncommitted.
static unsigned cached_vectors(unsigned op, unsigned width)
{
    if (op == 0x7f) return 0;
    uint8_t bytes[24];
    unsigned n = 0;
    for (unsigned i = 0; i < 3; ++i) {
        if (width == 16) bytes[n++] = 0x66;
        bytes[n++] = 0x0f;
        if (i == 1 && op >= 0x100) bytes[n++] = 0x38;
        bytes[n++] = i == 0 ? 0x6f : i == 1 ? op : 0x7f;
        bytes[n++] = i == 1 ? 0x43 : 0x03;
        if (i == 1) bytes[n++] = width;
    }
    bytes[n++] = 0x49;
    bytes[n++] = 0x75;
    bytes[n] = 0u - (n + 1);
    RSBlock b = {0};
    RSCode out;
    rs_decode_block(&b, bytes, n+1, 3);
    assert(rs_lower(&b, &out) && b.plan.promoted && b.plan.bank == width);
    RSNative run = rs_host_publish(out.words, out.bytes);
    assert(run);
    for (unsigned i = 0; i < 1024; ++i) {
        RSFrame f = {.budget = 4096};
        uint8_t ram[64], want[64];
        for (unsigned j = 0; j < sizeof(ram); ++j) want[j] = ram[j] = draw();
        unsigned offset = draw() & 15;
        unsigned count = 1 + draw() % 32;
        bool alias = i % 7 == 0;
        f.r[RS_CX] = count;
        f.r[RS_BX] = offset;
        for (unsigned j = 0; j < 3; ++j)
            f.window[j] = rs_window((uintptr_t)ram - (j == 1 && alias ? 1 : 0), 0, 47);
        RSVector x = {0}, y = {0};
        memcpy(&x, want+offset, width);
        memcpy(&y, want+offset+width, width);
        if (!alias) {
            for (unsigned j = 0; j < count; ++j) rs_packed_apply(&b.op[1], &x, &y);
            memcpy(want+offset, &x, width);
        }
        run(&f);
        assert(!memcmp(ram, want, sizeof(ram)));
        if (alias) {
            assert(f.r[RS_CX] == count && !f.iterations && f.budget == 4096);
        } else {
            assert(!memcmp(&f.vectors[0], &x, width) && !f.r[RS_CX] && f.iterations == count);
        }
    }
    return 1024;
}

// Eight independent memory windows fit. An additional access, or an
// unsupported operation followed by another instruction, must stay at
// the next IP. A late guard also covers the earlier store in the prefix.
static void packed_prefix(void)
{
    for (unsigned tail = 0; tail < 2; ++tail) {
        unsigned n = tail ? 6 : RS_MAX_MEMORY;
        uint8_t code[RS_MAX_BYTES];
        for (unsigned i = 0; i <= n; ++i) {
            // movups [ebx], xmm1 / movups xmm0, [ebx + disp8]
            code[4*i] = 0x0f;
            code[4*i+1] = i ? 0x10 : 0x11;
            code[4*i+2] = i ? 0x43 : 0x4b;
            code[4*i+3] = (i % n) * 16;
        }
        code[4*n+4] = 0x41;
        if (tail) {
            code[4*n] = 0x50; // PUSH EAX
            code[4*n+1] = 0x41; // INC ECX
        }
        RSBlock b = {0};
        RSCode out;
        rs_decode_block(&b, code, 4*n + (tail ? 2 : 5), 3);
        assert(b.count == n + 2 && rs_lower(&b, &out));
        assert(b.plan.size == 4*n && b.plan.nmem == n && b.plan.count == n);
        assert(b.plan.xmm && !b.plan.loop && !b.plan.conditional);
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
        int cycles = 0;
        for (unsigned i = 0; i < n; ++i) cycles += b.op[i].cycles;
        for (unsigned fault = 0; fault <= n; ++fault) {
            int budget = b.plan.minimum;
            RSFrame f = {.budget = budget};
            RSVector mem[RS_MAX_MEMORY], want[RS_MAX_MEMORY];
            memset(&f.vectors[1], 0xe7, 16);
            for (unsigned i = 0; i < n; ++i) {
                memset(mem + i, 17 + i, 16);
                f.window[i] = rs_window((uintptr_t)mem, i * 16 + (fault == i), 0);
            }
            memcpy(want, mem, 16*n);
            if (fault == n) want[0] = f.vectors[1];
            run(&f);
            assert(!memcmp(want, mem, 16*n));
            assert(!f.taken && !f.r[RS_CX] && !f.r[RS_SP]);
            assert(f.iterations == (fault == n));
            assert(f.budget == (fault == n ? budget - cycles : budget));
            RSVector expected = fault == n ? mem[n - 1] : (RSVector){0};
            assert(!memcmp(&expected, f.vectors, 16));
        }
    }
}
#endif

#include "media-vectors.inc"
static void check_step(const RSOp *op, const RSVector *x, const RSVector *y, const RSVector *expected)
{
    // Unaligned input and output with sentinels, including the upper
    // half of a short MMX register. Also exercise an aliased register.
    uint8_t a[18] = {0xa5}, b[18] = {0x5a};
    a[17] = 0xa5;
    memcpy(a + 1, x, 16);
    memcpy(b + 1, y, 16);
#if defined(__aarch64__)
    uint64_t before, after;
    __asm__ volatile("mrs %0, fpsr" : "=r"(before));
#endif
    rs_packed_step(op, a + 1, x == y ? a + 1 : b + 1);
#if defined(__aarch64__)
    __asm__ volatile("mrs %0, fpsr" : "=r"(after));
    assert(before == after);
#endif
    assert(a[0] == 0xa5 && a[17] == 0xa5);
    assert(!memcmp(a + 1, expected, 16) && !memcmp(b + 1, y, 16));
}

#include "shuffle-vectors.inc"

static unsigned half_vectors(unsigned samples)
{
    for (unsigned high = 0; high <= 1; ++high)
    for (unsigned alias = 0; alias <= 1; ++alias) {
        uint8_t code[] = {0x0f,high ? 0x16 : 0x12,alias ? 0xc0 : 0xc1,0xeb,0};
        RSOp op;
        assert(rs_decode(&op, code, sizeof(code), 3) == 3 && op.kind == RS_PACK);
        assert(op.width == 16 && op.dst == 0 && op.src == 1-alias);
#if defined(__aarch64__)
        RSBlock b = {0};
        RSCode out;
        rs_decode_block(&b, code, sizeof(code), 3);
        assert(rs_lower(&b, &out) && b.plan.xmm && !b.plan.floating && b.plan.bank == 16);
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
#endif
        for (unsigned j = 0; j < samples; ++j) {
            RSVector x, y;
            for (unsigned i = 0; i < 16; ++i) {
                x.lane[i] = draw() >> 17;
                y.lane[i] = draw() >> 3;
            }
            RSVector expected = x;
            memcpy(expected.lane + 8 * high, (alias ? x : y).lane + 8 * !high, 8);
#if defined(__aarch64__)
            RSFrame f = {.budget = 9};
            f.vectors[0] = x;
            f.vectors[1] = y;
            run(&f);
            assert(f.taken && !memcmp(&f.vectors[1], &y, 16));
            x = f.vectors[0];
#elif defined(__x86_64__)
#define HALF_MOVE(inst) __asm__ volatile("movdqu %0, %%xmm0\nmovdqu %1, %%xmm1\n" \
    inst "\nmovdqu %%xmm0, %0" : "+m"(x) : "m"(y) : "xmm0", "xmm1")
            if (high) {
                if (alias) HALF_MOVE("movlhps %%xmm0, %%xmm0");
                else HALF_MOVE("movlhps %%xmm1, %%xmm0");
            } else {
                if (alias) HALF_MOVE("movhlps %%xmm0, %%xmm0");
                else HALF_MOVE("movhlps %%xmm1, %%xmm0");
            }
#undef HALF_MOVE
#endif
            assert(!memcmp(&x, &expected, 16));
        }
    }
    return 4 * samples;
}

#include "packed-immediate.inc"
#include "packed-transfer.inc"

int main(int argc, char **argv)
{
    immediate_vectors();
    transfer_vectors();
    unsigned samples = argc == 2 ? (unsigned)strtoul(argv[1], NULL, 10) : 4096;
    if (!samples || samples > 1000000) return 2;
    unsigned count = 0;
#if defined(__aarch64__)
    packed_prefix();
    unsigned cached = 0;
#endif
    for (size_t i = 0; i < sizeof(ops) / sizeof(*ops); i++)
    for (unsigned width = 8; width <= 16; width += 8)
    for (unsigned same = 0; same < 2; ++same) {
        unsigned op = ops[i];
        if (width == 8 && (op == 0x6c || op == 0x6d || op >= 0x128)) continue;
        uint8_t code[] = {0x66, 0x0f, 0x38, op, same ? 0xc0 : op == 0x7f ? 0xc8 : 0xc1, 0xeb, 0};
        unsigned offset = width == 8;
        if (op < 0x100) { code[1] = 0x66; code[2] = 0x0f; offset++; }
        RSOp decoded;
        assert(rs_decode(&decoded, code + offset, sizeof(code) - offset, 3) == 5 - offset);
        assert(decoded.kind == RS_PACK && decoded.width == width && !decoded.dst &&
               decoded.src == 1 - same);
#if defined(__aarch64__)
        if (!same) {
            uint32_t old = seed;
            cached += cached_vectors(op, width);
            seed = old;
        }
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
            check_step(&decoded, &x, same ? &x : &y, &expected);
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
#if defined(__aarch64__)
    printf("Promoted vectors: %u cases OK\n", cached);
#endif
    printf("Packed integer arithmetic: %u cases OK\n", count);
    printf("SSE4.1 media: %u cases OK\n", media_vectors(samples));
    printf("Immediate shuffles: %u cases OK\n", shuffle_vectors(samples));
    printf("MOVHLPS/MOVLHPS: %u cases OK\n", half_vectors(samples));
    return 0;
}
