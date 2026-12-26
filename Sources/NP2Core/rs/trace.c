// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Plan a sequence with at most one backward edge. Internal branches may
// skip a bounded span of instructions, never enter their middle. A failed
// plan does not change which instructions the scalar engine will execute.
#include "trace.h"
#include "lower.h"
#include <string.h>

// A search or read-back test can transfer several values before a
// CMP/TEST and Jcc. Moves neither write flags nor skip an access. The
// branch index doubles as the one-based index of the flag producer to
// restore on an early exit. All memory guards still run before the
// first write, including any store followed by a read of the same byte.
static bool exit_test(const RSOp *ops, unsigned branch)
{
    if (!branch) return false;
    for (unsigned i = 0; i + 1 < branch; ++i) {
        unsigned k = ops[i].kind;
        if (k != RS_MOV && k != RS_MOVZX && k != RS_MOVSX) return false;
    }
    unsigned k = ops[branch - 1].kind;
    return k == RS_CMP || k == RS_TEST;
}

void rs_decode_block(RSBlock *b, const uint8_t *code, unsigned size, unsigned mode)
{
    unsigned count = 0, bytes = 0;
    b->padding = false;
    b->return_hint = 0;
    b->next_slot = 0;
    bool capped = size > RS_MAX_BYTES;
    if (capped) size = RS_MAX_BYTES;
    while (bytes < size && count < RS_MAX_OPS) {
        RSOp *op = &b->op[count];
        unsigned n = rs_decode(op, code + bytes, size - bytes, mode);
        if (!n) break;
        // NP2kai uses single-byte 90h as a firmware entry. Let the
        // machine guard it on each entry. Leave PAUSE, prefixed NOPs
        // and all cross-boundary fetches on the ordinary service path.
        if (op->opcode == 0x90 && n == 1) {
            op->kind = RS_NOP;
            op->cycles = 0; // _NOP does not charge the PC-98 bus clock
            b->padding = true;
        }
        // A short tail at our private byte limit can look like an
        // unsupported opcode. Restart decoding it at the next block
        // instead of charging the machine helper's clocks for a normal
        // RS instruction. Preserve real page/segment fetch boundaries.
        if (capped && op->kind == RS_SERVICE && size - bytes < 15) break;
        count++;
        bytes += n;
        if (op->kind == RS_JCC && op->imm > 0) {
            if (op->imm <= 16 && op->imm < size - bytes) continue;
            if (op->imm <= INT32_MAX && exit_test(b->op, count - 1)) continue;
        }
        if (op->kind == RS_FRAME) {
            // Only straight-line frame operations. The scalar engine
            // checks any destination span against the whole decode.
            unsigned b = op->opcode;
            if (b == 0x60 || b == 0x61 || b == 0x8f || b == 0xc8 || b == 0xc9 ||
                (b == 0xff && op->extra == 6)) continue;
        }
        if (op->kind >= RS_CALL) break;
    }
    b->mode = mode;
    b->size = bytes;
    b->count = count;
    b->heat = 0;
    b->plan = (RSPlan){0};
    memcpy(b->original, code, bytes);
}

static bool supported(const RSOp *op, unsigned mode)
{
    unsigned k = op->kind;
    if (k >= RS_JMP)
        return k <= RS_JCXZ && !((op->mode ^ mode) & RS_OP32);
    if (rs_is_shift(k)) return op->src == RS_IMM && k != RS_RCL && k != RS_RCR;
    if (k == RS_XMM_DIRECT) {
        // No partial bus access or MMX/x87 tag change in this subset.
        if (op->src >= 8 || op->dst >= 8) return false;
        return op->cc == RSV_MOVMSK || (op->cc == RSV_BYTE_MASK && op->width == 16) ||
               ((op->cc == RSV_LOAD32 || op->cc == RSV_STORE32) && op->extra);
    }
    return k <= RS_IMUL || k == RS_PACK || k == RS_CURSOR;
}

