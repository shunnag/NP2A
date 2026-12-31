// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Integer colour and alpha datapath. See 3dfx Napalm Graphics Engine
// rev 1.13, pp. 100-101 and 147-148. Use the same arithmetic in C and MSL.
// This header is included once for C and once when emitting Metal.
#ifndef RS8_H5_CODE
#define RS8_H5_CODE(...) __VA_ARGS__
#endif
RS8_H5_CODE(
enum { RS8_H5_OP = 0x35000001u };
enum {
    RS8_H5_ZERO, RS8_H5_ONE, RS8_H5_RGB, RS8_H5_A, RS8_H5_TEX, RS8_H5_TEX_A,
    RS8_H5_COLOR, RS8_H5_COLOR_A, RS8_H5_Z, RS8_H5_OTHER, RS8_H5_OTHER_A,
    RS8_H5_DETAIL, RS8_H5_FRACTION, RS8_H5_LIGHT
};

// A and B are independently signed. C and D can select the unmodified
// inputs of those multiplexers. The guest resolves such aliases before
// packing. Each source is an ARGB word or a replicated scalar.
typedef struct {
    unsigned iterated, texel, previous, color, depth, detail, fraction;
} RS8H5Inputs;

static inline unsigned rs8_h5_channel_word(unsigned a, unsigned ma, unsigned b, unsigned mb,
                                           unsigned c, unsigned ci, unsigned d, unsigned di,
                                           unsigned scale, unsigned invert)
{
    return a | (b << 4) | (c << 8) | (d << 12) | (ma << 16) | (mb << 19) |
           (ci << 22) | (di << 23) | (scale << 24) | (invert << 26);
}

static inline unsigned rs8_h5_source(unsigned index, RS8H5Inputs s)
{
    switch (index & 15) {
    case RS8_H5_ONE: return 0xffffffffu;
    case RS8_H5_RGB: return s.iterated;
    case RS8_H5_A: return (s.iterated >> 24) * 0x01010101u;
    case RS8_H5_TEX: return s.texel;
    case RS8_H5_TEX_A: return (s.texel >> 24) * 0x01010101u;
    case RS8_H5_COLOR: return s.color;
    case RS8_H5_COLOR_A: return (s.color >> 24) * 0x01010101u;
    case RS8_H5_Z: return s.depth * 0x01010101u;
    case RS8_H5_OTHER: return s.previous;
    case RS8_H5_OTHER_A: return (s.previous >> 24) * 0x01010101u;
    case RS8_H5_DETAIL: return s.detail * 0x01010101u;
    case RS8_H5_FRACTION: return s.fraction * 0x01010101u;
    case RS8_H5_LIGHT: return (s.texel >> 31) ? s.color : s.iterated;
    default: return 0;
    }
}

static inline int rs8_h5_signed(unsigned mode, int x)
{
    switch (mode & 7) {
    case 1: return x;
    case 2: return 255 - x;
    case 3: return -x;
    case 4: return x - 128;
    default: return 0;
    }
}

static inline unsigned rs8_h5_byte(unsigned word, unsigned a, unsigned b, unsigned c, unsigned d)
{
    int sum = rs8_h5_signed(word >> 16, (int)(a & 255)) + rs8_h5_signed(word >> 19, (int)(b & 255));
    // Bias the signed product by 512.0 to make truncation toward minus
    // infinity explicit. The 9-bit multiplier ranges from 1 through 256.
    int product = sum * (1 + (int)(c & 255));
    int base = ((product + 131072) >> 8) - 512 + (int)(d & 255);
    int scaled = base * (1 << ((word >> 24) & 3));
    unsigned clamped = scaled <= 0 ? 0u : scaled >= 255 ? 255u : (unsigned)scaled;
    return (word & (1u << 26)) ? 255 - clamped : clamped;
}

static inline unsigned rs8_h5_channel(unsigned word, RS8H5Inputs s, int alpha)
{
    unsigned a = rs8_h5_source(word, s), b = rs8_h5_source(word >> 4, s);
    unsigned c = rs8_h5_source(word >> 8, s), d = rs8_h5_source(word >> 12, s);
    if (word & (1u << 22)) c = ~c;
    if (word & (1u << 23)) d = ~d;
    if (alpha) return rs8_h5_byte(word, a >> 24, b >> 24, c >> 24, d >> 24) << 24;
    return rs8_h5_byte(word, a, b, c, d) |
           (rs8_h5_byte(word, a >> 8, b >> 8, c >> 8, d >> 8) << 8) |
           (rs8_h5_byte(word, a >> 16, b >> 16, c >> 16, d >> 16) << 16);
}

static inline unsigned rs8_h5_stage(unsigned rgb, unsigned alpha, RS8H5Inputs s)
{
    return rs8_h5_channel(rgb, s, 0) | rs8_h5_channel(alpha, s, 1);
}
)
#undef RS8_H5_CODE
