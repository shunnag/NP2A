// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Plan a sequence with at most one backward edge. Internal branches may
// skip a bounded span of instructions, never enter their middle. A failed
// plan does not change which instructions the scalar engine will execute.
#include "trace.h"
#include "lower.h"
#include <string.h>

void rs_decode_block(RSBlock *b, const uint8_t *code, unsigned size, unsigned mode)
{
    unsigned count = 0, bytes = 0;
    if (size > RS_MAX_BYTES) size = RS_MAX_BYTES;
    while (bytes < size && count < RS_MAX_OPS) {
        RSOp *op = &b->op[count];
        unsigned n = rs_decode(op, code + bytes, size - bytes, mode);
        if (!n) break;
        count++;
        bytes += n;
        if (op->kind == RS_JCC && op->imm > 0 && op->imm <= 16 && op->imm < size - bytes)
            continue;
        if (op->kind >= RS_CALL) break;
    }
    b->mode = mode;
    b->size = bytes;
    b->count = count;
    b->heat = 0;
    b->plan = (RSPlan){0};
    memcpy(b->original, code, bytes);
}

static unsigned uses(const RSOp *o)
{
    switch (o->kind) {
    case RS_ADC: case RS_SBB: return NEED_C;
    case RS_LOOP: return o->cc == 2 ? 0 : NEED_Z;
    case RS_SET: case RS_CMOV: case RS_JCC:
        return o->cc < 4 ? NEED_C : o->cc < 6 ? NEED_Z : NEED_C | NEED_Z;
    default: return 0;
    }
}

static unsigned sets(const RSOp *o)
{
    unsigned k = o->kind;
    if (k == RS_INC || k == RS_DEC) return NEED_Z;
    if (k <= RS_NEG) return NEED_C | NEED_Z;
    if (rs_is_shift(k) && o->imm) return k < RS_SHL ? NEED_C : NEED_C | NEED_Z;
    return 0;
}

static bool supported(const RSOp *op, unsigned mode)
{
    unsigned k = op->kind;
    if (k == RS_JCC || k == RS_CMOV || k == RS_SET)
        if (op->cc < 2 || op->cc > 7) return false;
    if (k >= RS_JMP)
        return k <= RS_JCXZ && !((op->mode ^ mode) & RS_OP32);
    if (rs_is_shift(k)) return op->src == RS_IMM && k != RS_RCL && k != RS_RCR;
    return k < RS_IMUL || k == RS_PACK;
}

static unsigned reg_mask(unsigned r, unsigned w)
{
    return r < 8 ? 1u << (w == 1 ? r & 3 : r) : 0;
}

static bool plan(RSBlock *b, RSFlow *flow, unsigned n)
{
    unsigned changed = 0, join = 0, offset = 0, cycles = 0, worst = 0;
    unsigned writer = 0;
    RSPlan p = { .count = n };
    for (unsigned i = 0; i < n; ++i) {
        const RSOp *o = &b->op[i];
        const unsigned k = o->kind;
        offset += o->len;
        cycles += o->cycles;
        if (i + 1 < n && k >= RS_JMP) {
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
            flow->skip[i] = delta;
            flow->join[i] = join;
        }
        if (rs_memory(o)) {
            // Every memory guard runs before the first side effect of an
            // iteration. Prove we can calculate all addresses that early.
            unsigned address = reg_mask(o->base, 4) | reg_mask(o->index, 4);
            if (p.nmem >= RS_MAX_MEMORY || (address & changed)) return false;
            p.memory[p.nmem++] = i;
        }
        if (k == RS_PACK) {
            // Only one register bank is live. MMX aliases the x87 stack.
            if (p.bank && p.bank != o->width) return false;
            p.bank = o->width;
            if (o->src < 8) p.vector_inputs |= 1u << o->src;
            if (o->dst < 8) {
                // A failed first guard must preserve the destination.
                p.vector_inputs |= 1u << o->dst;
                p.vector_outputs |= 1u << o->dst;
            }
            if (o->cc >= RSV_UADD) p.saturates = true;
        } else if (k != RS_CMP && k != RS_TEST) changed |= reg_mask(o->dst, o->width);
        if (k == RS_XCHG) changed |= reg_mask(o->src, o->width);
        if (sets(o)) writer = i + 1;
    }
    // A final arithmetic instruction post-dominating all paths lets us
    // materialize parity, auxiliary carry, sign and overflow only on exit.
    // Other final writers remain scalar. Mid-trace rotates are fine.
    const RSOp *last = &b->op[n - 1];
    if (writer && (writer <= join || b->op[writer - 1].kind > RS_NEG)) return false;
    p.conditional = join != 0;
    // Every MMX operation establishes the x87/MMX tag state. A condition
    // could skip all of them, so conditional paths remain scalar for now.
    if (p.bank && p.conditional) return false;
    p.size = offset;
    p.writer = writer;
    p.minimum = cycles + worst - last->cycles + 1;
    p.loop = last->kind >= RS_JMP && last->imm + offset == 0;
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
            flow->need[i] = after & sets(o);
            live[i] = uses(o) | (after & ~sets(o));
        }
        if (!p.loop || !(live[0] & ~exit)) break;
        exit |= live[0];
    } while (true);
    b->plan = p;
    return true;
}

bool rs_lower_mode(RSBlock *b, RSCode *code, bool video)
{
    code->bytes = 0;
    unsigned n = 0;
    while (n < b->count && supported(&b->op[n], b->mode)) n++;
    // Prefer a complete loop. A block cut by an assist or an unsafe
    // address may still have a useful branch-terminated prefix.
    for (; n; --n) {
        const RSOp *last = &b->op[n - 1];
        if (last->kind < RS_JMP && n < 4) break;
        if (n < b->count && last->kind < RS_JMP && n + 1 < b->count) continue;
        RSFlow flow = {0};
        if (!plan(b, &flow, n)) continue;
        // A conditional access could incur a different number of waits
        // per iteration. Leave those to the scalar PC-98 bus.
        if (video && b->plan.bank) continue;
        b->plan.video = video && b->plan.nmem && !b->plan.conditional;
        if (rs_arm64(b, &flow, code)) return true;
    }
    b->plan = (RSPlan){0};
    return false;
}
