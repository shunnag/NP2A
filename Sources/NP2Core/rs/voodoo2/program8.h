// RS3D vertex programs. Both sides validate the declaration and instruction
// bounds. The host receives data, never native code or executable memory.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "transform8.h"

enum {
    RS8_VS_PROBE = 19, RS8_VS_DRAW,
    RS8_VS_INPUTS = 16, RS8_VS_CONSTANTS = 96, RS8_VS_SLOTS = 128,
    RS8_VS_WORDS = RS8_VS_SLOTS * 5
};

// Two independent, synchronous reads in addition to the ordinary draw.
// This avoids passing the entire shader through the NT driver on each
// triangle batch. Each individual read fits the ND2 one-page limit.
typedef struct {
    unsigned input[RS8_VS_INPUTS]; // offset in bytes << 8 | (type + 1), zero if unused
    unsigned size, code[RS8_VS_WORDS]; // DX8 words, without version, comments, definitions or END
} RS8VSCode;
typedef struct { unsigned bits[RS8_VS_CONSTANTS][4]; } RS8VSConstants;
typedef struct { unsigned layers, program, constants; } RS8VSBinding;
typedef struct { RS8Triple triple; RS8VSBinding binding; } RS8VSDraw;
_Static_assert(sizeof(RS8VSDraw) <= 4096 && sizeof(RS8VSCode) <= 4096 &&
               sizeof(RS8VSConstants) <= 4096, "RS3D vertex program transport");

// Predecode once per draw. The register numbers below are private to the
// interpreter. Constants are read-only and shared by all vertices.
enum { RS8_VS_V = 12, RS8_VS_POS = 28, RS8_VS_FOG, RS8_VS_SIZE,
       RS8_VS_COLOR, RS8_VS_UV = 33, RS8_VS_ADDR = 41, RS8_VS_C = 128 };
typedef struct {
    unsigned char op, result, mask, rows;
    unsigned arg[3];
} RS8VSInstruction;

static inline unsigned rs8_vs_width(unsigned type)
{
    return type < 4 ? 4 * (type + 1) : type < 7 ? 4 : type == 7 ? 8 : 0;
}

// Direct3D 9 extends the declaration without changing the packed field
// layout. Keep D3DVSD_REG in the DDI 8 parser limited to the first eight.
enum {
    RS8_UBYTE4N = 8, RS8_SHORT2N, RS8_SHORT4N, RS8_USHORT2N, RS8_USHORT4N,
    RS8_UDEC3, RS8_DEC3N, RS8_FLOAT16_2, RS8_FLOAT16_4
};

static inline unsigned rs8_vs_width9(unsigned type)
{
    if (type < RS8_UBYTE4N) return rs8_vs_width(type);
    if (type > RS8_FLOAT16_4) return 0;
    return type == RS8_SHORT4N || type == RS8_USHORT4N || type == RS8_FLOAT16_4 ? 8 : 4;
}

static inline unsigned rs8_vs_sources(unsigned op)
{
    switch (op) {
    case 1: case 6: case 7: case 14: case 15: case 16: case 19: case 78: case 79:
        return 1;
    case 2: case 3: case 5: case 8: case 9: case 10: case 11: case 12: case 13:
    case 17: case 20: case 21: case 22: case 23: case 24:
        return 2;
    case 4: return 3;
    default: return 0;
    }
}

// A matrix instruction consumes consecutive source registers. Validate
// the entire span before folding the register bank into a byte index.
static inline int rs8_vs_decode(RS8VSInstruction *i, const unsigned *p, unsigned left)
{
    if (!left) return 0;
    unsigned op = p[0], n = rs8_vs_sources(op);
    if (!n || n + 2 > left) return 0;
    unsigned d = p[1], dst = d & 0x7ff, mask = (d >> 16) & 15;
    if (!(d >> 31) || (d & 0x0ff0f800u) || !mask) return 0;
    switch ((d >> 28) & 7) {
    case 0: if (dst >= 12) return 0; break;
    case 3: if (op != 1 || dst || !(mask & 1)) return 0; dst = RS8_VS_ADDR; break;
    case 4: if (dst > 2) return 0; dst += RS8_VS_POS; break;
    case 5: if (dst > 1) return 0; dst += RS8_VS_COLOR; break;
    case 6: if (dst >= 8) return 0; dst += RS8_VS_UV; break;
    default: return 0;
    }
    unsigned rows = op == 20 || op == 22 ? 4 : op == 21 || op == 23 ? 3 : op == 24 ? 2 : 1;
    i->op = (unsigned char)op;
    i->result = (unsigned char)dst;
    i->mask = (unsigned char)mask;
    i->rows = (unsigned char)rows;
    for (unsigned j = 0; j < n; ++j) {
        unsigned a = p[2 + j], src = a & 0x7ff;
        unsigned count = j == 1 ? rows : 1;
        if (!(a >> 31) || (a & 0x0e00d800u)) return 0;
        unsigned bank = (a >> 28) & 7;
        if ((a & 0x2000) && bank != 2) return 0;
        switch (bank) {
        case 0: if (src + count > 12) return 0; break;
        case 1: if (src + count > RS8_VS_INPUTS) return 0; src += RS8_VS_V; break;
        case 2:
            if (src + count > RS8_VS_CONSTANTS) return 0;
            src += RS8_VS_C;
            break;
        default: return 0;
        }
        i->arg[j] = src | (a & 0x01ff2000u);
    }
    return 1;
}
