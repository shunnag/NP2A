// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Included by arm64.c. Multiple entries in the linked cache become
// direct Arm branches within a single bounded, byte-validated region.
// No callbacks, bus transactions or host pointers in the instruction
// stream. x18 remains reserved. x19..x28 are restored on every return.
#include "region.h"
#define GRAPH_SLOT(field) ((unsigned)offsetof(RSChain, field))

enum { retired = 23, overflow = 24, visits = 25, decision = 26, slot_base = 27, local_base = 28 };

_Static_assert(RS_REGION_OPS < RS_REGION_TAKEN, "retired instruction ID");
_Static_assert(RS_REGION_BYTES + 255 + 3 <= 4095, "Arm compare immediate");

typedef struct {
    ChainFlow flow;
    unsigned first, writer, start, timeout, taken, next, yes, no, outgoing, condition;
    uint32_t target, fallthrough;
    int reserve;
    RSLocalSlots local;
    unsigned vector_first, math_first; // 1-based, after all guards for this instruction
    unsigned prefix; // base cycles up to the last op, without variable shift counts
} Node;

static bool region_branch(const RSOp *o)
{
    return o->kind >= RS_JMP && o->kind <= RS_JCXZ;
}

static bool graph_indirect(const RSOp *o)
{
    return o->kind == RS_INDIRECT || rs_call_reg(o) || rs_stack_memory(o) ||
           (rs_register_frame(o) && o->opcode == 0xc9);
}

static bool region_stack(const RSOp *o)
{
    return o->kind == RS_PUSH || o->kind == RS_POP || o->kind == RS_CALL || o->kind == RS_RET ||
           graph_indirect(o);
}

static bool graph_product(const RSOp *o)
{
    return o->kind == RS_IMUL || o->kind == RS_WIDE || o->kind == RS_SIGN;
}

bool rs_region_node(const RSBlock *b)
{
    // Region address folding and speculative workers use flat offsets.
    if (b->plan.chain_ram & RS_PAGED_FS) return false;
    bool flat = b->plan.path >= RS_FLAT;
    if (b->plan.bank && ((b->plan.bank != 8 && b->plan.bank != 16) ||
                         b->plan.xmm != (b->plan.bank == 16) || b->plan.path != RS_USER ||
                         (b->mode & RS_386))) return false;
    if ((b->mode & ~RS_386) != (flat ? RS_OP32 | RS_AS32 : 0) ||
        b->plan.path < RS_REAL || b->plan.path > RS_SUPER_WP ||
        !b->plan.count || b->count > RS_MAX_OPS || b->plan.count > b->count || !b->plan.size ||
        b->tag > UINT32_MAX - b->plan.size) return false;
    if (!rs_paged_path(b->plan.path)) {
        if (b->tag > RS_LOW_SIZE - b->plan.size) return false;
    } else if ((b->tag & 4095u) + b->plan.size > 4096) return false;
    if (rs_region_predicate(b) || rs_region_stack(b)) return true;
    const RSOp *writer = NULL;
    for (unsigned i = 0; i < b->plan.count; i++) {
        const RSOp *o = b->op + i;
        if (region_branch(o)) {
            if (i + 1 != b->plan.count || ((o->mode ^ b->mode) & RS_OP32)) return false;
            if (rs_host_condition(o) && (!writer || writer->kind > RS_NEG)) return false;
        } else if (graph_indirect(o)) {
            if (b->plan.path != RS_USER || o->width != 4 ||
                (o->mode & (RS_AS32 | RS_OP32)) != (RS_AS32 | RS_OP32) ||
                (rs_dynamic_target(o) && i + 1 != b->plan.count)) return false;
        } else if (region_stack(o)) {
            // Only ordinary near calls, returns, GPRs and immediates.
            // A flat stack needs a paged SS guard and a 32-bit offset.
            if ((flat && b->plan.path != RS_USER) || o->width != (flat ? 4 : 2) || rs_memory(o) ||
                (o->kind == RS_PUSH && o->extra) ||
                (o->kind == RS_POP && (o->extra || o->dst == RS_SP)) ||
                (o->kind >= RS_CALL && i + 1 != b->plan.count)) return false;
        } else if (graph_product(o)) {
            // Accept only the straight-line register idiom in which a
            // full flag writer must retire before any consumer or exit.
            // Division has a separate error edge and must stay outside.
            if (b->plan.path != RS_USER || (b->mode & RS_386) || o->width != 4 || rs_memory(o) ||
                (o->kind == RS_WIDE && (o->extra < 4 || o->extra > 5)) ||
                (o->kind != RS_SIGN && !replaced_in_registers(o + 1, b->plan.count - i - 1)))
                return false;
        } else if (o->kind == RS_PACK || o->kind == RS_XMM_DIRECT) {
            if (!b->plan.bank) return false;
        } else if (o->kind > RS_NOP && !(o->kind >= RS_SHL && o->kind <= RS_SAR)) {
            return false;
        }
        // Sub-word carry arithmetic has no direct Arm V flag.
        if ((o->kind == RS_ADC || o->kind == RS_SBB) && o->width != 4) return false;
        if (rs_sets(o)) writer = o;
    }
    return true;
}

static void graph_saved(Emit *e, bool save)
{
    for (unsigned i = 0; i < 10; i += 2)
        put(e, (save ? 0xa9000000 : 0xa9400000) | ((SLOT(regional) / 8 + i) << 15) |
               ((ram + i + 1) << 10) | (ram + i));
}