static bool plan(RSBlock *b, RSFlow *flow, unsigned n)
{
    unsigned changed = 0, join = 0, offset = 0, cycles = 0, worst = 0, saved = 0;
    unsigned writer = 0;
    RSPlan p = { .count = n };
    for (unsigned i = 0; i < n; ++i) {
        const RSOp *o = &b->op[i];
        const unsigned k = o->kind;
        offset += o->len;
        cycles += o->cycles;
        // A signed, overflow or parity condition consumes Arm NZCV.
        // Prove that every path passes through the producer immediately
        // before it. A join here could skip that instruction entirely.
        if (rs_host_condition(o)) {
            if (!i || i == join || o[-1].kind > RS_NEG) return false;
            unsigned prior = o[-1].kind;
            if (o[-1].width < 4 && (prior == RS_ADC || prior == RS_SBB) &&
                (o->cc >> 1) != 5) return false;
        }
        if (i + 1 < n && k >= RS_JMP) {
            if (k == RS_JCC && o->imm && o->imm <= INT32_MAX &&
                offset < b->size && o->imm >= b->size - offset && exit_test(b->op, i)) {
                p.escape = i;
                p.escape_pc = offset - o->len;
                continue;
            }
            if (k != RS_JCC || i < join || !o->imm || o->imm > 16) return false;
            unsigned distance = 0, skipped = 0;
            join = i + 1;
            while (join < n && distance < o->imm) {
                const RSOp *next = &b->op[join++];
                distance += next->len;
                skipped += next->cycles;
            }
            if (join >= n || distance != o->imm) return false;
            int delta = (int)rs_branch_cost(o) - (int)o->cycles - (int)skipped;
            if (delta > 0) worst += delta;
            else saved += (unsigned)-delta;
            flow->skip[i] = delta;
            flow->join[i] = join;
        }
        if (rs_memory(o)) {
            // Every memory guard runs before the first side effect of an
            // iteration. Prove we can calculate all addresses that early.
            unsigned address = rs_reg_mask(o->base, 4) | rs_reg_mask(o->index, 4);
            if (p.nmem >= RS_MAX_MEMORY || (address & changed)) return false;
            p.memory[p.nmem++] = i;
            p.locked |= rs_locked(o);
        }
        if (k == RS_XMM_DIRECT) {
            if (p.bank == 8) return false;
            p.bank = 16;
            p.xmm = p.transfer = true;
            // MOVD to XMM writes all four lanes, but preserve the old
            // register if a guard exits before the first iteration.
            if (o->cc == RSV_LOAD32) {
                p.vector_inputs |= 1u << o->dst;
                p.vector_outputs |= 1u << o->dst;
            } else {
                p.vector_inputs |= 1u << o->src;
                changed |= 1u << o->dst;
            }
        } else if (k == RS_PACK) {
            // Only one register bank is live. MMX aliases the x87 stack.
            // Scalar SSE and half moves access 4 or 8 bytes in memory,
            // but the inactive lanes still belong to a 16-byte register.
            unsigned bank = rs_xmm_encoding(o->cc) ? 16 : o->width;
            if (p.bank && p.bank != bank) return false;
            p.bank = bank;
            if (o->src < 8) p.vector_inputs |= 1u << o->src;
            if (o->dst < 8) {
                // A failed first guard must preserve the destination.
                p.vector_inputs |= 1u << o->dst;
                p.vector_outputs |= 1u << o->dst;
            }
            if (o->cc == RSV_MEDIA38 && rs_media_masked(o->extra)) p.vector_inputs |= 1;
            p.xmm |= rs_xmm_encoding(o->cc);
            p.floating |= rs_fp_arithmetic(o->cc) || rs_fp_horizontal_op(o->cc);
            p.extensions |= rs_vector_extension(o->cc);
            if (rs_saturating(o->cc)) p.saturates = true;
        } else if (k != RS_CMP && k != RS_TEST) changed |= rs_reg_mask(o->dst, o->width);
        if (k == RS_CURSOR) {
            p.cursor = true;
            changed |= 1u << o->base;
        }
        if (k == RS_XCHG) changed |= rs_reg_mask(o->src, o->width);
        if (rs_sets(o)) writer = i + 1;
    }
    // A final arithmetic instruction post-dominating all paths lets us
    // materialize parity, auxiliary carry, sign and overflow only on exit.
    // Other final writers remain scalar. Mid-trace rotates are fine.
    const RSOp *last = &b->op[n - 1];
    if (writer && (writer <= join || b->op[writer - 1].kind > RS_NEG)) return false;
    p.conditional = join != 0 || p.escape;
    // Every MMX operation establishes the x87/MMX tag state. A condition
    // could skip all of them, so conditional paths remain scalar for now.
    if (p.bank && (p.conditional || p.locked)) return false;
    p.size = offset;
    p.writer = writer;
    p.minimum = cycles + worst - last->cycles + 1;
    // Internal skips do not overlap. The serial tail of an SMP group
    // must end before even the shortest path can issue its final branch.
    p.prefix = cycles - saved - last->cycles;
    p.loop = last->kind >= RS_JMP && last->imm + offset == 0;
    if (p.escape && !p.loop) return false;
    if (p.loop) {
        // Only GPRs may vary within a trace. The windows themselves
        // remain valid until control returns to the PC-9821 scheduler.
        if (last->kind == RS_LOOP) changed |= 1u << RS_CX;
        for (unsigned i = 0; i < p.nmem; ++i) {
            const RSOp *o = &b->op[p.memory[i]];
            unsigned address = rs_reg_mask(o->base, 4) | rs_reg_mask(o->index, 4);
            if (!(address & changed)) flow->invariant |= 1u << i;
        }
    }
    flow->cycles = cycles;
    // Solve the two-bit live set, including the fall-through and the
    // taken edge of every conditional. At most two bits can be added.
    unsigned exit = 0;
    if (writer && (b->op[writer-1].kind == RS_DEC || b->op[writer-1].kind == RS_INC))
        exit |= NEED_C;
    unsigned live[RS_MAX_OPS + 1];
    do {
        live[n] = exit;
        for (unsigned j = n; j > 0; --j) {
            unsigned i = j - 1;
            const RSOp *o = b->op + i;
            unsigned after = live[j] | (flow->join[i] ? live[flow->join[i]] : 0);
            flow->need[i] = after & rs_sets(o);
            live[i] = rs_uses(o) | (after & ~rs_sets(o));
        }
        if (!p.loop || !(live[0] & ~exit)) break;
        exit |= live[0];
    } while (true);
    for (unsigned i = 0; i < n; ++i) {
        const RSOp *o = &b->op[i];
        // The product's low bits are identical for signed and unsigned
        // multiply. Only emit MUL when its CF and OF are dead.
        if (o->kind == RS_IMUL && flow->need[i]) return false;
        if (rs_host_condition(o))
            flow->need[i - 1] |= (o->cc >> 1) == 5 ? NEED_PARITY : NEED_NZCV;
    }
    b->plan = p;
    return true;
}

