// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Private RS-GPU transport for the three H5 combiners. Only available
// when independently negotiated by Glide, the display driver and host.
#pragma once
#include "glide_h5_math.h"

enum {
    RS8_H5_FACTOR = 0x52354835u,
    RS8_H5_DATA = 0x3f000000u,
    RS8_H5_STAMP = 0x3f004835u,
    RS8_H5_ABI = 0x3f000001u,
    RS8_H5_WORDS = 12,
    RS8_H5_CODE_WORDS = 10
};

// The ordinary ps_1_4 address instructions fetch both samples with
// independent homogeneous W. The private end marker is a valid MOV so
// Direct3D 8 can still validate the shader and track the same bindings.
static inline unsigned rs8_h5_shader(unsigned *out, unsigned mask)
{
    unsigned i = 0;
    out[i++] = 0xffff0104u;
    for (unsigned j = 0; j < 2; ++j) if (mask & (1u << j)) {
        out[i++] = 66;
        out[i++] = 0x800f0000u + j;
        out[i++] = (mask & 2) ? 0xbaf40000u + j : 0xb0e40000u;
    }
    out[i++] = 1;
    out[i++] = 0x800f0000u;
    out[i++] = 0xa0e40007u;
    return i; // not counting END
}

// Verify the entire instruction stream. An ordinary shader can be
// bound while all the preceding Glide constants are still live.
static inline int rs8_h5_matches(const unsigned *code, unsigned size, unsigned mask)
{
    unsigned expected[RS8_H5_CODE_WORDS];
    if (mask > 3 || size != rs8_h5_shader(expected, mask)) return 0;
    for (unsigned j = 0; j < size; ++j) if (code[j] != expected[j]) return 0;
    return 1;
}

// TMU1, TMU0, framebuffer, then chroma source (enable in bit 4)
// and inclusive low/high RGB. Transmit only normal finite floats in
// [0.5,1). Do not rely on NaN payloads or denormals surviving the DDI.
typedef struct {
    unsigned stage[3][3]; // RGB, alpha, constant ARGB
    unsigned key[3];
} RS8H5State;

static inline void rs8_h5_encode(const RS8H5State *state, unsigned out[8][4])
{
    for (unsigned n = 0; n < RS8_H5_WORDS; ++n) {
        unsigned x = n < 9 ? state->stage[n/3][n%3] : state->key[n-9];
        out[n/2][(n&1)*2] = RS8_H5_DATA | (x & 65535);
        out[n/2][(n&1)*2+1] = RS8_H5_DATA | (x >> 16);
    }
    for (unsigned j = 0; j < 4; ++j) out[6][j] = RS8_H5_DATA;
    out[7][0] = RS8_H5_STAMP;
    out[7][1] = RS8_H5_STAMP ^ 65535;
    out[7][2] = RS8_H5_ABI;
    out[7][3] = RS8_H5_ABI ^ 65535;
}

static inline int rs8_h5_identify(unsigned factor, const unsigned stamp[4])
{
    return factor == RS8_H5_FACTOR && stamp[0] == RS8_H5_STAMP && stamp[1] == (RS8_H5_STAMP ^ 65535) &&
           stamp[2] == RS8_H5_ABI && stamp[3] == (RS8_H5_ABI ^ 65535);
}

static inline int rs8_h5_valid_word(unsigned word)
{
    if (word >> 27 || ((word >> 24) & 3) == 3 || ((word >> 16) & 7) > 4 || ((word >> 19) & 7) > 4)
        return 0;
    for (unsigned bit = 0; bit < 16; bit += 4) if (((word >> bit) & 15) > RS8_H5_LIGHT) return 0;
    return 1;
}

static inline int rs8_h5_decode(RS8H5State *state, unsigned factor, const unsigned data[8][4])
{
    if (!rs8_h5_identify(factor, data[7])) return 0;
    for (unsigned j = 0; j < 4; ++j) if (data[6][j] != RS8_H5_DATA) return 0;
    for (unsigned n = 0; n < RS8_H5_WORDS; ++n) {
        unsigned a = data[n/2][(n&1)*2], b = data[n/2][(n&1)*2+1];
        if (a >> 16 != RS8_H5_DATA >> 16 || b >> 16 != RS8_H5_DATA >> 16) return 0;
        unsigned x = (a & 65535) | (b << 16);
        if (n < 9) {
            if (n%3 != 2 && !rs8_h5_valid_word(x)) return 0;
            state->stage[n/3][n%3] = x;
        } else state->key[n-9] = x;
    }
    unsigned key = state->key[0];
    return (!key || (key >= 16 && key <= 16 + RS8_H5_LIGHT)) &&
           !((state->key[1] | state->key[2]) & 0xff000000u);
}