// A compiler commonly spills many live values relative to the same
// frame register. Require it to be immutable across *all* paths.
// Bound the address of every slot, including ones skipped at runtime,
// by one RAM or page check. Keep the data in memory: stores must
// still be visible immediately to overlapping and computed addresses.
static bool fixed_address(const RSOp *o)
{
    int32_t disp = (int32_t)o->disp;
    // Scalar slots guarantee at most four bytes and do not enforce
    // SSE alignment. Keep all vector accesses on the full page probe.
    return o->kind != RS_X87 && !graph_indirect(o) && !rs_chain_vector(o) && rs_memory(o) && (o->mode & RS_AS32) && o->index == RS_NONE &&
           o->base < 8 && disp >= -4095 && disp <= 4095;
}

static void graph_slots(Emit *e, RSRegion *g, unsigned ops, unsigned writes, SideExit *stop)
{
    // The same displacement may name different data through a
    // segment override. Segment bases are taken from the live chain.
    if (e->path < RS_FLAT) { g->base = RS_NONE; return; }
    unsigned count[8] = {0}, stores = 0, bytes = 0;
    int high[8] = {0}, low[8] = {0};
    for (unsigned i = 1; i <= ops; i++) {
        const RSOp *o = g->op + i;
        if (o->kind == RS_LOOP) writes |= 1u << RS_CX;
        if (!fixed_address(o)) continue;
        unsigned base = o->base;
        int32_t d = (int32_t)o->disp;
        if (!count[base] || d > high[base]) high[base] = d;
        if (!count[base] || d < low[base]) low[base] = d;
        count[base]++;
        if (rs_stores(o)) {
            stores |= 1u << base;
            if (o->width == 1) bytes |= 1u << base;
        }
    }
    unsigned best = 2, base = RS_NONE;
    for (unsigned i = 0; i < 8; ++i) {
        if ((writes & (1u << i)) || high[i] - low[i] > 255 || count[i] <= best) continue;
        best = count[i];
        base = i;
    }
    g->base = base;
    if (base == RS_NONE) return;
    g->disp = (uint32_t)low[base];
    // Compute the lowest address in 32-bit arithmetic. Its displacement
    // to the highest slot cannot overflow even on a wrapping guest base.
    unsigned span = high[base] - low[base];
    add(e, a, base + 1, low[base]);
    if (rs_paged_path(e->path)) {
        if (bytes & (1u << base)) {
            extract(e, b, a, 0, 12, false);
            add(e, b, b, (int)span - 0x457);
            put(e, 0x7100001f | ((span + 1) << 10) | (b << 5));
            guard_branch(e, stop, CC);
        }
        // The DTLB only grants direct writes to direct-readable pages,
        // and every write permission implies the matching read bit.
        // Use the strongest permission required anywhere in the graph.
        page_pointer(e, g->span, stop, RS_DS, span + 4, !!(stores & (1u << base)), false);
        put(e, 0xaa0003e0 | (ptr << 16) | slot_base);
        return;
    }
    imm(e, b, RS_LOW_SIZE - 4 - span);
    op2(e, 0x6b000000, zr, a, b);
    guard_branch(e, stop, HI);
    if (stores & (1u << base)) {
        add(e, b, pc_base, -(int)span);
        op2(e, 0x4b000000, r, a, b);
        put(e, 0x7100001f | ((g->span + span + 3) << 10) | (r << 5));
        guard_branch(e, stop, CC);
    }
    if (bytes & (1u << base)) {
        add(e, b, a, (int)span - 0x457);
        put(e, 0x7100001f | ((span + 1) << 10) | (b << 5));
        guard_branch(e, stop, CC);
    }
    op2(e, 0x8b000000, slot_base, ram, a);
}

// Ordinary RAM only. Both implicit SS accesses and explicit addresses
// must exclude the entire verified code window, not just their own node.
static void graph_low(Emit *e, const RSRegion *g, unsigned offset, unsigned width,
                      bool write, SideExit *stop)
{
    op2(e, 0x6b000000, zr, offset, bound);
    guard_branch(e, stop, HI);
    if (!write) return;
    if (width == 1) {
        put(e, 0x7100001f | (0x457 << 10) | (offset << 5));
        guard_branch(e, stop, EQ);
    }
    op2(e, 0x4b000000, r, offset, pc_base);
    put(e, 0x7100001f | ((g->span + 3) << 10) | (r << 5));
    guard_branch(e, stop, CC);
}

static unsigned graph_memory(Emit *e, const RSRegion *g, const RSOp *o, SideExit *stop)
{
    e->relative = 0;
    if (o->base == g->base && fixed_address(o)) {
        e->relative = slot_base;
        e->displacement = o->disp - g->disp;
        return slot_base;
    }
    if (rs_paged_path(e->path)) {
        address(e, o);
        if (rs_chain_vector(o) && rs_xmm_aligned(o)) {
            put(e, 0x72000c1f | (a << 5)); // TST Wa,#15
            guard_branch(e, stop, NE);
        }
        unsigned w = o->src == RS_MEM ? rs_src_width(o) : o->width;
        page_pointer(e, g->span, stop, o->seg, w, rs_stores(o), false);
        return ptr;
    }
    // Conservative dword bounds for every width. The last three RAM
    // bytes and writes up to three bytes before the code go through
    // the ordinary, exact-width linked guard. Never enter this path
    // with paging, remapped segments or a masked low address bit.
    unsigned offset = ptr;
    if (e->path == RS_REAL) {
        address_into(e, o, offset);
        unsigned w = o->src == RS_MEM ? rs_src_width(o) : o->width;
        if (w != 1 || (o->mode & RS_AS32)) guard16(e, stop, offset, w);
        access_reg(e, false, 4, b, frame, GRAPH_SLOT(base) + 4 * o->seg);
        op2(e, 0x0b000000, offset, offset, b);
    } else if (o->base < 8 && o->index == RS_NONE && !o->disp && (o->mode & RS_AS32))
        offset = o->base + 1;
    else address_into(e, o, offset);
    graph_low(e, g, offset, o->width, rs_stores(o), stop);
    return offset;
}

