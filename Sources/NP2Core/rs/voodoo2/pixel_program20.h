// Check ps_2_0, ps_2_b and ps_2_a programs on both
// sides of the PCI interface. No guest pointers survive an accepted draw.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "pixel_program8.h"
#include "program20.h"

enum {
    RS8_PS20 = 0xffff0200u, RS8_PS20_CONSTANTS = 32, RS8_PS20_SAMPLERS = 16,
    RS8_PS20_COORDS = 8, RS8_PS20_TEMPS = 12,
    RS8_PS20_ALU = 64, RS8_PS20_TEX = 32, RS8_PS20_SLOTS = RS8_PS20_ALU + RS8_PS20_TEX,
    // Up to 26 declarations, one destination and up to three sources.
    // DEF is applied to the constant page. Comments and END are stripped.
    RS8_PS20_WORDS = 26*3 + RS8_PS20_ALU*5 + RS8_PS20_TEX*4,
    RS8_PS2A_BLOCK = 0x41325350u, // PS2A, a page marker, not a shader version
    RS8_PS2X = 0xffff0201u, RS8_PS2X_TEMPS = 32, RS8_PS2X_SLOTS = 512,
    RS8_PS2X_PAGE = 1024, RS8_PS2X_WORDS = 26*3 + RS8_PS2X_SLOTS*5,
    // Predicates and explicit gradients cost extra slots. Five words
    // per slot still bounds the entire ps_2_a program.
    RS8_PS2A_QUAD = 1u << 16,
    // Register numbering is host-local. Keep the entire temporary bank
    // contiguous for matrices which span r11 and r12.
    RS8_PS20_COLOR = RS8_PS2X_TEMPS, RS8_PS20_DEPTH, RS8_PS20_V,
    RS8_PS20_T = RS8_PS20_V + 2, RS8_PS20_C = RS8_PS20_T + RS8_PS20_COORDS
};

// A size of RS8_PS2X or RS8_PS2A_BLOCK selects up to three pages of
// tokens. Legacy hosts reject unknown sizes before reading the pages.
typedef struct {
    unsigned words, address[(RS8_PS2X_WORDS + RS8_PS2X_PAGE - 1) / RS8_PS2X_PAGE];
} RS8PS2XHeader;

typedef struct {
    unsigned size, code[RS8_PS20_WORDS];
    unsigned constants[RS8_PS20_CONSTANTS][4];
    unsigned maps[RS8_PS20_SAMPLERS];
    RS8Stage stages[RS8_PS20_SAMPLERS];
    unsigned transform[4], texture[4][16]; // fixed vertex stages 4..7
} RS8PS20Code;
_Static_assert(sizeof(RS8PS20Code) <= 4096, "RS-GPU 2.0 pixel program transport");
#include "pixel_flow20.h"
#include "pixel_program30.h"

typedef struct {
    unsigned count, coords, samples, cubes, writes_depth, dependent, outputs, slots;
    RS8PS30Signature input;
} RS8PS20Info;

static inline unsigned rs8_ps20_args(unsigned op)
{
    switch (op) {
    case 1: case 6: case 7: case 14: case 15: case 19: case 35: case 36: return 1;
    case 2: case 3: case 5: case 8: case 9: case 10: case 11:
    case 20: case 21: case 22: case 23: case 24: case 32: case 33: case 66: return 2;
    case 4: case 18: case 37: case 88: case 90: return 3;
    case 91: case 92: return 1;
    case 93: return 4;
    case 94: return 2;
    default: return 0;
    }
}

// Fold read-only bank indices into the low byte. Check the entire
// consecutive span for matrix operations before adding any row offset.
static inline unsigned rs8_ps20_source(unsigned token, unsigned rows, unsigned declared,
                                        unsigned temps, RS8PS20Info *out)
{
    unsigned n = token & 0x7ff;
    if (!(token >> 31) || (token & 0x0e00e000u)) return ~0u;
    switch (rs8_sm2_bank(token)) {
    case 0: if (n + rows > temps) return ~0u; break;
    case 1:
        if (n + rows > 2) return ~0u;
        n += RS8_PS20_V;
        break;
    case 2:
        if (n + rows > RS8_PS20_CONSTANTS) return ~0u;
        n += RS8_PS20_C;
        break;
    case 3:
        if (n + rows > RS8_PS20_COORDS) return ~0u;
        out->coords |= ((1u << rows) - 1) << n;
        n += RS8_PS20_T;
        break;
    default: return ~0u;
    }
    if (n >= RS8_PS20_V && n < RS8_PS20_C) {
        unsigned mask = ((1u << rows) - 1) << (n - RS8_PS20_V);
        if ((declared & mask) != mask) return ~0u;
    }
    return (token & 0x01ff0000u) | n;
}

