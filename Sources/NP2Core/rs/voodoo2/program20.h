// Shader models 2 and 3 vertex program transport and validation. Shared by
// the NT5 DP2 parser and RS-GPU. All references are indices or synchronous
// guest addresses. No executable data or host pointers cross the interface.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "program8.h"

enum {
    RS8_VS20 = 0xfffe0200u, RS8_VS20_CONSTANTS = 256, RS8_VS20_SLOTS = 256,
    RS8_VS20_DEPTH = 4, RS8_VS20_EXEC = 65535,
    RS8_VS2X = 0xfffe0201u, RS8_VS2X_DEPTH = 24, RS8_VS2X_TEMPS = 32,
    // Preserve the shared VS 1.1 register numbers. Map the entire
    // extended temporary bank contiguously, including r11 through r12.
    RS8_VS2X_R = RS8_VS_ADDR + 1, RS8_VS2X_END = RS8_VS2X_R + RS8_VS2X_TEMPS,
    RS8_VS20_PAGE = 1024, RS8_VS20_WORDS = 2 * RS8_VS20_PAGE
};

#include "program30.h"

// A size of RS8_VS20 in the old program page selects this header in
// code[]. A non-supporting host would reject that size. The two additional
// reads are independently bounded to 4096 bytes, even for relative MADs.
typedef struct {
    unsigned words, address[2], booleans, integers[16][4];
} RS8VS20Header;
typedef struct {
    RS8VS20Header base;
    unsigned more[RS8_VS30_PAGES - 2];
    unsigned maps[RS8_VS30_SAMPLERS];
    RS8Stage stages[RS8_VS30_SAMPLERS];
} RS8VS30Header;
typedef struct { unsigned bits[RS8_VS20_CONSTANTS][4]; } RS8VS20Constants;
typedef struct {
    unsigned count, slots, extended;
    RS8VS30Signature output;
    unsigned char predicate[RS8_VS30_SLOTS];
    RS8VSInstruction instruction[RS8_VS30_SLOTS];
} RS8VS20Program;
_Static_assert(RS8_VS2X_END <= RS8_VS_C, "temporary bank and constants must not overlap");
_Static_assert(sizeof(RS8VS20Constants) == 4096 && sizeof(RS8VS30Header) <= RS8_VS_WORDS * 4,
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
    case 38: case 40: case 41: case 45: case 96: return 3;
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
static inline int rs8_vs20_operands(RS8VSInstruction *i, const unsigned *p, unsigned n,
                                    unsigned inputs, unsigned args, int extended)
{
    for (unsigned j = 0; j < args; ++j) {
        if (!n) return 0;
        unsigned a = *p++, reg = a & 0x7ff, offset = 0;
        --n;
        unsigned mod = (a >> 24) & 15;
        if (!(a >> 31) || (a & 0xc000u) ||
            (mod > 1 && !(extended == RS8_VS30_MODE && (mod == 11 || mod == 12)))) return 0;
        unsigned count = j == 1 ? i->rows : 1;
        unsigned bank = rs8_sm2_bank(a);
        if (a & 0x2000) {
            if (!n || (bank != 2 && !(extended == RS8_VS30_MODE && bank == 1))) return 0;
            unsigned r = *p++, sw = (r >> 16) & 255;
            --n;
            if ((r & 0xff00ffffu) == 0xb0000000u && sw % 85 == 0) offset = 1 + sw / 85;
            else if ((r & 0xff00ffffu) == 0xf0000800u && (!sw || sw == 0xe4)) offset = 5;
            else return 0;
        }
        switch (bank) {
        case 0:
            if (reg + count > (extended ? RS8_VS2X_TEMPS : 12u)) return 0;
            if (extended) reg += RS8_VS2X_R;
            break;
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
        i->arg[j] = reg | (offset << 10) | (a & 0x0fff0000u);
    }
    return !n;
}

// p0.xyzw applies a separate mask to each write. Flow control and
// sincos require one component replicated across all four lanes.
static inline unsigned char rs8_sm2_predicate(unsigned t, int scalar)
{
    unsigned sw = (t >> 16) & 255, mod = (t >> 24) & 15;
    if ((t & 0xf000ffffu) != 0xb0001000u || (mod && mod != 13)) return 0;
    unsigned selector = !scalar && sw == 0xe4 ? 5 : sw % 85 == 0 ? 1 + sw / 85 : 0;
    return (unsigned char)(selector && mod ? selector | 8 : selector);
}

static inline unsigned rs8_vs_sources_mode(unsigned op, unsigned mode)
{
    if (mode == RS8_VS30_MODE) {
        if (op == 34 || op == 37) return 1;
        if (op == 95) return 2;
    }
    return rs8_vs20_sources(op);
}

static inline int rs8_vs20_alu(RS8VSInstruction *i, const unsigned *p, unsigned n, unsigned inputs,
                               RS8VS20Program *program, unsigned char *pred)
{
    unsigned extended = program->extended, sm3 = extended == RS8_VS30_MODE;
    unsigned op = i->op, args = rs8_vs_sources_mode(op, extended);
    if (!args || n < args + 1) return 0;
    unsigned d = *p++, dst = d & 0x7ff, mask = (d >> 16) & 15;
    --n;
    unsigned bank = rs8_sm2_bank(d);
    if (!(d >> 31) || (d & (sm3 ? 0x0fe0c000u : 0x0ff0e000u)) || !mask) return 0;
    if (d & 0x2000) {
        if (!n || bank != 6 || !rs8_vs30_indexable(&program->output, dst) ||
            (*p != 0xf0e40800u && *p != 0xf0000800u)) return 0;
        ++p;
        --n;
        mask |= RS8_VS30_INDEX;
    }
    if (pred) {
        if (!n || !(*pred = rs8_sm2_predicate(*p++, op == 37 && !sm3))) return 0;
        --n;
    }
    if (d & 0x100000) mask |= RS8_VS30_SAT;
    if ((op == 46) != (bank == 3)) return 0;
    switch (bank) {
    case 0:
        if (dst >= (extended ? RS8_VS2X_TEMPS : 12u)) return 0;
        if (extended) dst += RS8_VS2X_R;
        break;
    case 3: if (dst || (mask & RS8_VS30_SAT)) return 0; dst = RS8_VS_ADDR; break;
    case 4: if (sm3 || dst > 2) return 0; dst += RS8_VS_POS; break;
    case 5: if (sm3 || dst > 1) return 0; dst += RS8_VS_COLOR; break;
    case 6:
        if (sm3) {
            if (dst >= RS8_VS30_OUTPUTS || (mask & 15 & ~program->output.mask[dst])) return 0;
            dst += RS8_VS30_O;
        } else {
            if (dst >= 8) return 0;
            dst += RS8_VS_UV;
        }
        break;
    default: return 0;
    }
    i->result = (unsigned char)dst;
    i->mask = (unsigned char)mask;
    i->rows = (unsigned char)(op >= 20 && op <= 24 ? rs8_vs20_cost(op) : 1);
    if (op == 95) {
        if (n < 2 || bank != 0) return 0;
        unsigned t = p[n-1], unit = t & 3, type = program->output.sampler[unit];
        if ((t & 0xff00fffcu) != 0xa0000800u || !type) return 0;
        program->output.sampled |= type << (4*unit);
        i->arg[1] = (t & 0x00ff0000u) | unit;
        i->arg[2] = type == 3 ? 5 : 2;
        program->slots += i->arg[2] - 1;
        return program->slots <= RS8_VS30_SLOTS &&
               rs8_vs20_operands(i, p, n - 1, inputs, 1, extended);
    }
    return rs8_vs20_operands(i, p, n, inputs, args, extended);
}

static inline int rs8_vs2x_compare_args(RS8VSInstruction *i, const unsigned *p, unsigned n,
                                       unsigned inputs, unsigned comparison, int extended)
{
    if (comparison < 1 || comparison > 6) return 0;
    if (i->op == 94) {
        if (!n || (*p & 0xfff0ffffu) != 0xb0001000u) return 0;
        i->mask = (unsigned char)((*p++ >> 16) & 15);
        if (!i->mask) return 0;
        --n;
    }
    i->result = (unsigned char)comparison;
    i->rows = 1;
    if (!rs8_vs20_operands(i, p, n, inputs, 2, extended)) return 0;
    if (i->op != 94)
        for (unsigned j = 0; j < 2; ++j)
            if (((i->arg[j] >> 16) & 255) % 85) return 0;
    return 1;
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
// vertices. Keep only SM3 output and sampler declarations in the stream.
// DEFs, comments, version, input declarations and END stay in the DDI.
static inline int rs8_vs20_decode_mode(RS8VS20Program *out, const unsigned *words, unsigned size,
                                      unsigned inputs, int extended)
{
    int sm3 = extended == RS8_VS30_MODE;
    unsigned slots = sm3 ? RS8_VS30_SLOTS : RS8_VS20_SLOTS;
    unsigned short stack[RS8_VS30_SLOTS];
    struct { unsigned short id, target; } labels[RS8_VS30_SLOTS];
    unsigned depth = 0, entries = 0, position = 0, loops = 0, dynamic = 0;
    int returned = 0;
    out->count = out->slots = 0;
    out->extended = extended;
    if (sm3) out->output = (RS8VS30Signature){.position = RS8_VS30_OUTPUTS, .size = RS8_VS30_OUTPUTS};
    if (out->extended > RS8_VS30_MODE || !size || size > (sm3 ? RS8_VS30_WORDS : RS8_VS20_WORDS))
        return 0;
    for (unsigned pc = 0; pc < size;) {
        unsigned token = words[pc++], op = token & 0xffff, n = (token >> 24) & 15;
        unsigned comparison = (token >> 16) & 255, predicated = (token >> 28) & 1;
        if ((token >> 29) || n > 7 + sm3 + predicated || n > size - pc) return 0;
        if (predicated && (!extended || !rs8_vs_sources_mode(op, extended))) return 0;
        if (comparison && op != 41 && op != 45 && op != 94) return 0;
        const unsigned *p = words + pc;
        pc += n;
        if (op == 31 && sm3) {
            if (out->count || n != 2 || !rs8_vs30_declare(&out->output, p[0], p[1])) return 0;
            continue;
        }
        if (op == 30) { // label, never fall through into a subroutine
            if (n != 1 || !returned || entries == slots ||
                !rs8_vs20_flow_arg(p[0], 18, 2048)) return 0;
            unsigned id = p[0] & 0x7ff;
            for (unsigned j = 0; j < entries; ++j) if (labels[j].id == id) return 0;
            labels[entries].id = (unsigned short)id;
            labels[entries++].target = (unsigned short)out->count;
            returned = 0;
            continue;
        }
        unsigned k = out->count;
        if (returned || k >= slots) return 0;
        out->slots += rs8_vs20_cost(op) + predicated;
        if (out->slots > slots) return 0;
        if (op > 255) return 0;
        RS8VSInstruction *i = &out->instruction[out->count++];
        *i = (RS8VSInstruction){.op = (unsigned char)op};
        unsigned char *pred = &out->predicate[k];
        *pred = 0;
        switch (op) {
        case 0: if (n) return 0; break;
        case 25: case 26: // call, callnz
            if (n != op - 24 || !rs8_vs20_flow_arg(p[0], 18, 2048)) return 0;
            if (n == 2) {
                if (rs8_vs20_flow_arg(p[1], 14, 16)) i->arg[1] = rs8_vs20_boolean(p[1]);
                else if (!extended || !(*pred = rs8_sm2_predicate(p[1], 1)) ||
                         dynamic == RS8_VS2X_DEPTH) return 0;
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
        case 40: // if b# or if [!]p0.component
            if (n != 1) return 0;
            if (rs8_vs20_flow_arg(p[0], 14, 16)) i->arg[0] = rs8_vs20_boolean(p[0]);
            else if (!extended || !(*pred = rs8_sm2_predicate(p[0], 1)) ||
                     ++dynamic > RS8_VS2X_DEPTH) return 0;
            stack[depth++] = (unsigned short)k;
            break;
        case 41: // if_comp
            if (!extended || ++dynamic > RS8_VS2X_DEPTH ||
                !rs8_vs2x_compare_args(i, p, n, inputs, comparison, extended)) return 0;
            stack[depth++] = (unsigned short)k;
            break;
        case 42: case 43: { // else, endif
            if (n || !depth) return 0;
            unsigned top = stack[--depth];
            RS8VSInstruction *start = &out->instruction[top];
            if (start->op != 40 && start->op != 41 && !(op == 43 && start->op == 42)) return 0;
            int varying = start->op == 41 || out->predicate[top] || (start->op == 42 && start->mask);
            // IF_COMP uses both source arguments, leaving arg[2] for the jump.
            start->arg[2] = k + 1;
            if (op == 42) {
                i->mask = (unsigned char)varying;
                stack[depth++] = (unsigned short)k;
            } else if (varying) --dynamic;
            break;
        }
        case 44: // break
            if (!extended || !loops || n) return 0;
            break;
        case 45: // break_comp
            if (!extended || !loops || dynamic == RS8_VS2X_DEPTH ||
                !rs8_vs2x_compare_args(i, p, n, inputs, comparison, extended)) return 0;
            break;
        case 96: // breakp
            if (!extended || !loops || n != 1 || !(*pred = rs8_sm2_predicate(p[0], 1))) return 0;
            break;
        case 94: // setp_comp
            if (!extended || !rs8_vs2x_compare_args(i, p, n, inputs, comparison, extended)) return 0;
            break;
        default:
            if (!rs8_vs20_alu(i, p, n, inputs, out, predicated ? pred : 0)) return 0;
            if (i->result == (sm3 ? RS8_VS30_O + out->output.position : RS8_VS_POS))
                position |= i->mask & 15;
        }
    }
    if (depth || dynamic || (entries && !returned) || position != 15) return 0;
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

static inline int rs8_vs20_decode(RS8VS20Program *out, const unsigned *words, unsigned size, unsigned inputs)
{
    return rs8_vs20_decode_mode(out, words, size, inputs, 0);
}
