// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Included by arm64.c. Multiple entries in the linked cache become
// direct Arm branches within a single bounded, byte-validated region.
// No callbacks, bus transactions or host pointers in the instruction
// stream. x18 remains reserved. x19..x26 are restored on every return.
#include "region.h"
#define GRAPH_SLOT(field) ((unsigned)offsetof(RSChain, field))

enum { retired = 23, overflow = 24, visits = 25, decision = 26 };

typedef struct {
    ChainFlow flow;
    unsigned first, writer, start, timeout, taken, next;
    uint32_t target, fallthrough;
} Node;

static bool region_branch(const RSOp *o)
{
    return o->kind >= RS_JMP && o->kind <= RS_JCXZ;
}

bool rs_region_node(const RSBlock *b)
{
    if (b->mode != (RS_OP32 | RS_AS32) || b->plan.path != RS_FLAT ||
        !b->plan.count || b->plan.count > b->count || !b->plan.size ||
        b->tag > RS_LOW_SIZE - b->plan.size) return false;
    const RSOp *writer = NULL;
    for (unsigned i = 0; i < b->plan.count; i++) {
        const RSOp *o = b->op + i;
        if (region_branch(o)) {
            if (i + 1 != b->plan.count || !(o->mode & RS_OP32)) return false;
            if (rs_host_condition(o) && (!writer || writer->kind > RS_NEG)) return false;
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
    for (unsigned i = 0; i < 8; i += 2)
        put(e, (save ? 0xa9000000 : 0xa9400000) | ((SLOT(saved) / 8 + i) << 15) |
               ((ram + i + 1) << 10) | (ram + i));
}

static void graph_memory(Emit *e, const RSRegion *g, const RSOp *o, SideExit *stop)
{
    // Conservative dword bounds for every width. The last three RAM
    // bytes and writes up to three bytes before the code go through
    // the ordinary, exact-width linked guard. Never enter this path
    // with paging, remapped segments or a masked low address bit.
    address(e, o);
    op2(e, 0x6b000000, zr, a, bound);
    guard_branch(e, stop, HI);
    if (rs_stores(o)) {
        if (o->width == 1) {
            put(e, 0x7100001f | (0x457 << 10) | (a << 5));
            guard_branch(e, stop, EQ);
        }
        op2(e, 0x4b000000, r, a, pc_base);
        put(e, 0x7100001f | ((g->span + 3) << 10) | (r << 5));
        guard_branch(e, stop, CC);
    }
    op2(e, 0x8b000000, ptr, ram, a);
}

// A later variable shift can leave OF unchanged when its count
// exceeds one. Preserve the exact ABI value (sign bit of the previous
// writer's width), including across nodes, only in graphs requiring it.
static void graph_overflow(Emit *e, const RSOp *o)
{
    unsigned k = o->kind, w = o->width;
    if (rs_is_shift(k)) {
        op2(e, 0x4a000000, a, lhs, r); // old ^ new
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

static void graph_op(Emit *e, const RSRegion *g, const Node *node, unsigned i,
                     const RSOp *branch, bool shadow, SideExit *stop)
{
    const ChainFlow *f = &node->flow;
    unsigned id = node->first + i;
    const RSOp *o = g->op + id;
    if (region_branch(o)) return;
    if (rs_memory(o)) graph_memory(e, g, o, stop);
    bool save = f->save[i];
    bool outgoing = save && node->writer == i + 1;
    bool signed_test = outgoing && rs_host_condition(branch);
    unsigned need = f->need[i];
    if (outgoing) need |= rs_sets(o); // C/Z may be consumed across a join
    bool parity_test = signed_test && (branch->cc >> 1) == 5;
    if (signed_test && !parity_test) need |= NEED_NZCV;
    bool keep_of = outgoing && shadow;
    if (keep_of && !rs_is_shift(o->kind)) need |= NEED_NZCV;

    // No observable memory transaction is elided: all guards have
    // already succeeded, and only plain single-owner RAM is eligible.
    // A zero count leaves both the writer ID and its operands intact.
    unsigned skip = 0;
    if (save && rs_variable_shift(o)) {
        put(e, 0x7200101f | ((RS_CX + 1) << 5)); // tst w2, #31
        skip = put(e, 0x54000000 | EQ);
    }
    lower_op(e, o, need, save, ptr, NULL, 0);
    if (save) imm(e, iterations, id);
    if (keep_of) graph_overflow(e, o);
    // The parity calculation replaces NZCV. Capture OF first.
    if (parity_test) parity_flags(e, r);
    if (signed_test) cset(e, decision, host_condition(branch->cc));
    if (skip) bind(e, skip, e->n);
}

static void graph_connect(Emit *e, unsigned site, uint32_t address, const Node nodes[],
                          const RSBlock *const blocks[], unsigned n, unsigned done)
{
    for (unsigned j = 0; j < n; ++j)
        if (blocks[j]->tag == address) { bind(e, site, nodes[j].start); return; }
    bind(e, site, done);
}

bool rs_lower_region(const RSBlock *const blocks[], unsigned n, RSRegion *g, RSCode *out)
{
    out->bytes = 0;
    if (!n || n > RS_REGION_NODES) return false;
    Node nodes[RS_REGION_NODES] = {0};
    unsigned ops = 0;
    uint32_t high = 0;
    g->low = UINT32_MAX;
    g->padding = false;
    bool shadow = false;
    for (unsigned j = 0; j < n; ++j) {
        const RSBlock *block = blocks[j];
        Node *node = nodes + j;
        if (!rs_region_node(block) || ops + block->plan.count > RS_REGION_OPS) return false;
        chain_flow(block, &node->flow, RS_FLAT);
        if (node->flow.count != block->plan.count) return false;
        if (block->tag < g->low) g->low = block->tag;
        node->first = ops + 1;
        unsigned size = 0, clocks = 0;
        for (unsigned i = 0; i < node->flow.count; ++i) {
            const RSOp *o = block->op + i;
            g->op[++ops] = *o;
            if (rs_sets(o)) node->writer = i + 1;
            if (node->flow.save[i] && rs_is_shift(o->kind) && o->imm != 1) shadow = true;
            if (o->opcode == 0x90) g->padding = true;
            size += o->len;
            clocks += o->cycles + (rs_variable_shift(o) ? 31 : 0);
        }
        const RSOp *last = g->op + ops;
        if (size != block->plan.size || !size ||
            block->plan.minimum != clocks - last->cycles + 1) return false;
        node->fallthrough = block->tag + size;
        node->target = node->fallthrough + last->imm;
        if (high < node->fallthrough) high = node->fallthrough;
    }
    g->span = high - g->low;
    if (g->span > RS_REGION_BYTES) return false;

    Emit storage = { .words = out->words, .path = RS_FLAT };
    Emit *e = &storage;
    SideExit guards[RS_REGION_OPS + 1];
    graph_saved(e, true);
    for (unsigned i = 0; i < 8; i += 2) pair(e, false, 4*i, i+1, i+2);
    pair(e, false, SLOT(budget), budget, carry);
    access_reg(e, false, 4, zero, frame, SLOT(zero_value));
    access_reg(e, false, 8, ram, frame, GRAPH_SLOT(ram));
    imm(e, bound, RS_LOW_SIZE - 4);
    imm(e, pc_base, g->low - 3);
    if (shadow) access_reg(e, false, 4, overflow, frame, GRAPH_SLOT(overflow));
    mov(e, retired, zr);
    mov(e, iterations, zr); // writer ID
    mov(e, visits, zr);
    mov(e, lhs, zr);
    mov(e, rhs, zr);
    for (unsigned j = 0; j < n; ++j) {
        const RSBlock *block = blocks[j];
        Node *node = nodes + j;
        unsigned last_id = node->first + node->flow.count - 1;
        const RSOp *last = g->op + last_id;
        // Test the worst remaining prefix before any part of this
        // node. Only its final instruction may hit or pass the event.
        node->start = e->n;
        put(e, 0x7100001f | (block->plan.minimum << 10) | (budget << 5));
        node->timeout = put(e, 0x54000000 | (GE ^ 1));
        add(e, visits, visits, 1);
        unsigned cycles = 0, offset = block->tag - g->low;
        for (unsigned i = 0; i < node->flow.count; i++) {
            unsigned id = node->first + i;
            g->offset[id] = offset;
            guards[id] = (SideExit){ .cycles = cycles, .progress = i ? id - 1 : 0 };
            graph_op(e, g, node, i, last, shadow, guards + id);
            cycles += g->op[id].cycles;
            offset += g->op[id].len;
        }
        add(e, budget, budget, -(int)cycles);
        if (region_branch(last)) {
            unsigned fall = 0;
            if (last->kind != RS_JMP)
                fall = rs_host_condition(last) ? put(e, 0x34000000 | decision)
                                               : conditional(e, last, false);
            imm(e, retired, last_id | RS_REGION_TAKEN);
            add(e, budget, budget, (int)last->cycles - (int)rs_branch_cost(last));
            node->taken = put(e, 0x14000000);
            if (fall) bind(e, fall, e->n);
        }
        if (last->kind != RS_JMP) {
            imm(e, retired, last_id);
            node->next = put(e, 0x14000000);
        }
    }
    unsigned done = e->n;
    for (unsigned i = 0; i < 8; i += 2) pair(e, true, 4*i, i+1, i+2);
    pair(e, true, SLOT(budget), budget, carry);
    pair(e, true, SLOT(lhs), lhs, rhs);
    access_reg(e, true, 4, retired, frame, GRAPH_SLOT(last));
    access_reg(e, true, 4, iterations, frame, GRAPH_SLOT(writer));
    access_reg(e, true, 4, visits, frame, GRAPH_SLOT(visits));
    if (shadow) access_reg(e, true, 4, overflow, frame, GRAPH_SLOT(overflow));
    graph_saved(e, false);
    put(e, 0xd65f03c0);
    for (unsigned j = 0; j < n; ++j) {
        Node *node = nodes + j;
        bind(e, node->timeout, done);
        if (node->taken) graph_connect(e, node->taken, node->target, nodes, blocks, n, done);
        if (node->next) graph_connect(e, node->next, node->fallthrough, nodes, blocks, n, done);
    }
    for (unsigned i = 1; i <= ops; ++i) {
        SideExit *side = guards + i;
        if (!side->guards) continue;
        for (unsigned j = 0; j < side->guards; ++j) bind(e, side->guard[j], e->n);
        add(e, budget, budget, -(int)side->cycles);
        if (side->progress) imm(e, retired, side->progress);
        unsigned jump = put(e, 0x14000000);
        bind(e, jump, done);
    }
    if (e->failed) return false;
    out->bytes = 4 * e->n;
    return true;
}
#undef GRAPH_SLOT
