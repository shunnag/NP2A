// DX8 pixel program transport. Instruction count, register indices,
// relative texture reads and modifier fields are bounded independently
// by the display driver and host. No dynamic control flow or shader JIT.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "program8.h"
#include "volume8.h"

enum {
    RS8_PS_PROBE = 21, RS8_PS_DRAW, RS8_PS_CASCADE,
    RS8_PS_CONSTANTS = 8, RS8_PS_SAMPLERS = 4, RS8_PS_WORDS = 96,
    RS8_PS_SLOTS = 20, RS8_PS_T = 2, RS8_PS_V = 6, RS8_PS_C = 8,
    RS8_PS14_SLOTS = 2 * (6 + 2 * 8), RS8_PS14_SAMPLERS = 6,
    // The cascade and ps_1_1..1_3 have at most six samplers. Reserve
    // a bit outside their cube and volume masks for a per-stage divide.
    // In a ps_2_0 packet this bit still denotes volume sampler 15.
    RS8_PS_PROJECTED = 1u << 31,
    RS8_PS_H5 = 1u << 30 // only ps_1_4, also volume sampler 14 on ps_2_0
};
typedef struct { unsigned size, code[RS8_PS_WORDS]; } RS8PSCode;
typedef struct { RS8Image face[6]; } RS8Cube;
typedef struct {
    RS8Second fourth;
    unsigned bump2[6], bump3[6];
    unsigned program, maps[4], cubes, constants[8][4];
} RS8PSBinding;
typedef struct { RS8VSDraw vertex; RS8PSBinding pixel; } RS8PSDraw;
// POINTLIST alone extends the packet. Earlier draw prefixes are unchanged.
// NT forwards the D3DRS float bit patterns without using the guest FPU.
typedef struct { unsigned size, minimum, sprite, scale, a, b, c, maximum; } RS8PointState;
typedef struct { RS8PSDraw shader; RS8PointState state; } RS8PointDraw;
_Static_assert(sizeof(RS8PointDraw) <= 4096 && sizeof(RS8PSCode) <= 4096 &&
               sizeof(RS8Cube) <= 4096, "RS3D pixel program transport");

typedef struct { unsigned op, dst, src[3]; } RS8PSInstruction;
typedef struct {
    unsigned count, addressing, coords, samples;
    RS8PSInstruction inst[RS8_PS14_SLOTS];
    unsigned writes_depth;
    // One plus the first instruction of phase two. Zero for 1.0..1.3.
    // A six-stage fixed cascade uses the wide layout with count=0.
    unsigned phase14, address14, bump14;
} RS8PSProgram;

// Older transports keep only the instructions. For 1.2 and 1.3
// include the version in the bounded code array. An old decoder
// will reject the version word before executing any instruction.
enum { RS8_PS12 = 0xffff0102u, RS8_PS13 = 0xffff0103u };

// Word count including opcode and destination. High bit 30 joins
// disjoint RGB/alpha instructions that read the same old registers.
static inline unsigned rs8_ps_length(unsigned token)
{
    switch (token & ~0x40000000u) {
    case 64: case 65: case 66: return 2;
    case 1: case 67: case 68: case 69: case 70: case 71: case 72: case 73:
    case 74: case 77: case 82: case 83: case 84: case 85: case 86: return 3;
    case 2: case 3: case 5: case 8: case 9: case 76: return 4;
    case 4: case 18: case 80: case 88: return 5;
    default: return 0;
    }
}

// Normalize four small register files to r0..r1, t0..t3, v0..v1, c0..c7.
static inline unsigned rs8_ps_reg(unsigned arg)
{
    unsigned bank = (arg >> 28) & 7, n = arg & 0x7ff;
    if ((arg >> 31) && !(arg & 0xf800u)) {
        if (bank == 0 && n < 2) return n;
        if (bank == 1 && n < 2) return RS8_PS_V + n;
        if (bank == 2 && n < 8) return RS8_PS_C + n;
        if (bank == 3 && n < 4) return RS8_PS_T + n;
    }
    return 16;
}