// Do not change ESP or its exception-restart record until the complete
// SS access is proven safe. Compute the guest return IP from live CS,
// since the same physical bytes can have different real-mode offsets.
static void graph_stack(Emit *e, const RSRegion *g, unsigned id, SideExit *stop)
{
    const RSOp *o = &g->op[id];
    bool flat = g->path >= RS_FLAT;
    unsigned k = o->kind, w = o->width, sp = RS_SP + 1;
    bool load = k == RS_POP || k == RS_RET;
    bool call = k == RS_CALL || rs_call_indirect(o);
    // RS_USER has no conventional RAM limit in W21. A PUSH can
    // be between CMP and a signed Jcc, so W26 must remain live.
    const unsigned source = bound;
    e->relative = 0;
    if (graph_indirect(o)) {
        if (o->opcode == 0xc9) {
            mov(e, a, RS_BP + 1);
            page_pointer(e, g->span, stop, RS_SS, 4, false, false);
            operand(e, false, 4, b, ptr);
            add(e, sp, RS_BP + 1, 4);
            mov(e, RS_BP + 1, b);
            return;
        }
        // Resolve the input before changing ESP, including CALL ESP,
        // PUSH [ESP-4] and indirect calls through an alias of the push.
        // The disposable register survives both page checks. Do not
        // replace a previous edge's target on a rejected SS access.
        if (o->src == RS_MEM) {
            address(e, o);
            page_pointer(e, g->span, stop, o->seg, 4, false, false);
            operand(e, false, 4, source, ptr);
        } else mov(e, source, o->src + 1);
        if (k == RS_INDIRECT) {
            mov(e, b, source);
            access_reg(e, true, 4, b, frame, SLOT(taken));
            return;
        }
    }
    add(e, a, sp, load ? 0 : -(int)w);
    if (!flat) extract(e, a, a, 0, 16, false);
    unsigned p = a;
    if (rs_paged_path(e->path)) {
        page_pointer(e, g->span, stop, RS_SS, w, !load, false);
        p = ptr;
    } else {
        guard16(e, stop, a, w);
        access_reg(e, false, 4, b, frame, GRAPH_SLOT(base) + 4 * RS_SS);
        op2(e, 0x0b000000, a, a, b);
        graph_low(e, g, a, w, !load, stop);
    }
    if (k == RS_RET || call) {
        access_reg(e, true, 4, sp, frame, GRAPH_SLOT(prev_sp));
        access_reg(e, true, 4, visits, frame, GRAPH_SLOT(recorded)); // nonzero
    }
    if (load) {
        operand(e, false, w, b, p);
        if (k == RS_RET) {
            access_reg(e, true, 4, b, frame, SLOT(taken));
            imm(e, a, w + o->imm);
            op2(e, 0x0b000000, r, sp, a);
        } else {
            write_reg(e, o->dst, w, b);
            add(e, r, sp, w);
        }
    } else {
        unsigned value = b;
        if (call) {
            imm(e, b, g->low + g->offset[id] + o->len);
            if (!flat) {
                access_reg(e, false, 4, r, frame, GRAPH_SLOT(base) + 4 * RS_CS);
                op2(e, 0x4b000000, b, b, r);
            }
        } else if (rs_stack_memory(o)) value = source;
        else if (o->src == RS_IMM) imm(e, b, o->imm);
        else value = o->src + 1;
        operand(e, true, w, value, p);
        add(e, r, sp, -(int)w);
    }
    write_reg(e, RS_SP, w, r);
    if (rs_call_indirect(o)) {
        mov(e, b, source);
        access_reg(e, true, 4, b, frame, SLOT(taken));
    }
}

// A later variable shift can leave OF unchanged when its count
// exceeds one. Preserve the exact ABI value (sign bit of the previous
// writer's width), including across nodes, only in graphs requiring it.
static void graph_overflow(Emit *e, const RSOp *o, unsigned value)
{
    unsigned k = o->kind, w = o->width;
    if (rs_is_shift(k)) {
        op2(e, 0x4a000000, a, lhs, value); // old ^ new
        imm(e, b, rs_sign(w));
        op2(e, 0x0a000000, a, a, b);
        if (rs_variable_shift(o)) {
            extract(e, b, rhs, 0, 5, false);
            put(e, 0x7100041f | (b << 5)); // cmp count, #1
            op2(e, 0x1a800000 | (EQ << 12), overflow, a, overflow);
        } else if (o->imm == 1) mov(e, overflow, a);
    } else if (k == RS_TEST || k == RS_XOR || k == RS_OR || k == RS_AND) {
        mov(e, overflow, zr);
    } else {
        imm(e, b, rs_sign(w));
        op2(e, 0x1a800000 | (6u << 12), overflow, b, zr); // csel VS
    }
}

enum { NEED_OVERFLOW = 16 };
enum { MATERIALIZED = 16 }; // outside the four-bit Arm condition space

