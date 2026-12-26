/* Verify actual NP2kai and NP21/W packed shift handlers.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned UINT;
typedef int16_t INT16;
typedef int32_t INT32;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef uint64_t UINT64;
typedef union { uint64_t q[2]; uint32_t d[4]; } Xmm;
typedef union { uint64_t q; struct { uint32_t lower, upper; } ul; } Mmx;
typedef struct { Xmm xmm_reg[8]; Mmx reg[8]; } Registers;
static Registers FPU_STAT;
static Xmm memory;
static unsigned cursor, bytes[2], cycles, reads, tags;
#define INLINE inline
#define CPU_MMXWORKCLOCK cycles++
#define CPU_SSE2WORKCLOCK cycles++
#define MMX_check_NM_EXCEPTION() ((void)0)
#define SSE2_check_NM_EXCEPTION() ((void)0)
#define MMX_setTag() tags++
#define SSE2_setTag() ((void)0)
#define TRACEOUT(...) ((void)0)
#define EXCEPTION(...) assert(0)
#define GET_MODRM_PCBYTE(to) do { assert(cursor < 2); (to) = bytes[cursor++]; } while (0)
#define calc_ea_dst(op) ((void)(op), 0U)
#define cpu_vmemoryread_d(seg, addr) (reads++, memory.d[(addr) / 4])
#define cpu_vmemoryread_q(seg, addr) (reads++, memory.q[(addr) / 8])
#include "before.inc"
#include "after.inc"

enum { RIGHT, SIGNED_RIGHT, LEFT };
enum { REG, MEM, SAME, IMM };
typedef void (*Handler)(void);
#define BANK(name) {name##PSRLW, name##PSRAW, name##PSLLW, name##PSRLD, name##PSRAD, name##PSLLD, \
                    name##PSRLQ, NULL, name##PSLLQ}
static const Handler shifts[2][9] = {BANK(MMX_), BANK(SSE2_)};
static const Handler immediate[2][3] = {
    {MMX_PSxxW_imm8, MMX_PSxxD_imm8, MMX_PSxxQ_imm8},
    {SSE2_PSxxWimm, SSE2_PSxxDimm, SSE2_PSxxQimm}
};
static const Handler original[9] = BANK(before_SSE2_);

// One bit at a time. Adjacent elements never contribute a bit, and
// the sign bit keeps its initial value even for a very large count.
static uint64_t reference(uint64_t word, unsigned width, unsigned op, uint64_t count)
{
    uint64_t mask = UINT64_MAX >> (64 - width), result = 0;
    for (unsigned bit = 0; bit < 64; bit += width) {
        uint64_t lane = word >> bit & mask;
        for (unsigned n = 0; n < width && n < count; ++n) {
            if (op == LEFT) lane = (lane << 1) & mask;
            else lane = (lane >> 1) | (op == SIGNED_RIGHT ? lane & (UINT64_C(1) << (width - 1)) : 0);
        }
        result |= lane << bit;
    }
    return result;
}

static unsigned checks;
static int exercise(unsigned xmm, unsigned index, unsigned dst, unsigned mode,
                    uint64_t count, uint64_t high, int old)
{
    unsigned src = mode == SAME ? dst : dst ^ 7;
    unsigned width = 16u << (index / 3), op = index % 3;
    Handler fn = old ? original[index] : shifts[xmm][index];
    memory = (Xmm){.q = {count, high}};
    memset(&FPU_STAT, 0xa5, sizeof FPU_STAT);
    if (xmm) {
        FPU_STAT.xmm_reg[dst] = (Xmm){.q = {UINT64_C(0x8000ffff7ffebf24), UINT64_C(0x34568abc81230145)}};
        if (mode == REG || mode == SAME) FPU_STAT.xmm_reg[src] = memory;
    } else {
        FPU_STAT.reg[dst].q = UINT64_C(0x8000ffff7ffebf24);
        if (mode == REG || mode == SAME) FPU_STAT.reg[src].q = count;
    }
    if (mode == IMM) {
        fn = immediate[xmm][index / 3];
        bytes[0] = 0xc0 | ((2 + 2 * op) << 3) | dst;
        bytes[1] = (unsigned)count;
    } else bytes[0] = (dst << 3) | (mode == MEM ? 0 : (0xc0 | src));

    Registers want = FPU_STAT;
    if (xmm) {
        for (unsigned i = 0; i < 2; i++) {
            uint64_t *q = &want.xmm_reg[dst].q[i];
            *q = reference(*q, width, op, count);
        }
    } else want.reg[dst].q = reference(want.reg[dst].q, width, op, count);
    cursor = cycles = reads = tags = 0;
    fn();
    assert(cycles == 1 && cursor == 1 + (mode == IMM) && tags == !xmm);
    assert(reads == (mode == MEM ? 2u : 0u));
    assert(memory.q[0] == count && memory.q[1] == high);
    int wrong = memcmp(&FPU_STAT, &want, sizeof want) != 0;
    if (!old) {
        assert(!wrong);
        checks++;
    }
    return wrong;
}

int main(void)
{
    // For the old code use only defined C shifts. A count of one
    // separately exposes missing lanes and the use of bits 127:64.
    unsigned lost = 0, upper = 0;
    for (unsigned dst = 0; dst < 8; ++dst) {
        for (unsigned mode = REG; mode <= MEM; ++mode) {
            lost += exercise(1, 4, dst, mode, 1, 0, 1);
            for (unsigned i = 0; i < 9; ++i) if (i % 3 != SIGNED_RIGHT)
                upper += exercise(1, i, dst, mode, 1, UINT64_MAX, 1);
        }
    }
    printf("Before: PSRAD upper lanes %u/16 wrong, count from bits 127:64 %u/96 wrong\n", lost, upper);
    assert(lost == 16 && upper == 96);
    for (unsigned xmm = 0; xmm <= 1; ++xmm)
    for (unsigned dst = 0; dst < 8; ++dst)
    for (unsigned i = 0; i < 9; ++i) if (shifts[xmm][i]) {
        for (unsigned n = 0; n <= 255; ++n) {
            exercise(xmm, i, dst, IMM, n, 0, 0);
            for (unsigned mode = REG; mode <= SAME; ++mode) {
                exercise(xmm, i, dst, mode, n, 0, 0);
                if (xmm) exercise(xmm, i, dst, mode, n, UINT64_MAX, 0);
            }
        }
        for (unsigned mode = REG; mode <= SAME; ++mode) {
            exercise(xmm, i, dst, mode, UINT64_C(1) << 32, 0, 0);
            exercise(xmm, i, dst, mode, UINT64_MAX, 1, 0);
        }
    }
    printf("After: %u packed shifts exact, including memory and aliased registers\n", checks);
    return 0;
}
