// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Locked operations run on the sole owner of the PC-98 memory bus.
// Host workers have joined before we enter, so no CPU can observe a
// partial exchange. A guest LOCK is never part of a concurrent job.
#include "machine.h"
#include "trace.h"
#include "runtime.h"
#include <io/iocore.h>
#include <stdatomic.h>

// Recognize an idempotent acquire attempt in a contended test-and-set
// loop. Check the actual value, locked width, effective address and back
// edge. Count only whole iterations in this CPU's current time slice.
// The first successful acquire and the last partial iteration take the
// ordinary path. Portable execution remains the instruction-level oracle.
bool rs_spin(const RSBlock *b, uint32_t pc, const uint8_t *code)
{
    const RSOp *mov = b->op, *x = mov + 1, *test = mov + 2, *jump = mov + 3;
    unsigned r = mov->dst, w = mov->width;
    if (mov->kind != RS_MOV || mov->src != RS_IMM || r >= 8 || !mov->imm ||
        x->extra != RS_XCHG || x->src != r || x->width != w ||
        test->kind != RS_TEST || test->width != w || test->dst != r || test->src != r ||
        jump->kind != RS_JCC || jump->cc != 5 || jump->imm + b->size != 0 ||
        mov->rep || test->rep || jump->rep || ((jump->mode ^ b->mode) & RS_OP32) ||
        !CPU_STAT_PM || CPU_STAT_VM86 || CPU_TRAP || CPU_STAT_BP || CPU_STAT_BP_EVENT ||
        dmac.working) return false;
    unsigned reg = w == 1 ? r & 3 : r;
    if (reg == x->base || reg == x->index) return false;
    int cost = mov->cycles + x->cycles + test->cycles + rs_branch_cost(jump);
    if (CPU_REMCLOCK < cost * 2) return false;
    uint32_t offset = rs_offset(x);
    uint32_t addr = CPU_STAT_SREGBASE(x->seg) + offset, last;
    if ((addr & CPU_PAGE_MASK) > CPU_PAGE_SIZE - w || (addr & CPU_PAGE_MASK) == 0x457 ||
        !rs_segment_span(x->seg, true, offset, w, &last)) return false;
    uint8_t *p = cpu_rep_page(addr, true);
    if (!p || (uintptr_t)p - (uintptr_t)code < b->size ||
        (uintptr_t)code - (uintptr_t)p < w) return false;
    atomic_thread_fence(memory_order_seq_cst);
    if (rs_read(p, w) != mov->imm) return false;
    rs_write(p, w, mov->imm);
    atomic_thread_fence(memory_order_seq_cst);
    int count = CPU_REMCLOCK / cost;
    RSFlags f = {CPU_FLAGL, CPU_OV};
    rs_alu(RS_TEST, w, mov->imm, mov->imm, &f);
    rs_put(r, w, mov->imm);
    CPU_FLAGL = (uint8_t)f.low;
    CPU_OV = f.ov;
    CPU_PREV_EIP = pc + b->size - jump->len;
    rs_set_context(jump, true);
    CPU_WORKCLOCK(count * cost);
    rs_runtime.spins += count;
    return true;
}
