// Static and per-pixel ps_2_x flow. The NT5 parser checks the same graph as
// the host. Only the host supplies the final per-draw constant values.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

enum {
    RS8_PS2F_BLOCK = 0x46325350u, // PS2F, followed by a checked page table
    RS8_PS2D_BLOCK = 0x44325350u,
    RS8_PS2F_IF = 24, RS8_PS2F_REP = 4, RS8_PS2F_CALL = 4, RS8_PS2F_EXEC = 65535,
    RS8_PS2D_DEPTH = 24, RS8_PS2D_VARY = 256, RS8_PS30_LOOP = 512, RS8_PS2D_GRAD = 1u << 24
};

typedef struct {
    unsigned booleans, count[16]; // rep only reads the integer register's x component
} RS8PS2Controls;

typedef struct {
    RS8PS2XHeader program;
    RS8PS2Controls constants;
} RS8PS2FlowHeader;
_Static_assert(sizeof(RS8PS2FlowHeader) <= sizeof(((RS8PS20Code *)0)->code), "PS2F header fits");

typedef struct {
    unsigned short open[RS8_PS2F_IF + RS8_PS2F_REP + RS8_PS2D_DEPTH];
    unsigned depth, loops, ifs, max_loops, max_ifs;
    unsigned varying, max_varying;
    unsigned first, label, returned;
} RS8PS2Block;

static inline unsigned rs8_ps2f_test(const RS8PS2Controls *c, unsigned token)
{
    unsigned b = rs8_vs20_boolean(token);
    return ((c->booleans >> (b & 15)) & 1) ^ (b >> 4);
}

// Control destinations are absolute instruction indices. Counted loops,
// calls and branches never depend on a guest address at execution time.
static inline int rs8_ps2f_emit(RS8PS2Block *b, RS8PSInstruction *ins, unsigned k,
                                const RS8PS2Controls *c, unsigned op, const unsigned *a, unsigned n,
                                int dynamic)
{
    RS8PSInstruction *i = ins + k;
    *i = (RS8PSInstruction){.op = op};
    switch (op) {
    case 25: case 26: { // call / callnz bool / callnz pred
        if (n != op - 24 || !rs8_vs20_flow_arg(a[0], 18, 2048)) return 0;
        unsigned depth = b->varying;
        i->dst = a[0] & 2047;
        if (op == 25 || rs8_vs20_flow_arg(a[1], 14, 16)) {
            i->src[0] = op == 25 || rs8_ps2f_test(c, a[1]);
        } else {
            if (!dynamic || depth == RS8_PS2D_DEPTH || !(i->src[0] = rs8_sm2_predicate(a[1], 1))) return 0;
            i->op |= RS8_PS2D_VARY;
            ++depth;
        }
        i->src[1] = b->ifs | b->loops << 8 | depth << 16;
        return 1;
    }
    case 28: // ret also records the extent and local nesting limits of this function
        if (n || b->depth) return 0;
        i->dst = b->label;
        i->src[0] = b->first;
        i->src[1] = b->max_ifs | b->max_loops << 8 | b->max_varying << 16;
        b->returned = 1;
        return 1;
    case 38: // rep i#
        if (n != 1 || !rs8_vs20_flow_arg(a[0], 7, 16) || b->loops == RS8_PS2F_REP) return 0;
        i->src[0] = c->count[a[0] & 15];
        if (i->src[0] > 255) return 0;
        i->src[1] = b->varying;
        b->open[b->depth++] = (unsigned short)k;
        if (++b->loops > b->max_loops) b->max_loops = b->loops;
        return 1;
    case 40: case 41: // if b#, if p0, if_comp
        if (op == 40 && n == 1 && rs8_vs20_flow_arg(a[0], 14, 16)) {
            if (b->ifs == RS8_PS2F_IF) return 0;
            i->src[0] = rs8_ps2f_test(c, a[0]);
            if (++b->ifs > b->max_ifs) b->max_ifs = b->ifs;
        } else {
            if (!dynamic || b->varying == RS8_PS2D_DEPTH) return 0;
            if (op == 40 && (n != 1 || !(i->src[0] = rs8_sm2_predicate(a[0], 1)))) return 0;
            i->op |= RS8_PS2D_VARY;
            if (++b->varying > b->max_varying) b->max_varying = b->varying;
        }
        b->open[b->depth++] = (unsigned short)k;
        return 1;
    case 39: case 42: case 43: { // endrep / else / endif
        if (n || !b->depth) return 0;
        unsigned start = b->open[--b->depth];
        RS8PSInstruction *begin = ins + start;
        if (op == 39) {
            if ((begin->op & 255) != 38) return 0;
            i->dst = start + 1;
            --b->loops;
        } else {
            unsigned kind = begin->op & 255;
            if (kind != 40 && kind != 41 && !(kind == 42 && op == 43)) return 0;
            i->op |= begin->op & RS8_PS2D_VARY;
            if (op == 42) b->open[b->depth++] = (unsigned short)k;
            else if (i->op & RS8_PS2D_VARY) --b->varying;
            else --b->ifs;
        }
        begin->dst = k + 1;
        return 1;
    }
    case 44: case 45: case 96: { // break, break_comp, breakp
        if (!b->loops || (op == 44 ? n != 0 : !dynamic)) return 0;
        if (op == 96 && (n != 1 || !(i->src[0] = rs8_sm2_predicate(a[0], 1)))) return 0;
        if (op == 45) {
            if (b->varying == RS8_PS2D_DEPTH) return 0;
            if (b->varying + 1 > b->max_varying) b->max_varying = b->varying + 1;
        }
        unsigned at = b->depth;
        while (at && (ins[b->open[at-1]].op & 255) != 38) --at;
        if (!at) return 0;
        RS8PSInstruction *rep = ins + b->open[at-1];
        if (op != 44 || b->varying != rep->src[1]) rep->src[2] = 1;
        return 1;
    }
    default: return 0;
    }
}