// A register may stand in for a word of private ordinary RAM only for
// a whole loop with invariant addresses, no devices, no conditional
// accesses, and no partial overlaps. The emitter verifies the actual
// pointer differences too, including under paging or 16-bit wrapping.
static bool promote(const RSBlock *b, RSFlow *flow)
{
    const RSPlan *p = &b->plan;
    if (!p->loop || !p->nmem || p->conditional || p->video || p->locked ||
        flow->invariant != (1u << p->nmem) - 1) return false;
    const RSOp *first = &b->op[p->memory[0]];
    unsigned width = p->bank ? p->bank : 4;
    for (unsigned i = 0; i < p->nmem; ++i) {
        const RSOp *o = b->op + p->memory[i];
        if (o->width != width || rs_src_width(o) != width ||
            o->seg != first->seg || o->base != first->base || o->index != first->index ||
            o->scale != first->scale || ((o->mode ^ first->mode) & RS_AS32)) return false;
        int32_t d = (int32_t)(o->disp - first->disp);
        if (d < -4095 || d > 4095 || d % (int)width) return false;
        unsigned j = 0;
        while (j < i && b->op[p->memory[j]].disp != o->disp) ++j;
        flow->slot[i] = j;
        if (rs_stores(o)) flow->writeback |= 1u << j;
    }
    return true;
}