// Use a direct B.cond if the final flag producer precedes the Jcc
// with no intervening instruction. Subtraction inverts Arm carry.
// Narrow signed and parity tests already have their own normalization.
static unsigned graph_condition(const RSOp *o, unsigned writer, unsigned count)
{
    if (o->kind != RS_JCC || !writer || writer + 1 != count) return MATERIALIZED;
    if (rs_host_condition(o)) return host_condition(o->cc);
    unsigned k = o[-1].kind;
    if (o[-1].width != 4 || k > RS_NEG) return MATERIALIZED;
    if (o->cc == 4 || o->cc == 5) return o->cc & 1;
    if (k == RS_SUB || k == RS_CMP || k == RS_SBB || k == RS_NEG)
        return (o->cc < 4 ? CC : (HI ^ 1)) ^ (o->cc & 1);
    if (o->cc < 4 && (k == RS_ADD || k == RS_ADC)) return CS ^ (o->cc & 1);
    return MATERIALIZED;
}

// Within a single node, a base can be stable for only a few
// instructions. Reuse one page probe until anything can change the
// base (including a write to AH). DS and SS have already been checked
// for flat addressing and each required access class at region entry.
// Keep the original loads and stores in order, even on physical aliases.
void rs_local_slots(RSLocalSlots *plan, const RSRegion *g, const RSOp *ops, unsigned n)
{
    _Static_assert(RS_MAX_OPS <= 32, "local slot mask");
    *plan = (RSLocalSlots){0};
    if (g->path < RS_USER) return;
    for (unsigned i = 0; i < n; ++i) {
        const RSOp *first = ops + i;
        if (!fixed_address(first) || first->base == g->base) continue;
        unsigned input = 1u << first->base, slots = 0, last = i;
        int lo = (int32_t)first->disp, hi = lo;
        bool write = false;
        for (unsigned j = i; j < n; ++j) {
            const RSOp *o = ops + j;
            if (fixed_address(o) && o->base == first->base) {
                // Single-byte writes have their own 0457h hook.
                if (rs_stores(o) && o->width == 1) break;
                int d = (int32_t)o->disp, end = d + (int)rs_src_width(o);
                int low = lo < d ? lo : d, high = hi > end ? hi : end;
                if (high - low > UINT8_MAX) break;
                // Reusing the same overly broad interval in the very
                // first node can make the replacement fail too. Split
                // it around the observed boundary. Still check each
                // resulting group against its current base at run time.
                if (g->slot_hint >> 12 == first->base + 1 && j != i &&
                    ((g->slot_hint + low) & 4095) + (high - low) > 4096) break;
                slots |= 1u << j;
                write |= rs_stores(o);
                lo = low;
                hi = high;
                last = j;
            }
            // Stack operations update ESP implicitly. Any access via
            // an old cached stack pointer must stop before that update.
            if ((first->base == RS_SP && region_stack(o)) ||
                (first->base == RS_BP && rs_register_frame(o)) ||
                (rs_reg_mask(o->dst, o->width) & input) ||
                (o->kind == RS_XCHG && (rs_reg_mask(o->src, o->width) & input))) break;
        }
        if (last == i) continue;
        plan->members |= slots;
        if (write) plan->stores |= 1u << i;
        plan->width[i] = (uint8_t)(hi - lo);
        for (unsigned j = i; j <= last; ++j)
            if (slots & (1u << j)) plan->delta[j] = (uint8_t)(ops[j].disp - lo);
        i = last;
    }
}

// No flag packing on direct edges. Solve carry, zero and the overflow
// shadow across both successors until the live sets stop growing.
// The operand pair remains live at every deadline or data guard, so
// even an edge with no in-graph users can return full flags to the CPU.
static void graph_flow(const RSRegion *g, Node nodes[], const RSBlock *const blocks[], unsigned n)
{
    for (unsigned j = 0; j < n; j++) {
        Node *node = nodes + j;
        ChainFlow *f = &node->flow;
        rs_local_slots(&node->local, g, g->op + node->first, f->count);
        bool exposed = true;
        for (unsigned t = f->count; t > 0; --t) {
            unsigned i = t - 1;
            const RSOp *o = g->op + node->first + i;
            if (rs_sets(o)) {
                f->save[i] = exposed;
                exposed = false;
            }
            bool member = node->local.members & (1u << i);
            bool covered = member ? node->local.width[i] == 0 : o->base == g->base && fixed_address(o);
            if (region_stack(o) || (rs_memory(o) && !covered)) exposed = true;
        }
        const RSOp *last = g->op + node->first + f->count - 1;
        node->condition = graph_condition(last, node->writer, f->count);
        f->incoming = 0;
        node->yes = node->no = n;
        for (unsigned k = 0; k < n; ++k) {
            if ((region_branch(last) || last->kind == RS_CALL || rs_dynamic_target(last)) &&
                blocks[k]->tag == node->target) node->yes = k;
            if (last->kind != RS_JMP && last->kind != RS_CALL && !rs_dynamic_target(last) &&
                blocks[k]->tag == node->fallthrough) node->no = k;
        }
    }
    bool changed;
    do {
        changed = false;
        for (unsigned j = n; j > 0; --j) {
            Node *node = nodes + j - 1;
            ChainFlow *f = &node->flow;
            unsigned live = 0;
            if (node->yes < n) live |= nodes[node->yes].flow.incoming;
            if (node->no < n) live |= nodes[node->no].flow.incoming;
            node->outgoing = live;
            for (unsigned t = f->count; t > 0; --t) {
                unsigned i = t - 1;
                const RSOp *o = g->op + node->first + i;
                if (f->save[i] && (o->kind == RS_INC || o->kind == RS_DEC)) live |= NEED_C;
                unsigned sets = rs_sets(o);
                f->need[i] = live & sets;
                if (sets) {
                    if (rs_is_shift(o->kind) && o->imm != 1 && !(o->mode & RS_386)) {
                        if (f->save[i]) live |= NEED_OVERFLOW;
                    } else live &= ~NEED_OVERFLOW;
                    if (!rs_variable_shift(o)) live &= ~sets;
                }
                if (o->kind != RS_JCC || node->condition == MATERIALIZED) live |= rs_uses(o);
            }
            if (live != f->incoming) changed = true;
            f->incoming = live;
        }
    } while (changed);
}