// Resolve every call, even in an untaken branch. Acyclic routines can
// be summarized bottom-up within four calls plus the entry point. Track
// static if, rep and call nesting independently across routine boundaries.
static inline int rs8_ps2f_link(RS8PSInstruction *ins, unsigned count)
{
    unsigned pending = 0, divergent = 0, uniform = 0;
    for (unsigned k = 0; k < count; ++k) {
        RS8PSInstruction *i = ins + k;
        unsigned op = i->op & 255;
        // Implicit gradients of temporaries require uniform execution.
        // A conditional break can make even the start of the next
        // iteration divergent. Explicit texldd gradients remain legal.
        if ((op == 40 || op == 41) && (i->op & RS8_PS2D_VARY)) ++divergent;
        if (op == 43 && (i->op & RS8_PS2D_VARY)) --divergent;
        if (op == 38) divergent += i->src[2];
        if (op == 39) divergent -= ins[i->dst - 1].src[2];
        if ((op == 66 || op == 91 || op == 92) && (i->src[0] & 511) < RS8_PS2X_TEMPS) {
            if (divergent || (i->op >> 20)) return 0;
            uniform = RS8_PS2D_GRAD;
        }
        if (op == 28) {
            for (unsigned j = 0; j < k; ++j)
                if (ins[j].op == 28 && ins[j].dst == i->dst) return 0;
            i->src[1] |= uniform;
            uniform = 0;
            ++pending;
        } else if (op == 25 || op == 26) {
            if (divergent || (i->op & RS8_PS2D_VARY)) i->src[1] |= RS8_PS2D_GRAD;
            unsigned j = 0;
            while (j < count && (ins[j].op != 28 || ins[j].dst != i->dst)) ++j;
            if (j == count) return 0;
            i->dst = ins[j].src[0];
            i->src[2] = j;
        }
    }
    for (unsigned pass = 0; pending && pass <= RS8_PS2F_CALL; ++pass) {
        for (unsigned k = 0; k < count; ++k) {
            RS8PSInstruction *ret = ins + k;
            if (ret->op != 28 || ret->src[2]) continue;
            unsigned depth = 1, ifs = ret->src[1] & 255, loops = (ret->src[1] >> 8) & 255;
            unsigned varying = (ret->src[1] >> 16) & 255, need = ret->src[1] & RS8_PS2D_GRAD;
            for (unsigned j = ret->src[0]; j < k; ++j) {
                const RS8PSInstruction *call = ins + j;
                if ((call->op & 255) != 25 && (call->op & 255) != 26) continue;
                const RS8PSInstruction *target = ins + call->src[2];
                if (!target->src[2]) { depth = 0; break; }
                if (target->src[2] >= depth) depth = target->src[2] + 1;
                if (target->src[1] & RS8_PS2D_GRAD) {
                    if (call->src[1] & RS8_PS2D_GRAD) return 0;
                    need = RS8_PS2D_GRAD;
                }
                unsigned limits = call->src[1] + target->src[1];
                if ((limits & 255) > ifs) ifs = limits & 255;
                if (((limits >> 8) & 255) > loops) loops = (limits >> 8) & 255;
                if (((limits >> 16) & 255) > varying) varying = (limits >> 16) & 255;
            }
            if (!depth) continue;
            if (depth > RS8_PS2F_CALL + 1 || ifs > RS8_PS2F_IF ||
                loops > RS8_PS2F_REP || varying > RS8_PS2D_DEPTH) return 0;
            ret->src[1] = ifs | loops << 8 | varying << 16 | need;
            ret->src[2] = depth;
            --pending;
        }
    }
    return !pending;
}