// plan() already proves that every effective address uses register
// values at loop entry. For each of those registers, determine the
// number of low bytes whose value advances by a constant modulo 2^N.
// A partial write (including AH..BH) cannot justify a wider recurrence.
static bool progressions(const RSBlock *b, RSFlow *flow)
{
    const RSPlan *p = &b->plan;
    if (!p->loop || p->stationary || p->escape || p->cursor ||
        p->nmem == RS_MAX_MEMORY) return false; // one saved register for the limit
    unsigned width[8] = {4,4,4,4,4,4,4,4};
    uint32_t delta[8] = {0};
    unsigned join = 0;
    for (unsigned i = 0; i < p->count; i++) {
        const RSOp *o = b->op + i;
        unsigned k = o->kind, w = o->width, reg = o->dst;
        // Forward skips cannot overlap. Address registers must
        // advance by the same step even when a body is skipped.
        if (flow->join[i]) join = flow->join[i];
        if (k == RS_PACK || k == RS_CMP || k == RS_TEST ||
            (k == RS_XMM_DIRECT && o->cc == RSV_LOAD32)) continue;
        if (k == RS_XCHG && o->src < 8) width[w == 1 ? o->src & 3 : o->src] = 0;
        if (k == RS_LOOP) {
            reg = RS_CX;
            w = o->mode & RS_AS32 ? 4 : 2;
            --delta[reg];
        } else if (reg >= 8) continue;
        else if (w == 1) { width[reg & 3] = 0; continue; }
        else if (i < join) width[reg] = 0;
        else if (k == RS_INC || k == RS_DEC) delta[reg] += k == RS_INC ? 1 : -1;
        else if ((k == RS_ADD || k == RS_SUB) && o->src == RS_IMM)
            delta[reg] += k == RS_ADD ? o->imm : -o->imm;
        else w = 0;
        if (width[reg] > w) width[reg] = w;
    }
    for (unsigned i = 0; i < p->nmem; i++) {
        if (flow->invariant & (1u << i)) continue;
        const RSOp *o = b->op + p->memory[i];
        unsigned aw = o->mode & RS_AS32 ? 4 : 2;
        uint32_t d = 0;
        if (o->base < 8) {
            if (width[o->base] < aw) return false;
            d = delta[o->base];
        }
        if (o->index < 8) {
            if (width[o->index] < aw) return false;
            d += delta[o->index] << o->scale;
        }
        if (aw == 2) d = rs_sext(d, 2);
        uint32_t step = (int32_t)d < 0 ? -d : d;
        if (!step || step > 4095 || (step & (step - 1))) return false;
        flow->stride[i] = (int16_t)d;
    }
    return true;
}

bool rs_lower_target(RSBlock *b, RSCode *code, bool video, bool afp, bool scratch)
{
    code->bytes = 0;
    unsigned n = 0;
    while (n < b->count && supported(&b->op[n], b->mode)) n++;
    // Prefer a complete loop. A block cut by an assist or an unsafe
    // address may still have a useful branch-terminated prefix.
    for (; n; --n) {
        const RSOp *last = &b->op[n - 1];
        if (last->kind < RS_JMP && n < 4) break;
        // Long packed runs can end in an unsupported operation (or
        // overflow the bounded set of memory operands). Guard the
        // straight prefix, then fetch the rest at its exact next IP.
        if (n + 1 < b->count && last->kind < RS_JMP &&
            (n < 6 || (last->kind != RS_PACK && last->kind != RS_XMM_DIRECT))) continue;
        RSFlow flow = {0};
        if (!plan(b, &flow, n)) continue;
        // A conditional access could incur a different number of waits
        // per iteration. Leave those to the scalar PC-98 bus.
        if (video && (b->plan.bank || b->plan.locked)) continue;
        b->plan.video = video && b->plan.nmem && rs_fixed_accesses(&b->plan);
        b->plan.promoted = promote(b, &flow);
        b->plan.stationary = b->plan.loop && flow.invariant == (1u << b->plan.nmem) - 1;
        b->plan.strided = progressions(b, &flow);
        if (b->plan.strided && b->plan.bank == 16) {
            // Only use steps from a complete proof. Invariant operands
            // have zero stride. Address-size wrap also preserves bits 0..3.
            for (unsigned i = 0; i < b->plan.nmem; ++i)
                if (!(flow.stride[i] & 15)) b->plan.aligned_steps |= 1u << i;
        }
        b->plan.checked = b->plan.floating && !afp;
        if (b->plan.checked && !b->plan.promoted && !scratch) {
            bool store = false;
            for (unsigned i = 0; i < b->plan.nmem; i++)
                store |= rs_stores(&b->op[b->plan.memory[i]]);
            if (store) continue;
        }
        if (rs_arm64(b, &flow, code)) return true;
    }
    b->plan = (RSPlan){0};
    return false;
}