// Choose the shortest path around a counted backedge, including
// taken/fallthrough penalties. This runs at translation time only.
// Ignore unreachable destinations and loops without a known count.
static RSRepeat graph_repeat(RSRegion *g, const Node nodes[], unsigned n)
{
    if (g->path < RS_FLAT) return (RSRepeat){0};
    for (unsigned i = 0; i < n; i++) {
        const Node *tail = nodes + i;
        if (tail->yes >= n || tail->target >= tail->fallthrough) continue;
        const RSOp *end = g->op + tail->first + tail->flow.count - 1;
        RSRepeat hint = rs_repeat(end, tail->flow.count, tail->prefix + rs_branch_cost(end));
        if (!hint.period) continue;
        unsigned costs[RS_REGION_NODES];
        for (unsigned k = 0; k < n; k++) costs[k] = UINT32_MAX;
        costs[i] = hint.period;
        bool changed;
        do {
            changed = false;
            for (unsigned j = 0; j < n; j++) {
                const Node *node = nodes + j;
                const RSOp *last = g->op + node->first + node->flow.count - 1;
                unsigned a = node->yes, b = node->no, base = node->prefix;
                unsigned cost = costs[j];
                if (a < n && costs[a] < cost)
                    cost = costs[a] + base + rs_branch_cost(last);
                if (b < n && costs[b] < cost) {
                    unsigned next = costs[b] + base + last->cycles;
                    if (next < cost) cost = next;
                }
                if (cost < costs[j]) {
                    costs[j] = cost;
                    changed = true;
                }
            }
        } while (changed);
        if (costs[tail->yes] == UINT32_MAX) continue;
        hint.period = costs[tail->yes];
        g->header = tail->target;
        return hint;
    }
    return (RSRepeat){0};
}

static void graph_op(Emit *e, const RSRegion *g, const Node *node, unsigned i,
                     const RSOp *branch, bool shadow, SideExit *stop)
{
    const ChainFlow *f = &node->flow;
    unsigned id = node->first + i;
    const RSOp *o = g->op + id;
    if (region_branch(o)) return;
    if (region_stack(o)) {
        graph_stack(e, g, id, stop);
        return;
    }
    if (graph_product(o)) {
        RSProgress unused = {0};
        if (f->save[i] || f->need[i]) { e->failed = true; return; }
        chain_product(e, o, f, i, stop, &unused);
        return;
    }
    unsigned location = ptr;
    if (node->local.members & (1u << i)) {
        unsigned width = node->local.width[i], delta = node->local.delta[i];
        if (width) {
            // A denied or split interval returns to the first access
            // with the preceding instructions and flags retired.
            add(e, a, o->base + 1, (int32_t)(o->disp - delta));
            page_pointer(e, g->span, stop, o->seg, width, node->local.stores & (1u << i), false);
            put(e, 0xaa0003e0 | (ptr << 16) | local_base);
        }
        e->relative = local_base;
        e->displacement = delta;
    } else if (rs_memory(o)) location = graph_memory(e, g, o, stop);
    if (o->kind == RS_PACK || o->kind == RS_XMM_DIRECT) {
        if (rs_chain_vector(o)) vector_op(e, o, ptr);
        else vector_gpr(e, o);
        // The final PC alone cannot distinguish a skipped arm from a
        // retired prefix. Visits is nonzero at every successful issue.
        if (id == node->vector_first) access_reg(e, true, 4, visits, frame, GRAPH_SLOT(vector_visit));
        if (id == node->math_first) access_reg(e, true, 4, visits, frame, GRAPH_SLOT(math_visit));
        return;
    }
    bool save = f->save[i];
    bool outgoing = save && node->writer == i + 1;
    bool signed_test = outgoing && rs_host_condition(branch);
    bool immediate = outgoing && node->condition != MATERIALIZED;
    unsigned need = f->need[i];
    bool parity_test = signed_test && (branch->cc >> 1) == 5;
    if ((signed_test || immediate) && !parity_test) need |= NEED_NZCV;
    bool keep_of = outgoing && shadow && (node->outgoing & NEED_OVERFLOW);
    if (keep_of && !rs_is_shift(o->kind)) need |= NEED_NZCV;

    // No observable memory transaction is elided: all guards have
    // already succeeded, and only plain single-owner RAM is eligible.
    // A zero count leaves both the writer ID and its operands intact.
    unsigned skip = 0;
    if (save && rs_variable_shift(o)) {
        put(e, 0x7200101f | ((RS_CX + 1) << 5)); // tst w2, #31
        skip = put(e, 0x54000000 | EQ);
    }
    unsigned value = lower_op(e, o, need, save, location, NULL, 0);
    if (save) imm(e, iterations, id);
    if (keep_of) graph_overflow(e, o, value);
    // The parity calculation replaces NZCV. Capture OF first.
    if (parity_test) parity_flags(e, value);
    if (signed_test && !immediate) cset(e, decision, host_condition(branch->cc));
    if (skip) bind(e, skip, e->n);
}

