// Shader model 2.0 vertex program transport and validation. Shared by
// the NT5 DP2 parser and RS-GPU. All references are indices or synchronous
// guest addresses. No executable data or host pointers cross the interface.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "program8.h"

enum {
    RS8_VS20 = 0xfffe0200u, RS8_VS20_CONSTANTS = 256, RS8_VS20_SLOTS = 256,
    RS8_VS20_DEPTH = 4, RS8_VS20_EXEC = 65535,
    RS8_VS20_PAGE = 1024, RS8_VS20_WORDS = 2 * RS8_VS20_PAGE
};

// A size of RS8_VS20 in the old program page selects this header in
// code[]. A non-supporting host would reject that size. The two additional
// reads are independently bounded to 4096 bytes, even for relative MADs.
typedef struct {
    unsigned words, address[2], booleans, integers[16][4];
} RS8VS20Header;
typedef struct { unsigned bits[RS8_VS20_CONSTANTS][4]; } RS8VS20Constants;
typedef struct {
    unsigned count, slots;
    RS8VSInstruction instruction[RS8_VS20_SLOTS];
} RS8VS20Program;
_Static_assert(sizeof(RS8VS20Constants) == 4096 && sizeof(RS8VS20Header) <= RS8_VS_WORDS * 4,
               "RS3D shader 2.0 control pages");

static inline unsigned rs8_vs20_sources(unsigned op)
{
    switch (op) {
    case 35: case 36: case 46: return 1; // abs, nrm, mova
    case 32: case 33: return 2;          // pow, crs
    case 18: case 34: case 37: return 3; // lrp, sgn, sincos
    default: return rs8_vs_sources(op);
    }
}

static inline unsigned rs8_vs20_cost(unsigned op)
{
    switch (op) {
    case 16: case 21: case 23: case 26: case 27: case 32: case 34: case 36:
    case 38: case 40: return 3;
    case 18: case 24: case 25: case 29: case 33: case 39: return 2;
    case 20: case 22: return 4;
    case 37: return 8;
    default: return 1;
    }
}

static inline unsigned rs8_sm2_bank(unsigned t)
{
    return ((t >> 28) & 7) | ((t >> 8) & 24);
}

// Bits 0..8 are the private register index. Bits 10..12 select no
// relative offset (0), a0.xyzw (1..4) or aL (5). Keep the swizzle and
// source modifier separate so adding matrix row offsets cannot carry.
static inline int rs8_vs20_alu(RS8VSInstruction *i, const unsigned *p, unsigned n, unsigned inputs)
{
    unsigned op = i->op, args = rs8_vs20_sources(op);
    if (!args || n < args + 1) return 0;
    unsigned d = *p++, dst = d & 0x7ff, mask = (d >> 16) & 15;
    --n;
    if (!(d >> 31) || (d & 0x0ff0e000u) || !mask) return 0;
    unsigned bank = rs8_sm2_bank(d);
    if ((op == 46) != (bank == 3)) return 0;
    switch (bank) {
    case 0: if (dst >= 12) return 0; break;
    case 3: if (dst) return 0; dst = RS8_VS_ADDR; break;
    case 4: if (dst > 2) return 0; dst += RS8_VS_POS; break;
    case 5: if (dst > 1) return 0; dst += RS8_VS_COLOR; break;
    case 6: if (dst >= 8) return 0; dst += RS8_VS_UV; break;
    default: return 0;
    }
    i->result = (unsigned char)dst;
    i->mask = (unsigned char)mask;
    unsigned rows = op >= 20 && op <= 24 ? rs8_vs20_cost(op) : 1;
    i->rows = (unsigned char)rows;
    for (unsigned j = 0; j < args; ++j) {
        if (!n) return 0;
        unsigned a = *p++, reg = a & 0x7ff, offset = 0;
        --n;
        if (!(a >> 31) || (a & 0x0e00c000u)) return 0;
        unsigned count = j == 1 ? rows : 1;
        bank = rs8_sm2_bank(a);
        if (a & 0x2000) {
            if (!n || bank != 2) return 0;
            unsigned r = *p++, sw = (r >> 16) & 255;
            --n;
            if ((r & 0xff00ffffu) == 0xb0000000u && sw % 85 == 0) offset = 1 + sw / 85;
            else if ((r & 0xff00ffffu) == 0xf0000800u && (!sw || sw == 0xe4)) offset = 5;
            else return 0;
        }
        switch (bank) {
        case 0: if (reg + count > 12) return 0; break;
        case 1: {
            if (reg + count > RS8_VS_INPUTS) return 0;
            unsigned used = ((1u << count) - 1) << reg;
            if ((inputs & used) != used) return 0;
            reg += RS8_VS_V;
            break;
        }
        case 2:
            if (reg + count > RS8_VS20_CONSTANTS) return 0;
            reg += RS8_VS_C;
            break;
        default: return 0;
        }
        i->arg[j] = reg | (offset << 10) | (a & 0x01ff0000u);
    }
    return !n;
}

