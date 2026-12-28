// SM3 pixel shader linkage, upper constants and relative addressing.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#pragma once

enum {
    RS8_PS30 = 0xffff0300u, RS8_PS30_INPUTS = 10, RS8_PS30_CONSTANTS = 224,
    RS8_PS30_EXTRA = RS8_PS30_CONSTANTS - RS8_PS20_CONSTANTS,
    RS8_PS30_WORDS = 5 * RS8_PS2X_PAGE, RS8_PS30_EXEC = 65536,
    RS8_PS30_REL = 512, RS8_PS30_POS = 510, RS8_PS30_FACE = 511, RS8_PS30_SCREEN = 0x4004
};
typedef struct {
    unsigned char semantic[RS8_PS30_INPUTS][4];
    unsigned misc, centroid[2];
} RS8PS30Signature;
typedef struct { unsigned first[16], step[16]; } RS8PS30Loop;
// After software VP the NT5 runtime describes signed floats, colours
// and texture sets in VS declaration order. Each component carries
// its source byte offset and one-based D3DDECLTYPE, never an address.
typedef struct { unsigned short field[RS8_PS30_INPUTS][4]; } RS8PS30Post;
typedef struct {
    RS8PS2FlowHeader base;
    unsigned more[2], high;
    RS8PS30Loop loop;
    RS8PS30Post post;
} RS8PS30Header;
_Static_assert(sizeof(RS8PS30Header) <= sizeof(((RS8PS20Code *)0)->code), "PS3 header fits");
_Static_assert(RS8_PS20_C + RS8_PS30_CONSTANTS <= RS8_PS30_POS, "PS3 register layout");

static inline int rs8_ps30_declare(RS8PS30Signature *s, unsigned *declared, unsigned usage, unsigned d)
{
    unsigned bank = rs8_sm2_bank(d), n = d & 0x7ff, mask = (d >> 16) & 15;
    if (bank == 17) { // vPos and vFace have no user semantic
        if (n > 1 || usage != 0x80000000u || (s->misc & (1u << n)) ||
            (n && mask != 15)) return 0;
        s->misc |= 1u << n;
        return 1;
    }
    unsigned id = rs8_semantic30(usage);
    if (bank != 1 || n >= RS8_PS30_INPUTS || !id) return 0;
    for (unsigned i = 0; i < RS8_PS30_INPUTS; ++i)
        for (unsigned j = 0; j < 4; ++j)
            if (s->semantic[i][j] == id) return 0;
    for (unsigned j = 0; j < 4; ++j) if (mask & (1u << j)) {
        if (s->semantic[n][j]) return 0;
        s->semantic[n][j] = (unsigned char)id;
    }
    *declared |= 1u << n;
    // Ordinary and centroid semantics may occupy different components.
    // A colour semantic has implicit centroid interpolation in D3D9.
    if ((d & 0x400000u) || (id & 15) == RS8_SEM_COLOR)
        s->centroid[n >> 3] |= mask << (4 * (n & 7));
    return 1;
}

static inline unsigned rs8_ps30_source(unsigned token, unsigned rows, unsigned declared, unsigned op,
                                      const RS8PS30Signature *input, unsigned *coords)
{
    unsigned n = token & 0x7ff, mod = (token >> 24) & 15;
    int indexed = !!(token & 0x2000);
    unsigned bank = rs8_sm2_bank(token);
    if (!(token >> 31) || (token & 0xc000u) || (mod > 1 && mod != 11 && mod != 12) ||
        (indexed && bank != 1)) return ~0u;
    switch (bank) {
    case 0:
        if (n + rows > RS8_PS2X_TEMPS) return ~0u;
        break;
    case 1: {
        if (n + rows > RS8_PS30_INPUTS) return ~0u;
        unsigned mask = ((1u << rows) - 1) << n;
        if ((declared & mask) != mask) return ~0u;
        *coords |= indexed ? declared : mask;
        n += RS8_PS20_V;
        break;
    }
    case 2:
        if (n + rows > RS8_PS30_CONSTANTS) return ~0u;
        n += RS8_PS20_C;
        break;
    case 17:
        if (n > 1 || rows != 1 || !(input->misc & (1u << n)) ||
            (n && op != 41 && op != 45 && op != 88 && op != 94)) return ~0u;
        n += RS8_PS30_POS;
        break;
    default: return ~0u;
    }
    return (token & 0x0fff0000u) | (indexed ? RS8_PS30_REL : 0) | n;
}

// Only the input bank can use aL. Consume the relative token beside
// its source, never as a second operand or part of the next instruction.
static inline int rs8_ps30_args(const unsigned *p, unsigned n, unsigned *dst, unsigned count,
                                int in_loop)
{
    for (unsigned j = 0; j < count; ++j) {
        if (!n) return 0;
        unsigned token = *p++;
        --n;
        if (token & 0x2000) {
            if (!in_loop || !n || rs8_sm2_bank(token) != 1 ||
                (*p != 0xf0000800u && *p != 0xf0e40800u)) return 0;
            ++p;
            --n;
        }
        dst[j] = token;
    }
    return !n;
}
