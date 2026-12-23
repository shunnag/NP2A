/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Compile the operand readers and instruction bodies from each upstream.
 * Check raw bits, not floating-point equality. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned UINT;
typedef uint32_t UINT32;
typedef uint64_t UINT64;
typedef union { uint32_t d[4], ul32[4]; uint64_t q[2]; float f32[4]; } Xmm;
typedef Xmm SSEREG;
#define SSE_XMMREG(i) FPU_STAT.xmm_reg[i]
typedef struct { Xmm xmm_reg[8]; } Registers;
static Registers FPU_STAT;
static Xmm memory;
static unsigned cursor, bytes[2], reads, writes, cycles;
#define INLINE inline
#define SSE_check_NM_EXCEPTION() ((void)0)
#define SSE2_check_NM_EXCEPTION() ((void)0)
#define SSE_setTag() ((void)0)
#define SSE2_setTag() ((void)0)
#define CPU_SSEWORKCLOCK cycles++
#define CPU_SSE2WORKCLOCK cycles++
#define TRACEOUT(...) ((void)0)
#define GET_MODRM_PCBYTE(to) do { assert(cursor < 2); (to) = bytes[cursor++]; } while (0)
#define calc_ea_dst(op) ((void)(op), 0U)
#define cpu_vmemoryread_d(seg, addr) (reads++, memory.d[(addr) / 4])
#define cpu_vmemoryread_q(seg, addr) (reads++, memory.q[(addr) / 8])
#define cpu_vmemorywrite_d(seg, addr, value) do { writes++; memory.d[(addr) / 4] = (value); } while (0)
#include "before.inc"
#include "after.inc"

static void expected(Xmm *out, Xmm x, Xmm y, unsigned op, unsigned imm)
{
    if (!op) {
        *out = (Xmm){.d = {x.d[0], y.d[0], x.d[1], y.d[1]}};
    } else {
        *out = (Xmm){.q = {x.q[imm & 1], y.q[imm >> 1 & 1]}};
    }
}

static void scalar_moves(void)
{
    static void (*const moves[2][2])(void) = {
        {before_SSE_MOVSSmem2xmm, before_SSE_MOVSSxmm2mem},
        {SSE_MOVSSmem2xmm, SSE_MOVSSxmm2mem}
    };
    unsigned wrong = 0;
    for (unsigned store = 0; store <= 1; ++store)
    for (unsigned reg = 0; reg < 8; ++reg)
    for (unsigned rm = 0; rm <= 8; ++rm) {
        Registers start;
        for (unsigned r = 0; r < 8; ++r)
            start.xmm_reg[r] = (Xmm){.d = {0x7f800001 + r, 0x80000000, 1 + r, 0xffffffff}};
        Xmm initial = {.d = {0x80000000, 3, 2, 1}}, want_mem = initial;
        Registers want = start;
        if (rm == 8 && !store) want.xmm_reg[reg] = (Xmm){.d = {initial.d[0]}};
        else if (rm == 8) want_mem.d[0] = start.xmm_reg[reg].d[0];
        else want.xmm_reg[store ? rm : reg].d[0] = start.xmm_reg[store ? reg : rm].d[0];
        bytes[0] = (rm == 8 ? 0 : 0xc0 | rm) | (reg << 3);
        for (unsigned fixed = 0; fixed <= 1; ++fixed) {
            FPU_STAT = start;
            memory = initial;
            cursor = cycles = reads = writes = 0;
            moves[fixed][store]();
            assert(cursor == 1 && cycles == 1);
            assert(reads == (rm == 8 && !store) && writes == (rm == 8 && store));
            assert(!memcmp(&memory, &want_mem, sizeof(memory)));
            if (memcmp(&FPU_STAT, &want, sizeof(want))) {
                assert(!fixed && !store && rm < 8);
                wrong++;
            }
        }
    }
    assert(wrong == 64);
    printf("MOVSS %u failures before, none after (144 cases)\n", wrong);
}

int main(void)
{
    static void (*const instr[2][2])(void) = {
        {before_SSE_UNPCKLPS, before_SSE2_SHUFPD},
        {SSE_UNPCKLPS, SSE2_SHUFPD}
    };
    const uint32_t words[] = {
        0x80000000, 0x7f800015, 1, 0x7ff00000, 0, 0xff800000, 0x7fc00001, 0xfff00000,
        0x11223344, 0x99999999, 0x3f800000, 0x44556677, 0x40000000, 0x80000001, 9, 0x40080000
    };
    scalar_moves();
    unsigned total = 0, wrong[2] = {0};
    for (unsigned op = 0; op < 2; ++op)
    for (unsigned dst = 0; dst < 8; ++dst)
    for (unsigned src = 0; src <= 8; ++src)
    for (unsigned imm = 0; imm < (op ? 256U : 1U); ++imm) {
        Registers start;
        for (unsigned r = 0; r <= 8; ++r) {
            Xmm *p = r == 8 ? &memory : &start.xmm_reg[r];
            for (unsigned i = 0; i < 4; ++i) p->d[i] = words[(i + 3*r) % 16] ^ (r << 4);
        }
        Registers want = start;
        expected(&want.xmm_reg[dst], start.xmm_reg[dst],
                 src == 8 ? memory : start.xmm_reg[src], op, imm);
        bytes[0] = (src == 8 ? 0 : 0xc0 | src) | (dst << 3);
        bytes[1] = imm;
        for (unsigned fixed = 0; fixed <= 1; ++fixed) {
            FPU_STAT = start;
            cursor = reads = cycles = 0;
            instr[fixed][op]();
            assert(cursor == 1 + op && cycles == 1);
            assert(reads == (src == 8 ? (op ? 2U : 4U) : 0U));
            if (memcmp(&FPU_STAT, &want, sizeof(want))) {
                assert(!fixed && src == dst && (!op || (imm & 3) == 1));
                wrong[op]++;
            }
        }
        total++;
    }
    assert(wrong[0] == 8 && wrong[1] == 8 * 64);
    printf("UNPCKLPS %u, SHUFPD %u failures before, none after (%u cases)\n",
           wrong[0], wrong[1], total);
}