// 0 is the inline 2.0 form, 1 accepts the 2.b limits and 2 adds 2.a.
static inline int rs8_ps_parse_mode(RS8PS20Info *out, RS8PSInstruction *instructions,
                                     const unsigned *code, unsigned size, int extended,
                                     const RS8PS2Controls *flow, const RS8PS30Loop *loop)
{
    int sm3 = loop != 0;
    int dynamic = extended == 3 && flow;
    if (sm3 && !dynamic) return 0;
    if (dynamic) extended = 2;
    if ((unsigned)extended > 2) return 0;
    if (flow && (!instructions || extended != 2)) return 0;
    RS8PS2Block block = {.label = ~0u};
    if (size > (sm3 ? RS8_PS30_WORDS : extended ? RS8_PS2X_WORDS : RS8_PS20_WORDS)) return 0;
    unsigned temps = extended ? RS8_PS2X_TEMPS : RS8_PS20_TEMPS;
    *out = (RS8PS20Info){0};
    unsigned declared = 0, samplers = 0, alu = 0, tex = 0, legacy = 0;
    unsigned indices = 0;
    for (unsigned at = 0; at < size;) {
        unsigned token = code[at++], op = token & 0xffff, len = token >> 24 & 15;
        unsigned predicated = token >> 28 & 1;
        if (token >> 29 || len > (sm3 ? 9 : 5) + predicated || len > size - at) return 0;
        if (predicated && (extended != 2 || !op || op == 31 || op == 94)) return 0;
        if (op >= 91 && extended != 2) return 0;
        const unsigned *a = code + at;
        at += len;
        if (op == 95 && !sm3) return 0;
        unsigned control = (token >> 16) & 255;
        int branch_cmp = op == 41 || op == 45;
        if (op == 94 || branch_cmp) {
            if (control < 1 || control > 6) return 0;
        } else if (control && (op != 66 || control > 2)) return 0;
        if (op == 30) { // label, no fallthrough from the preceding routine
            if (!flow || !block.returned || predicated || len != 1 ||
                !rs8_vs20_flow_arg(a[0], 18, 2048)) return 0;
            block = (RS8PS2Block){.label = a[0] & 2047, .first = out->count};
            continue;
        }
        if (block.returned) return 0;
        // Reuse REP's counter and reconvergence. The index applies only
        // to LOOP, and a nested REP preserves its enclosing loop's aL.
        if (sm3 && op == 27) {
            if (predicated || len != 2 || !rs8_vs20_flow_arg(a[0], 15, 1) ||
                !rs8_vs20_flow_arg(a[1], 7, 16)) return 0;
            unsigned unit = a[1] & 15, first = loop->first[unit], step = loop->step[unit];
            alu += 3;
            if (alu + tex > RS8_PS2X_SLOTS || first > 255 || step + 128u > 255 ||
                !rs8_ps2f_emit(&block, instructions, out->count, flow, 38, a+1, 1, dynamic)) return 0;
            instructions[out->count++].op |= RS8_PS30_LOOP | (first << 16) | (step << 24);
            ++indices;
            continue;
        }
        if (sm3 && (op == 29 || op == 39)) {
            if (!block.depth || !!(instructions[block.open[block.depth-1]].op & RS8_PS30_LOOP) != (op == 29))
                return 0;
            if (op == 29) --indices;
            op = 39;
        }
        if (op == 25 || op == 26 || op == 28 || (op >= 38 && op <= 45) || op == 96) {
            unsigned cmp[2];
            if (sm3 && branch_cmp) {
                if (!rs8_ps30_args(a, len, cmp, 2, indices)) return 0;
                a = cmp;
                len = 2;
            }
            alu += (op == 26 || op == 38 || op == 40 || branch_cmp || op == 96) ? 3 :
                   (op == 25 || op == 39) ? 2 : 1;
            if (!flow || predicated || alu + tex > RS8_PS2X_SLOTS ||
                !rs8_ps2f_emit(&block, instructions, out->count, flow, op, a, len, dynamic)) return 0;
            if (branch_cmp) {
                if (len != 2) return 0;
                RS8PSInstruction *i = instructions + out->count;
                i->op |= control << 16;
                for (unsigned j = 0; j < 2; ++j) {
                    i->src[j] = sm3 ? rs8_ps30_source(a[j], 1, declared, op, &out->input, &out->coords) :
                                     rs8_ps20_source(a[j], 1, declared, temps, out);
                    // D3DX encodes the scalar vFace with the identity
                    // swizzle. Ordinary IF/BREAK operands must replicate.
                    if (i->src[j] == ~0u) return 0;
                    if (sm3 && (i->src[j] & 511) == RS8_PS30_FACE) {
                        if ((i->src[j] >> 16) != 0xe4) return 0;
                    } else if (((i->src[j] >> 16) & 255) % 85) return 0;
                }
            }
            ++out->count;
            continue;
        }
        if (op == 31) { // DCL, including optional partial precision / centroid
            if (alu || tex || len != 2 || !(a[0] >> 31) ||
                !(a[1] >> 31) || (a[1] & 0x0f90e000u) || !(a[1] & 0xf0000)) return 0;
            unsigned bank = rs8_sm2_bank(a[1]), n = a[1] & 0x7ff;
            if (bank == 10) {
                unsigned type = (a[0] >> 27) & 15;
                if ((type < 2 || type > 4) || n >= RS8_PS20_SAMPLERS ||
                    (samplers & (1u << n))) return 0;
                samplers |= 1u << n;
                if (type == 3) out->cubes |= 1u << n;
                if (type == 4) out->cubes |= rs8_volume_bit(n);
            } else if (sm3) {
                if (!rs8_ps30_declare(&out->input, &declared, a[0], a[1])) return 0;
            } else {
                if (bank == 3 && n < RS8_PS20_COORDS) {
                    if (a[1] & 0x400000u) out->input.centroid[0] |= 15u << (4*n);
                    n += 2;
                }
                else if (bank != 1 || n >= 2) return 0;
                if (declared & (1u << n)) return 0;
                declared |= 1u << n;
            }
            continue;
        }
        if (!op) {
            if (len || ++alu > (extended ? RS8_PS2X_SLOTS - tex : RS8_PS20_ALU)) return 0;
            continue;
        }
        unsigned args = sm3 && op == 37 ? 1 : op == 95 ? 2 : rs8_ps20_args(op);
        if (op == 95) {
            tex += 2;
        } else if (op == 93) {
            tex += 3;
        } else if (op == 65 || op == 66) {
            // NOTEXINSTRUCTIONLIMIT uses a shared budget. TEXKILL,
            // TEXLDB, projective and cube reads have distinct costs.
            ++tex;
            if (extended) tex += op == 65 ? 1 : control == 2 ? 5 : 0;
        } else {
            alu += op == 90 || op == 91 || op == 92 ? 2 : rs8_vs20_cost(op);
            if (!args) return 0;
        }
        unsigned packed[6];
        if (sm3 && len > args + 1 + predicated) {
            packed[0] = a[0];
            if (predicated) packed[1] = a[1];
            if (!rs8_ps30_args(a + 1 + predicated, len - 1 - predicated,
                               packed + 1 + predicated, args, indices)) return 0;
            a = packed;
            len = args + 1 + predicated;
        }
        if (len != args + 1 + predicated || !(a[0] >> 31) || (a[0] & 0x0fc0e000u) ||
            !(a[0] & 0xf0000)) return 0;
        unsigned dst = a[0] & 0x7ff, bank = rs8_sm2_bank(a[0]);
        RS8PSInstruction i = {.op = op | (control << 16)};
        if (predicated) {
            unsigned pred = rs8_sm2_predicate(a[1], (op == 37 && !sm3) || op == 65);
            if (!pred) return 0;
            i.op |= pred << 20;
            ++alu;
        }
        if (op == 91 || op == 92) out->dependent |= RS8_PS2A_QUAD;
        if (op == 94) {
            if ((a[0] & 0xfff0ffffu) != 0xb0001000u) return 0;
        } else if (op == 65) {
            if (bank != 0 && bank != (sm3 ? 1u : 3u)) return 0;
            unsigned src = (a[0] & 0xf0001fffu) | 0xe40000u;
            dst = sm3 ? rs8_ps30_source(src, 1, declared, op, &out->input, &out->coords) :
                        rs8_ps20_source(src, 1, declared, temps, out);
            if (dst == ~0u) return 0;
            dst &= 255;
        } else if (bank == 0) {
            if (dst >= temps) return 0;
        } else if (bank == 8 && dst < 4 && (sm3 || (op != 66 && op != 93 && op != 95))) {
            // ps_2_0 exports are write-only. Keep the original oC0
            // arithmetic path, including existing driver-generated code.
            // SM2 MRT needs one full MOV per output. SM3 may use ALU,
            // texture operations or several disjoint writes to any output.
            if (sm3 && predicated) return 0;
            if (op != 1 || predicated || (a[0] & 0x00ff0000u) != 0x000f0000u ||
                (a[1] & 0x0fff0000u) != 0x00e40000u || (out->outputs & (1u << dst))) legacy = 1;
            out->outputs |= 1u << dst;
            dst = dst ? RS8_PS20_T - 1 + dst : RS8_PS20_COLOR;
        } else if (bank == 9 && !dst && (sm3 || (op != 66 && op != 93 && op != 95))) {
            dst = RS8_PS20_DEPTH;
            out->writes_depth = 1;
        } else return 0;
        i.dst = (a[0] & 0x001f0000u) | dst;
        for (unsigned j = 0; j < args; ++j) {
            unsigned src = a[1 + predicated + j];
            if ((op == 66 || op == 93 || op == 95) && j < 2) {
                unsigned valid = sm3 && !j ? 0x8000c000u : 0x8f00e000u;
                if ((src & valid) != 0x80000000u) return 0;
                unsigned swizzle = (src >> 16) & 255;
                if (extended != 2 && swizzle != 0xe4) return 0;
                if (j == 1) {
                    unsigned unit = src & 0x7ff;
                    if (rs8_sm2_bank(src) != 10 || unit >= RS8_PS20_SAMPLERS ||
                        !(samplers & (1u << unit))) return 0;
                    out->samples |= 1u << unit;
                    // TEXLDD uses all three packed operands for coordinates
                    // and gradients. Keep its sampler in spare dst bits.
                    i.dst |= (swizzle ^ 0xe4u) << 24;
                    if (op == 93) {
                        i.dst |= unit << 8;
                        continue;
                    }
                    i.src[1] = unit;
                    if (op != 95 && ((i.src[0] & 511) < temps || (i.src[0] & 511) == RS8_PS30_POS))
                        out->dependent |= 1u << unit;
                    if (extended && control != 2)
                        tex += out->cubes & (1u << unit) ? 3 : control ? 2 : 0;
                    break;
                }
                if (!sm3 && rs8_sm2_bank(src) != 0 && rs8_sm2_bank(src) != 3) return 0;
            }
            unsigned rows = j == 1 && op >= 20 && op <= 24 ? rs8_vs20_cost(op) : 1;
            unsigned index = op == 93 && j > 1 ? j - 1 : j;
            if (sm3 && (src & 0x2000) && a != packed) return 0;
            i.src[index] = sm3 ? rs8_ps30_source(src, rows, declared, op, &out->input, &out->coords) :
                                 rs8_ps20_source(src, rows, declared, temps, out);
            if (i.src[index] == ~0u) return 0;
            // D3DX9_42 lowers (face > 0) to CMP with unmodified vFace
            // as the condition. It is not a general arithmetic operand.
            if (sm3 && op == 88 && (i.src[index] & 511) == RS8_PS30_FACE &&
                (j || src != 0x90e41001u)) return 0;
        }
        if (predicated && (op == 66 || op == 91 || op == 92) && (i.src[0] & 511) < temps) return 0;
        if (extended ? alu + tex > RS8_PS2X_SLOTS : (alu > RS8_PS20_ALU || tex > RS8_PS20_TEX)) return 0;
        if (instructions) instructions[out->count] = i;
        ++out->count;
    }
    if (indices || block.depth || (block.first && !block.returned)) return 0;
    if (flow && !rs8_ps2f_link(instructions, out->count)) return 0;
    out->slots = alu + tex;
    out->cubes &= rs8_sampler_mask(out->samples);
    // SM3 can leave any target untouched, including target zero.
    if (sm3) return out->outputs || out->writes_depth;
    // No holes in the SM2 output register sequence, whatever the binding.
    if ((legacy && out->outputs > 1) || (out->outputs & (out->outputs + 1))) return 0;
    return out->outputs || out->writes_depth;
}

static inline int rs8_ps20_parse(RS8PS20Info *out, RS8PSInstruction *instructions,
                                  const unsigned *code, unsigned size, int extended,
                                  const RS8PS2Controls *flow)
{
    return rs8_ps_parse_mode(out, instructions, code, size, extended, flow, 0);
}

static inline int rs8_ps20_stream(RS8PS20Info *out, RS8PSInstruction *instructions,
                                   const unsigned *code, unsigned size, int extended)
{
    return rs8_ps20_parse(out, instructions, code, size, extended, 0);
}

static inline int rs8_ps20_decode(RS8PS20Info *out, RS8PSInstruction *instructions,
                                   const RS8PS20Code *code)
{
    return rs8_ps20_stream(out, instructions, code->code, code->size, 0);
}