static inline int rs8_ps_decode(RS8PSProgram *out, const RS8PSCode *fn)
{
    unsigned arithmetic = 0, matrix = 0, written = 0, results = 0;
    unsigned compares = 0, unavailable = 0;
    out->count = out->addressing = out->coords = out->samples = out->writes_depth = 0;
    out->phase14 = out->address14 = out->bump14 = 0;
    if (!fn->size || fn->size > RS8_PS_WORDS) return 0;
    unsigned version = fn->code[0] == RS8_PS13 ? 3 : fn->code[0] == RS8_PS12 ? 2 : 1;
    for (unsigned pc = version > 1; pc < fn->size;) {
        const unsigned *p = fn->code + pc;
        unsigned n = rs8_ps_length(*p);
        if (!n || n > fn->size - pc || out->count == RS8_PS_SLOTS) return 0;
        pc += n;
        unsigned op = *p & ~0x40000000u, together = *p & 0x40000000u;
        if ((version < 2 && (op == 9 || op >= 82)) || (version < 3 && op == 84)) return 0;
        unsigned dst = rs8_ps_reg(p[1]), mask = (p[1] >> 16) & 15;
        unsigned shift = (p[1] >> 24) & 15;
        if (dst >= RS8_PS_V || (unavailable & (1u << dst)) || !mask || (p[1] & 0xe00000u) ||
            (shift > 2 && shift != 15)) return 0;
        RS8PSInstruction *i = out->inst + out->count;
        i->op = *p;
        i->dst = dst | (p[1] & 0x0f1f0000u);
        for (unsigned j = 0; j + 2 < n; ++j) {
            unsigned a = p[j + 2], r = rs8_ps_reg(a);
            if (r == 16 || (unavailable & (1u << r)) || (op == 88 && r == dst) ||
                ((a >> 24) & 15) > 8) return 0;
            i->src[j] = r | (a & 0x0fff0000u);
        }
        if ((op >= 64 && op <= 77) || (op >= 82 && op <= 86)) {
            if (out->addressing != out->count || out->addressing == 4 ||
                dst < RS8_PS_T || together || mask != 15 || (p[1] & 0x0f100000u)) return 0;
            unsigned unit = dst - RS8_PS_T;
            if (n > 2) {
                unsigned src = i->src[0] & 255;
                if (src < RS8_PS_T || src >= dst || !(written & (1u << src))) return 0;
                if (n > 3 && (i->src[1] & 255) < RS8_PS_C) return 0;
            }
            // Dependent reads use the original coordinates of the
            // destination. Matrix rows have to be consecutive.
            if (matrix && (unit != ((out->inst[out->count-1].dst & 255) - RS8_PS_T + 1) ||
                (matrix == 1 ? (op != 72 && op != 84) : matrix == 2 ? op != 73 :
                    (op != 74 && op != 76 && op != 77 && op != 86)))) return 0;
            if (op == 71) matrix = 1;
            else if (op == 73) matrix = matrix == 2 ? 3 : 2;
            else {
                if (((op == 72 || op == 84) && matrix != 1) ||
                    ((op == 74 || op == 76 || op == 77 || op == 86) && matrix != 3)) return 0;
                matrix = 0;
            }
            if (op == 84) {
                // texm3x2depth consumes the destination register.
                if (out->writes_depth) return 0;
                out->writes_depth = 1;
                unavailable |= 1u << dst;
            }
            if (op != 69 && op != 70 && op != 82) out->coords |= 1u << unit;
            if (op != 64 && op != 65 && op != 71 && op != 73 && op < 84) out->samples |= 1u << unit;
            if (op == 68) ++arithmetic; // texbeml uses both pipelines
            if (op != 65) written |= 1u << dst;
            ++out->addressing;
        } else {
            if (matrix || (op == 88 && ++compares > 3)) return 0;
            if (together) {
                if (out->count == out->addressing) return 0;
                RS8PSInstruction *prev = i - 1;
                if (op == 9 || prev->op == 9 || (prev->op & 0x40000000u) ||
                    ((prev->dst >> 16) & mask)) return 0;
                // Charge the longer of the paired RGB and alpha operations.
                if (op == 88 && prev->op != 88) ++arithmetic;
            } else arithmetic += (op == 9 || op == 88) ? 2 : 1;
            if (arithmetic > 8) return 0;
            if (dst == 0) results |= mask;
        }
        ++out->count;
    }
    return !matrix && (results & 7);
}

#include "pixel_program14.h"
