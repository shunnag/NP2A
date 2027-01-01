// Shader model 1.4. Address instructions use a sampler selected by
// the destination number, independent of the source coordinates.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once
#include "glide_h5.h"

enum {
    RS8_PS14 = 0xffff0104u, RS8_PHASE = 0xfffd, RS8_PS14_T = 16,
    RS8_PS14_WORDS = 2 + 2 * (6 * 3 + 2 * 8 * 5)
};

typedef struct {
    unsigned maps[2], bump[2][6];
    RS8Second extra[2];
} RS8PSUpper;

// Only RS8_CASCADE8 reads a second pair of fixed stages. Older packets
// keep their original size even when sent to an eight-stage device.
typedef struct { RS8PSUpper pair[2]; } RS8Cascade8;
_Static_assert(sizeof(RS8Cascade8) <= 4096, "RS-GPU eight-stage transport");

// Separate from the 96-word code array. The first four samplers and
// all eight constants retain their locations in the old draw packet.
typedef struct {
    unsigned size, code[RS8_PS14_WORDS];
    RS8PSUpper upper;
} RS8PS14Code;
_Static_assert(sizeof(RS8PS14Code) <= 4096, "RS-GPU 1.4 program transport");

static inline unsigned rs8_ps14_length(unsigned token)
{
    if (token == RS8_PHASE) return 1;
    switch (token & ~0x40000000u) {
    case 65: case 87: return 2;
    case 1: case 64: case 66: return 3;
    case 2: case 3: case 5: case 8: case 9: case 89: return 4;
    case 4: case 18: case 80: case 88: return 5;
    default: return 0;
    }
}

// r0..r5, v0..v1, c0..c7. Only addressing instructions use t0..t5.
static inline unsigned rs8_ps14_reg(unsigned arg)
{
    unsigned bank = (arg >> 28) & 7, n = arg & 0x7ff;
    if ((arg >> 31) && !(arg & 0xf800u)) {
        if (bank == 0 && n < 6) return n;
        if (bank == 1 && n < 2) return RS8_PS_V + n;
        if (bank == 2 && n < 8) return RS8_PS_C + n;
        if (bank == 3 && n < 6) return RS8_PS14_T + n;
    }
    return 32;
}

static inline int rs8_ps14_decode(RS8PSProgram *out, const RS8PS14Code *fn)
{
    if (!fn->size || fn->size > RS8_PS14_WORDS || fn->code[0] != RS8_PS14) return 0;
    unsigned previous[6] = {0}, written[6] = {0};
    unsigned xyz = 0, xyw = 0, divided = 0, read_color = 0;
    unsigned arithmetic = 0, addressing = 0, phase = 0;
    out->count = out->addressing = out->samples = out->coords = out->writes_depth = 0;
    out->phase14 = out->address14 = out->bump14 = 0;
    for (unsigned pc = 1; pc < fn->size;) {
        const unsigned *p = fn->code + pc;
        unsigned n = rs8_ps14_length(*p);
        if (!n || n > fn->size - pc) return 0;
        pc += n;
        if (*p == RS8_PHASE) {
            // Without a marker the entire shader executes in phase two.
            if (phase || !out->count || pc == fn->size || read_color) return 0;
            out->phase14 = out->count + 1;
            out->addressing = addressing;
            for (unsigned j = 0; j < 6; ++j) {
                written[j] &= 7;
                previous[j] = written[j];
            }
            phase = 1;
            arithmetic = addressing = 0;
            continue;
        }
        if (out->count >= RS8_PS14_SLOTS) return 0;
        unsigned op = *p & 255, together = *p & 0x40000000u;
        unsigned dst = rs8_ps14_reg(p[1]), mask = (p[1] >> 16) & 15;
        if ((dst >= 6 && !(op == 65 && dst >= RS8_PS14_T && dst < RS8_PS14_T + 6)) ||
            !mask || (p[1] & 0xe00000u) || (out->writes_depth && dst == 5)) return 0;
        RS8PSInstruction *i = out->inst + out->count;
        i->op = *p;
        i->dst = dst | (p[1] & 0x0f1f0000u);
        if (op == 64 || op == 65 || op == 66 || op == 87) {
            if (together || arithmetic || ++addressing > 6 || (p[1] & 0x0f100000u)) return 0;
            if (op == 87) {
                if (dst != 5 || mask != 15 || (previous[5] & 3) != 3) return 0;
                out->writes_depth = 1;
            } else if (op == 65) {
                if (mask != 15) return 0;
                if (dst >= RS8_PS14_T) out->coords |= 1u << (dst - RS8_PS14_T);
                else if ((previous[dst] & 7) != 7) return 0;
            } else {
                unsigned reg = rs8_ps14_reg(p[2]), mod = (p[2] >> 24) & 15, sw = (p[2] >> 16) & 63;
                if (reg < 6) {
                    // A dependent lookup reads before any writes of this phase.
                    if (op != 66 || (previous[reg] & 7) != 7 || sw != 0x24 ||
                        (out->writes_depth && reg == 5) || (mod && (mod != 9 || ++divided > 2))) return 0;
                } else {
                    if (reg < RS8_PS14_T || reg >= RS8_PS14_T + 6) return 0;
                    unsigned bit = 1u << (reg - RS8_PS14_T);
                    if (sw == 0x24 && !mod) xyz |= bit;
                    else if (sw == 0x34 && (!mod || mod == 10)) xyw |= bit;
                    else return 0;
                    if (xyw & xyz) return 0;
                    out->coords |= bit;
                }
                i->src[0] = reg | (p[2] & 0x0fff0000u);
                if (op == 66) {
                    if (mask != 15) return 0;
                    out->samples |= 1u << dst;
                } else if (mask != (mod ? 3u : 7u)) return 0;
                written[dst] = mask;
            }
        } else {
            unsigned shift = (p[1] >> 24) & 15;
            if (shift > 3 && shift < 13) return 0;
            for (unsigned j = 0; j + 2 < n; ++j) {
                unsigned a = p[j+2], reg = rs8_ps14_reg(a);
                if (reg >= RS8_PS14_T || ((a >> 24) & 15) > 8 || (out->writes_depth && reg == 5)) return 0;
                if (reg == 6 || reg == 7) read_color = 1;
                i->src[j] = reg | (a & 0x0fff0000u);
            }
            if (op == 89) {
                if (mask != 3 || phase || together || out->bump14) return 0;
                out->bump14 = 1u << dst;
            }
            if (together) {
                if (!arithmetic) return 0;
                const RS8PSInstruction *prev = i - 1;
                if (op == 9 || prev->op == 9 || prev->op == 89 || (prev->op & 0x40000000u) ||
                    ((prev->dst >> 16) & mask)) return 0;
            } else arithmetic += op == 89 ? 2 : 1;
            if (arithmetic > 8) return 0;
            written[dst] |= mask;
        }
        ++out->count;
    }
    if (!phase) {
        if (out->bump14) return 0;
        out->phase14 = 1;
    }
    out->address14 = addressing;
    return (written[0] & 7) != 0;
}