static unsigned graph_test(Emit *e, const Node *node, const RSOp *o, bool when)
{
    if (node->condition != MATERIALIZED)
        return put(e, 0x54000000 | (node->condition ^ !when));
    if (rs_host_condition(o)) return put(e, (when ? 0x35000000 : 0x34000000) | decision);
    return conditional(e, o, when);
}

// When a branch successor is physically adjacent, lay out the two
// exits so that this successor needs no extra unconditional jump.
static void graph_edge(Emit *e, Node *node, const RSOp *last, unsigned id, bool taken,
                       unsigned next, int charge)
{
    if (taken) {
        imm(e, retired, id | RS_REGION_TAKEN);
        if (last->kind != RS_CALL) charge += (int)rs_branch_cost(last) - (int)last->cycles;
        add(e, budget, budget, -charge);
        if (node->yes != next) node->taken = put(e, 0x14000000);
    } else {
        imm(e, retired, id);
        add(e, budget, budget, -charge);
        if (node->no != next) node->next = put(e, 0x14000000);
    }
}

bool rs_lower_region_as(const RSBlock *const blocks[], unsigned n, RSRegion *g, RSCode *out,
                        unsigned precision)
{
    out->bytes = 0;
    if (!n || n > RS_REGION_NODES) return false;
    Node nodes[RS_REGION_NODES] = {0};
    RSPlan bank = {0};
    unsigned ops = 0, writes = 0;
    uint32_t high = 0;
    g->low = UINT32_MAX;
    g->path = blocks[0]->plan.path;
    g->padding = g->stack = g->fp_math = g->fp_stack = false;
    g->ram = g->fp_empty = g->fp_precision = g->other_precision = 0;
    bool shadow = false;
    for (unsigned j = 0; j < n; ++j) {
        const RSBlock *block = blocks[j];
        Node *node = nodes + j;
        if (!rs_region_node(block) || block->plan.path != g->path ||
            ops + block->plan.count > RS_REGION_OPS) return false;
        RSChainLevel level = block->plan.floating ? RS_CHAIN_AFP :
                             block->plan.bank ? RS_CHAIN_XMM : RS_CHAIN_SCALAR;
        if (level == RS_CHAIN_SCALAR && g->path == RS_USER)
            for (unsigned i = 0; i < block->plan.count; ++i)
                if (graph_product(block->op+i)) level = RS_CHAIN_XMM;
        bool predicate = rs_region_predicate(block);
        bool fp = rs_region_stack(block);
        if (fp || (predicate && block->plan.stack.arithmetic)) {
            unsigned pc = block->plan.stack.precision;
            if (g->fp_precision && g->fp_precision != pc) return false;
            g->fp_precision = pc;
        }
        if (fp) {
            node->flow.count = block->plan.count;
            if (block->plan.stack.compare) node->flow.writes = 1u << RS_AX;
            for (unsigned i = 0; i < block->plan.count; ++i)
                if (block->op[i].kind == RS_MOV && block->op[i].dst < 8)
                    node->flow.writes |= 1u << block->op[i].dst;
            node->flow.ram = block->plan.stack.access;
            g->fp_stack = g->fp_math = true;
        } else if (predicate) {
            node->flow.count = block->plan.count;
            node->flow.writes = 1u << RS_AX;
            if (block->op->kind == RS_MOV) node->flow.writes |= 1u << block->op->dst;
            g->fp_math |= block->plan.stack.arithmetic;
            node->flow.ram = block->plan.stack.access;
            g->fp_empty |= block->plan.stack.empty;
        } else chain_flow(block, &node->flow, g->path, level);
        const RSPlan *v = &node->flow.simd;
        if (node->flow.count != block->plan.count || v->bank != block->plan.bank ||
            v->floating != block->plan.floating) return false;
        // Every output also belongs to the input set. A branch or
        // a failed guard can skip any number of the predicted writes.
        if (bank.bank && v->bank && bank.bank != v->bank) return false;
        bank.bank |= v->bank;
        bank.vector_inputs |= v->vector_inputs;
        bank.vector_outputs |= v->vector_outputs;
        bank.saturates |= v->saturates;
        bank.floating |= v->floating;
        writes |= node->flow.writes;
        g->ram |= node->flow.ram;
        if (block->tag < g->low) g->low = block->tag;
        node->first = ops + 1;
        unsigned size = 0, clocks = 0;
        for (unsigned i = 0; i < node->flow.count; ++i) {
            const RSOp *o = block->op + i;
            g->op[++ops] = *o;
            if (!node->vector_first && (o->kind == RS_PACK || o->kind == RS_XMM_DIRECT))
                node->vector_first = ops;
            if (!node->math_first && rs_chain_math(o))
                node->math_first = ops;
            if (rs_sets(o)) node->writer = i + 1;
            if (node->flow.save[i] && rs_is_shift(o->kind) && o->imm != 1 &&
                !(o->mode & RS_386)) shadow = true;
            if (o->opcode == 0x90) g->padding = true;
            if (region_stack(o)) g->stack = true;
            size += o->len;
            clocks += o->cycles + (rs_variable_shift(o) ? 31 : 0);
            if (i + 1 < node->flow.count) node->prefix += o->cycles;
        }
        const RSOp *last = g->op + ops;
        if (size != block->plan.size || !size ||
            (!predicate && !fp && block->plan.minimum != clocks - last->cycles + 1)) return false;
        node->reserve = clocks - last->cycles + 1;
        node->fallthrough = block->tag + size;
        node->target = rs_dynamic_target(last) ? block->return_hint : node->fallthrough + last->imm;
        if (high < node->fallthrough) high = node->fallthrough;
    }
    g->span = high - g->low;
    g->count = ops;
    bool paged = rs_paged_path(g->path);
    if (g->span > RS_REGION_BYTES || (paged && (g->low & 4095u) + g->span > 4096)) return false;

    Emit storage = { .words = out->words, .path = g->path, .indexed = !paged, .data_base = ram };
    Emit *e = &storage;
    SideExit guards[RS_REGION_OPS + 1];
    g->vectors = bank.bank;
    if (g->vectors && rs_region_fp(g)) return false;
    // A balanced load/compare can share the general stack transaction.
    // Check its empty slots at the actual, possibly nonzero TOP. Retain
    // the smaller predicate lowering for graphs of predicates alone.
    if (g->fp_stack) g->fp_empty = 0;
    // Keep the graph, node order and all side exits identical. The
    // stack emitter rechecks the complete transaction for this width.
    if (precision) {
        if (!g->fp_stack || (precision != 24 && precision != 53 && precision != 64)) return false;
        g->fp_precision = precision;
    }
    g->floating = bank.floating;
    graph_saved(e, true);
    // No vector bank or helper calls in a stack region. Narrow x87
    // operations share one round-to-nearest, gradual-underflow scope.
    // Restore the host even on an entry guard or a zero-visit timeout.
    bool narrow = g->fp_precision == 24 || g->fp_precision == 53;
    if (narrow) {
        put(e, 0xd53b4400 | a); // MRS Xa,FPCR
        put(e, 0xd53b4420 | b);
        access_reg(e, true, 4, a, frame, SLOT(host_fpcr));
        access_reg(e, true, 4, b, frame, SLOT(host_fpsr));
        fp_narrow_control(e);
    }
    if (g->vectors) {
        access_reg(e, true, 4, zr, frame, GRAPH_SLOT(vector_visit));
        access_reg(e, true, 4, zr, frame, GRAPH_SLOT(math_visit));
        vector_bank(e, &bank, false);
    }
    for (unsigned i = 0; i < 8; i += 2) pair(e, false, 4*i, i+1, i+2);
    pair(e, false, SLOT(budget), budget, carry);
    access_reg(e, false, 4, zero, frame, SLOT(zero_value));
    access_reg(e, false, 8, ram, frame, GRAPH_SLOT(ram));
    if (g->path == RS_V86) imm(e, bound, 0x10000 - 2);
    if (paged) access_reg(e, false, 8, pc_base, frame, GRAPH_SLOT(code));
    else {
        imm(e, bound, RS_LOW_SIZE - 4);
        imm(e, pc_base, g->low - 3);
    }
    if (shadow) access_reg(e, false, 4, overflow, frame, GRAPH_SLOT(overflow));
    mov(e, retired, zr);
    mov(e, iterations, zr); // writer ID
    mov(e, visits, zr);
    mov(e, lhs, zr);
    mov(e, rhs, zr);
    SideExit entry = {0};
    g->minimum = nodes[0].reserve;
    g->slot_hint = 0;
    if (g->path == RS_USER && blocks[0]->plan.slot_misses >= RS_SLOT_RETRY) {
        g->base = RS_NONE; // local windows and per-access checks still apply
        g->slot_hint = blocks[0]->plan.slot_hint;
    } else graph_slots(e, g, ops, writes, &entry);
    graph_flow(g, nodes, blocks, n);
    unsigned top[RS_REGION_NODES] = {0};
    unsigned assigned = 1;
    for (unsigned j = 0; g->fp_stack && j < n; ++j) {
        unsigned after = (top[j] + blocks[j]->plan.stack.top + rs_region_pops(blocks[j])) & 7;
        const unsigned successors[] = {nodes[j].no, nodes[j].yes};
        for (unsigned i = 0; i < 2; ++i) {
            unsigned k = successors[i];
            if (k >= n || (assigned & (1u << k))) continue;
            assigned |= 1u << k;
            top[k] = after;
        }
    }
    FPInputs input[RS_REGION_NODES];
    if (g->fp_stack) {
        for (unsigned j = 0; j < n; ++j) input[j] = (FPInputs){0};
        input[0].tops = 1;
        bool changed;
        do {
            changed = false;
            for (unsigned j = 0; j < n; ++j) {
                if (!input[j].tops) continue;
                FPInputs next = input[j];
                if (rs_region_stack(blocks[j]) || rs_region_predicate(blocks[j]))
                    next = fp_success(next, blocks[j], top[j]);
                if (nodes[j].no < n) changed |= fp_join(input + nodes[j].no, next);
                if (nodes[j].yes < n) changed |= fp_join(input + nodes[j].yes, next);
            }
        } while (changed);
    }
    g->header = 0;
    g->repeat = graph_repeat(g, nodes, n);
    // Keep the budget relative to the first cycle on which this node's
    // last instruction could issue. Each edge pays its actual cost and
    // changes that origin in one add. A negative result must exit
    // before executing any part of the next node.
    add(e, budget, budget, -nodes[0].reserve);
    for (unsigned j = 0; j < n; ++j) {
        const RSBlock *block = blocks[j];
        Node *node = nodes + j;
        unsigned last_id = node->first + node->flow.count - 1;
        const RSOp *last = g->op + last_id;
        // Test the worst remaining prefix before any part of this
        // node. Only its final instruction may hit or pass the event.
        node->start = e->n;
        node->timeout = put(e, 0x37000000 | (31 << 19) | budget); // tbnz w9,#31,timeout
        add(e, visits, visits, 1);
        unsigned cycles = 0, offset = block->tag - g->low;
        for (unsigned i = 0; i < node->flow.count; i++) {
            unsigned id = node->first + i;
            g->offset[id] = offset;
            guards[id] = (SideExit){ .cycles = (int)cycles - node->reserve,
                                     .progress = i ? id - 1 : 0 };
            if (g->fp_stack && (rs_region_stack(block) || rs_region_predicate(block)) &&
                (!block->plan.stack.compare || i + 2 < node->flow.count)) {
                if (!i) graph_stack_fp(e, block, node->first, g, top[j], input[j], guards + id);
            } else if (block->plan.stack.compare && i + 2 < node->flow.count) {
                if (!i) graph_predicate(e, block, node->first, g->span, guards + id);
            } else graph_op(e, g, node, i, last, shadow, guards + id);
            cycles += g->op[id].cycles;
            offset += g->op[id].len;
        }
        int used = (int)cycles - node->reserve;
        int yes = used + (node->yes < n ? nodes[node->yes].reserve : 0);
        int no = used + (node->no < n ? nodes[node->no].reserve : 0);
        if (rs_dynamic_target(last)) {
            // b holds the actual, zero-extended guest PC. Never branch
            // to a guest-provided host address. Compare its linear form
            // with the sole prevalidated successor, or leave the graph.
            imm(e, retired, last_id);
            if (node->yes < n) {
                if (g->path < RS_FLAT) {
                    access_reg(e, false, 4, a, frame, GRAPH_SLOT(base) + 4 * RS_CS);
                    op2(e, 0x0b000000, b, b, a);
                }
                imm(e, a, node->target);
                op2(e, 0x6b000000, zr, b, a);
                unsigned miss = put(e, 0x54000000 | NE);
                add(e, budget, budget, -yes);
                node->taken = put(e, 0x14000000);
                bind(e, miss, e->n);
            }
            add(e, budget, budget, -no);
            node->next = put(e, 0x14000000);
            continue;
        }
        bool taken = last->kind == RS_JMP || last->kind == RS_CALL;
        if (region_branch(last) && !taken) {
            taken = node->yes == j + 1;
            unsigned alternate = graph_test(e, node, last, taken);
            graph_edge(e, node, last, last_id, !taken, n + 1, taken ? no : yes);
            bind(e, alternate, e->n);
        }
        graph_edge(e, node, last, last_id, taken, j + 1, taken ? yes : no);
    }
    unsigned done = e->n;
    for (unsigned i = 0; i < entry.guards; i++) bind(e, entry.guard[i], done);
    for (unsigned i = 0; i < 8; i += 2) pair(e, true, 4*i, i+1, i+2);
    pair(e, true, SLOT(budget), budget, carry);
    pair(e, true, SLOT(lhs), lhs, rhs);
    access_reg(e, true, 4, retired, frame, GRAPH_SLOT(last));
    access_reg(e, true, 4, iterations, frame, GRAPH_SLOT(writer));
    access_reg(e, true, 4, visits, frame, GRAPH_SLOT(visits));
    if (shadow) access_reg(e, true, 4, overflow, frame, GRAPH_SLOT(overflow));
    if (g->vectors) vector_bank(e, &bank, true);
    if (narrow) {
        access_reg(e, false, 4, a, frame, SLOT(host_fpcr));
        access_reg(e, false, 4, b, frame, SLOT(host_fpsr));
        put(e, 0xd51b4400 | a);
        put(e, 0xd51b4420 | b);
    }
    graph_saved(e, false);
    put(e, 0xd65f03c0);
    for (unsigned j = 0; j < n; ++j) {
        Node *node = nodes + j;
        bind(e, node->timeout, e->n);
        add(e, budget, budget, node->reserve);
        bind(e, put(e, 0x14000000), done);
        if (node->taken) bind(e, node->taken, node->yes < n ? nodes[node->yes].start : done);
        if (node->next) bind(e, node->next, node->no < n ? nodes[node->no].start : done);
    }
    unsigned no_progress = 0;
    for (unsigned i = 1; i <= ops; ++i) {
        SideExit *side = guards + i;
        if (!side->guards) continue;
        for (unsigned j = 0; j < side->guards; ++j) bind(e, side->guard[j], e->n);
        add(e, budget, budget, -(int)side->cycles);
        unsigned exit = done;
        if (side->progress) imm(e, retired, side->progress);
        else if (no_progress) exit = no_progress;
        else {
            // A guard before the first instruction of a successor
            // keeps the PREV_EIP of the preceding node. Don't count
            // this attempt as a second block when resuming there.
            // With no retired instruction at all, preserve visits=1
            // to distinguish a first-node guard from a frame probe.
            no_progress = e->n;
            bind(e, put(e, 0x34000000 | retired), done);
            add(e, visits, visits, -1);
        }
        unsigned jump = put(e, 0x14000000);
        bind(e, jump, exit);
    }
    if (e->failed) return false;
    out->bytes = 4 * e->n;
    return true;
}
#undef GRAPH_SLOT