// The scalar type, index and optional logical NOT are all that a
// flow-control operand can denote. Do not accept relative indexing.
static inline int rs8_vs20_flow_arg(unsigned t, unsigned bank, unsigned max)
{
    unsigned mod = (t >> 24) & 15;
    return (t >> 31) && !(t & 0xe000) && (!mod || (bank == 14 && mod == 13)) &&
           rs8_sm2_bank(t) == bank && (t & 0x7ff) < max;
}

static inline unsigned rs8_vs20_boolean(unsigned t)
{
    return (t & 15) | ((t >> 24) & 15 ? 16 : 0);
}

// Resolve structured control flow and labels once, before touching any
// vertices. Declarations, DEFs, comments, version and END stay in the DDI.
static inline int rs8_vs20_decode(RS8VS20Program *out, const unsigned *words, unsigned size, unsigned inputs)
{
    unsigned short stack[RS8_VS20_SLOTS];
    struct { unsigned short id, target; } labels[RS8_VS20_SLOTS];
    unsigned depth = 0, entries = 0, position = 0, loops = 0;
    int returned = 0;
    out->count = out->slots = 0;
    if (!size || size > RS8_VS20_WORDS) return 0;
    for (unsigned pc = 0; pc < size;) {
        unsigned token = words[pc++], op = token & 0xffff, n = token >> 24;
        if (n > 7 || (token & 0x00ff0000u) || n > size - pc) return 0;
        const unsigned *p = words + pc;
        pc += n;
        if (op == 30) { // label, never fall through into a subroutine
            if (n != 1 || !returned || entries == RS8_VS20_SLOTS ||
                !rs8_vs20_flow_arg(p[0], 18, 2048)) return 0;
            unsigned id = p[0] & 0x7ff;
            for (unsigned j = 0; j < entries; ++j) if (labels[j].id == id) return 0;
            labels[entries].id = (unsigned short)id;
            labels[entries++].target = (unsigned short)out->count;
            returned = 0;
            continue;
        }
        unsigned k = out->count;
        if (returned || k >= RS8_VS20_SLOTS) return 0;
        out->slots += rs8_vs20_cost(op);
        if (out->slots > RS8_VS20_SLOTS) return 0;
        if (op > 255) return 0;
        RS8VSInstruction *i = &out->instruction[out->count++];
        *i = (RS8VSInstruction){.op = (unsigned char)op};
        switch (op) {
        case 0: if (n) return 0; break;
        case 25: case 26: // call, callnz
            if (n != op - 24 || !rs8_vs20_flow_arg(p[0], 18, 2048)) return 0;
            if (n == 2) {
                if (!rs8_vs20_flow_arg(p[1], 14, 16)) return 0;
                i->arg[1] = rs8_vs20_boolean(p[1]);
            }
            i->arg[0] = p[0] & 0x7ff;
            break;
        case 28:
            if (n || depth) return 0;
            returned = 1;
            break;
        case 27: case 38: // loop aL, i# or rep i#
            if (n != (op == 27 ? 2u : 1u) || ++loops > RS8_VS20_DEPTH ||
                (n == 2 && !rs8_vs20_flow_arg(p[0], 15, 1)) ||
                !rs8_vs20_flow_arg(p[n-1], 7, 16)) return 0;
            stack[depth++] = (unsigned short)k;
            i->arg[0] = p[n-1] & 15;
            break;
        case 29: case 39: { // endloop, endrep
            if (n || !depth || !loops) return 0;
            unsigned top = stack[--depth];
            RS8VSInstruction *start = &out->instruction[top];
            if (start->op != (op == 29 ? 27 : 38)) return 0;
            --loops;
            start->arg[1] = k + 1;
            i->arg[0] = top + 1;
            break;
        }
        case 40: // if b#
            if (n != 1 || !rs8_vs20_flow_arg(p[0], 14, 16)) return 0;
            i->arg[0] = rs8_vs20_boolean(p[0]);
            stack[depth++] = (unsigned short)k;
            break;
        case 42: case 43: { // else, endif
            if (n || !depth) return 0;
            RS8VSInstruction *start = &out->instruction[stack[--depth]];
            if (start->op != 40 && !(op == 43 && start->op == 42)) return 0;
            start->arg[1] = k + 1;
            if (op == 42) stack[depth++] = (unsigned short)k;
            break;
        }
        default:
            if (!rs8_vs20_alu(i, p, n, inputs)) return 0;
            if (i->result == RS8_VS_POS) position |= i->mask;
        }
    }
    if (depth || (entries && !returned) || position != 15) return 0;
    for (unsigned k = 0; k < out->count; ++k) {
        RS8VSInstruction *i = &out->instruction[k];
        if (i->op != 25 && i->op != 26) continue;
        unsigned j = 0;
        while (j < entries && labels[j].id != i->arg[0]) ++j;
        if (j == entries) return 0;
        i->arg[0] = labels[j].target;
    }
    return 1;
}
