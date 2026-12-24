// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_PIXEL_LOOP_H
#define NP2A_RS_PIXEL_LOOP_H
#include "machine.h"
#include "trace.h"
#include "runtime.h"
#include "rs_mp.h"
#include "boost.h"
#include <io/iocore.h>

// A counted dword copy on the bus owner. This is gated by the live
// decoded operands, never by a driver name, address or code signature.
// Stay on the same pair of pages. Only the MP scheduler may extend
// the slice, and only through an iteration known to reach its store.
static bool pixel_loop(const RSBlock *b, uint32_t pc)
{
    if (b->count != 6) return false;
    const RSOp *load = b->op, *store = load + 2, *dec = load + 4, *br = load + 5;
    const unsigned src = load->base, dst = store->base, tmp = load->dst, counter = dec->dst;
    if (load->opcode != 0x8b || store->opcode != 0x89 ||
        load->kind != RS_MOV || store->kind != RS_MOV ||
        load->src != RS_MEM || store->dst != RS_MEM || store->src != tmp ||
        src >= 8 || dst >= 8 || tmp >= 8 || counter >= 8 ||
        src == dst || src == tmp || dst == tmp ||
        counter == src || counter == dst || counter == tmp ||
        load->seg != RS_DS || store->seg != RS_DS ||
        load->index != RS_NONE || store->index != RS_NONE || load->disp || store->disp ||
        dec->kind != RS_DEC || br->kind != RS_JCC || br->cc != 5 || br->imm + b->size ||
        b->mode != (RS_OP32 | RS_AS32)) return false;
    for (unsigned i = 1; i <= 3; i += 2) {
        const RSOp *add = load + i;
        if (add->kind != RS_ADD || add->src != RS_IMM || add->imm != 4 ||
            add->dst != add[-1].base) return false;
    }
    unsigned taken = rs_branch_cost(br), cost = taken;
    for (unsigned i = 0; i < 6; ++i) {
        const RSOp *op = load + i;
        if (op->head != 1 || op->mode != b->mode || op->width != 4) return false;
        // The Xe10 aperture is a device. A single MOV [r],r reaches
        // MOV_EdGd on the bus, even if ordinary RAM issues in one cycle.
        if (op != br) cost += op == store ? 3 : op->cycles;
    }
    if (!rs_modern() || CPU_REMCLOCK < (int)cost || CPU_TRAP || CPU_STAT_BP ||
        CPU_RESETREQ || (CPU_EFLAG & (T_FLAG | RF_FLAG)) ||
        CPU_STAT_BP_EVENT || dmac.working || rs_boost.shift ||
        !CPU_STAT_PM || CPU_STAT_VM86 || !CPU_STAT_PAGING ||
        CPU_STAT_USER_MODE != (CPU_STAT_CPL == 3 ? CPU_PAGE_USER_MODE : 0) ||
        rs_flat_permissions(&CPU_STATSAVE.cpu_stat, RS_DS) != (RS_DATA_R | RS_DATA_W))
        return false;

    uint32_t from = rs_get(src, 4), to = rs_get(dst, 4), count = rs_get(counter, 4), last;
    unsigned n = (unsigned)CPU_REMCLOCK / cost;
    unsigned readable = (CPU_PAGE_SIZE - (from & CPU_PAGE_MASK)) / 4;
    unsigned writable = (CPU_PAGE_SIZE - (to & CPU_PAGE_MASK)) / 4;
    unsigned limit = readable < writable ? readable : writable;
    if (n > limit) n = limit;
    if (n > count) n = count;
    if (!n) return false;
    if (limit >= count) limit = count - 1;
    unsigned excess = 0;
    unsigned tail = cost - load->cycles - load[1].cycles;
    uint32_t combined = rs_mp_count == 2 && limit > n ?
        rs_mp_pixel_copy(from, to, limit, cost, tail, &last, &excess) : 0;
    if (combined) n = combined;
    else if (!cpu_rs_pixels(from, to, n * 4, &last)) return false;

    // The budget ends inside the last issued instruction. A combined
    // copy always reaches its last store, but its ADD, DEC and JNZ may
    // belong to the next slice. Retire only the issued prefix.
    unsigned cycles = n * cost;
    uint32_t next = pc + b->size;
    const RSOp *end = br;
    for (unsigned c = taken; end > store && excess >= c; c = end->cycles) {
        excess -= c;
        cycles -= c;
        next -= end->len;
        --end;
    }

    // The source ADD sets flags until the destination ADD. DEC then
    // preserves carry from the latter. Neither MOV changes flags.
    RSFlags f = {CPU_FLAGL, CPU_OV};
    rs_alu(RS_ADD, 4, (end == store ? from : to) + (n - 1) * 4, 4, &f);
    if (end >= dec) rs_alu(RS_DEC, 4, count - n + 1, 0, &f);
    rs_put(tmp, 4, last);
    rs_put(src, 4, from + n * 4);
    rs_put(dst, 4, to + (n - (end == store)) * 4);
    rs_put(counter, 4, count - n + (end < dec));
    CPU_FLAGL = (uint8_t)f.low;
    CPU_OV = f.ov;
    CPU_PREV_EIP = next - end->len;
    CPU_EIP = end == br && n != count ? pc : next;
    rs_set_context(end, true);
    CPU_WORKCLOCK(cycles - (n == count ? taken - br->cycles : 0));
    rs_runtime.scalar += n * 6 - (br - end);
    return true;
}

#endif
