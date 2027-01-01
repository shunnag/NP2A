// RS-CPU | Exact nearest-even x87 extended arithmetic on AArch64.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
//
// Each Q holds the unsigned significand and sign/exponent in separate
// 64-bit lanes. Use the assembler for these fixed private instruction
// sequences. The emitter copies only instructions between labels 8 and
// 9. No relocations, literal pools, jumps out, calls or guest data.
// Numeric branches within a sequence retain their relative distances.
// x9 is the last operation's inexact flag, x10 the cumulative flag.
// x11..x17,x20,x21 and v26,v27 are free between DTLB probes.
#if defined(__aarch64__) && defined(__clang__)
#define RS87_EMIT(text) do { \
    uintptr_t begin, end; \
    __asm__ volatile("b 9f\n8:\n" text "9:\nadr %0, 8b\nadr %1, 9b\n" \
                     : "=&r"(begin), "=r"(end)); \
    if (end <= begin || (end - begin) % 4 || end - begin > 1024) { e->failed = true; break; } \
    for (; begin < end; begin += 4) { \
        uint32_t word; \
        __builtin_memcpy(&word, (const void *)begin, sizeof word); \
        put(e, word); \
    } \
} while (0)
#else
#define RS87_EMIT(text) do { e->failed = true; } while (0)
#endif

// Reuse the renaming, TLB guards, deferred writes and exit machinery
// of the narrow stack. Even an exact zero keeps its original sign.
static void ext_copy(Emit *e, unsigned dst, unsigned src)
{
    if (dst != src) op2(e, 0x4ea01c00, dst, src, src); // ORR Vd.16B,Vn.16B,Vn.16B
}

static void ext_load(FPStack *f, unsigned dst, unsigned width)
{
    Emit *e = f->e;
    fp_read(f, width, 11);
    f->magnitude[dst] = width == 4 ? 128 : 1024;
    f->significant[dst] = width == 4 ? 24 : 53;
    if (width == 4) {
        RS87_EMIT(
            "ubfx w12,w11,#23,#8\n"
            "lsr w13,w11,#31\n"
            "lsl x11,x11,#40\n"
            "mov w14,#0x3f80\n"
            "cmp w12,#255\n");
    } else {
        RS87_EMIT(
            "ubfx x12,x11,#52,#11\n"
            "lsr x13,x11,#63\n"
            "lsl x11,x11,#11\n"
            "mov w14,#0x3c00\n"
            "cmp w12,#2047\n");
    }
    fp_guard(f, put(e, 0x54000000 | EQ));
    // Reject denormals, but permit either zero. The low bit of the
    // source exponent moved into the explicit bit, so replace it.
    RS87_EMIT(
        "cbz w12,1f\n"
        "orr x11,x11,#0x8000000000000000\n"
        "add w12,w12,w14\n"
        "1: cmp x11,#0\n"
        "ccmp w12,#0,#0,ne\n"
        "orr w12,w12,w13,lsl #15\n"
        "fmov d26,x11\n"
        "mov v26.d[1],x12\n");
    fp_guard(f, put(e, 0x54000000 | EQ));
    ext_copy(e, dst, 26);
}

// FLD m32, FMUL m32. The product needs at most 48 significand
// bits. The two source exponents cannot exhaust the extended range.
// Keep the first operand's bits in S25 until both addresses pass.
// ext_load has already materialized the second value in Q24 (the
// architectural scratch operand) and x11/w12. Never contract an add.
static void ext_product(FPStack *f, unsigned dst)
{
    f->magnitude[dst] = 256;
    f->significant[dst] = 48;
    Emit *e = f->e;
    RS87_EMIT(
        "fmov w13,s25\n"
        "ubfx w14,w13,#23,#8\n"
        "lsr w20,w13,#31\n"
        "eor w20,w12,w20,lsl #15\n"
        "and w20,w20,#0x8000\n"
        "lsl x13,x13,#40\n"
        "cmp w14,#255\n");
    fp_guard(f, put(e, 0x54000000 | EQ));
    RS87_EMIT(
        "cmp x13,#0\n"
        "ccmp w14,#0,#0,ne\n");
    fp_guard(f, put(e, 0x54000000 | EQ)); // subnormal first factor
    RS87_EMIT(
        "mov w9,#0\n"
        "cbz w14,1f\n"
        "cbz x11,1f\n"
        "orr x13,x13,#0x8000000000000000\n"
        "umulh x11,x11,x13\n"
        "and w12,w12,#0x7fff\n"
        "add w12,w12,w14\n"
        "sub w12,w12,#126\n"
        "clz x15,x11\n"
        "lsl x11,x11,x15\n"
        "sub w12,w12,w15\n"
        "orr w20,w20,w12\n"
        "b 2f\n"
        "1: mov x11,#0\n"
        "2: fmov d26,x11\n"
        "mov v26.d[1],x20\n");
    ext_copy(e, dst, 26);
}

// Convert once at the original store, holding the bits in a private
// D register through commit. Keep inexact sticky and hold the latest
// rounding carry in S27. Decline exponent edges, including possible overflow.
static void ext_store(FPStack *f, unsigned dst, unsigned src, unsigned width)
{
    Emit *e = f->e;
    ext_copy(e, 26, src);
    RS87_EMIT(
        "fmov x11,d26\n"
        "umov w12,v26.s[2]\n"
        "and w13,w12,#0x7fff\n"
        "lsr w12,w12,#15\n");
    if (width == 4) {
        RS87_EMIT(
            "mov w14,#0x3f81\n"
            "sub w13,w13,w14\n"
            "lsl w12,w12,#31\n"
            "lsl x14,x11,#24\n"
            "lsr x11,x11,#40\n"
            "lsl x15,x13,#23\n"
            "mov w16,#0xfd\n");
    } else {
        RS87_EMIT(
            "mov w14,#0x3c01\n"
            "sub w13,w13,w14\n"
            "lsl x12,x12,#63\n"
            "lsl x14,x11,#53\n"
            "lsr x11,x11,#11\n"
            "lsl x15,x13,#52\n"
            "mov w16,#0x7fd\n");
    }
    RS87_EMIT(
        "cmp x11,#0\n"
        "csel x15,x15,xzr,ne\n"
        "csel w13,w13,wzr,ne\n"
        // Keep both the working inexact bit and the cumulative PE.
        // Only the final operation that updates C1 can publish a carry.
        "cmp x14,#0\n"
        "orr w17,w9,#16\n"
        "csel w9,w17,w9,ne\n"
        "orr w10,w10,w9\n"
        "and x17,x11,#1\n"
        "cmp x17,#1\n"
        "mov x17,#0x8000000000000000\n"
        "sbcs xzr,x14,x17\n"
        "adc x11,x11,x15\n"
        "cset w17,cs\n"
        "fmov s27,w17\n"
        "orr x11,x11,x12\n"
        "cmp w13,w16\n");
    fp_guard(f, put(e, 0x54000000 | CS));
    put(e, 0x9e670000 | (11 << 5) | dst); // FMOV Dd,X11
}

static void ext_unary(Emit *e, unsigned dst, unsigned m)
{
    if (m == 0xe8) {
        RS87_EMIT(
            "mov x11,#0x8000000000000000\n"
            "mov w12,#0x3fff\n"
            "fmov d26,x11\n"
            "mov v26.d[1],x12\n");
    } else {
        ext_copy(e, 26, dst);
        RS87_EMIT("umov w12,v26.s[2]\n");
        if (m == 0xe0) { RS87_EMIT("eor w12,w12,#0x8000\n"); }
        else { RS87_EMIT("and w12,w12,#0x7fff\n"); }
        RS87_EMIT("mov v26.d[1],x12\n");
    }
    ext_copy(e, dst, 26);
}

// Host sqrt and an approximate reciprocal only seed the integer
// calculation. For the original 128-bit radicand N, certify q^2 <= N
// and N < (q+1)^2. Rounding up then means N-q^2 > q, with no tie.
// As in np2a_f80_sqrt, only a normal double in [1,4) reaches the FPU.
static void ext_sqrt(FPStack *f, unsigned dst)
{
    Emit *e = f->e;
    put(e, 0x9e660000 | (dst << 5) | 11); // FMOV X11,Dd
    put(e, 0x0e143c00 | (dst << 5) | 12); // UMOV W12,Vd.S[2]
    imm(e, 9, 0);
    unsigned zero = put(e, 0xb4000000 | 11); // preserve the sign of zero
    fp_guard(f, put(e, 0x37780000 | 12)); // TBNZ W12,#15
    RS87_EMIT("mrs x13,fpcr\n");
    fp_guard(f, put(e, 0x37600000 | 13)); // TBNZ W13,#12 (inexact trap)
    RS87_EMIT(
        "and w16,w12,#1\n"
        "mov w13,#1024\n"
        "sub w13,w13,w16\n"
        "ubfx x14,x11,#11,#52\n"
        "orr x13,x14,x13,lsl #52\n"
        "mrs x21,fpsr\n"
        "fmov d25,x13\n"
        "fsqrt d26,d25\n"
        "frsqrte d27,d25\n"
        "fmul d25,d25,d27\n"
        "frsqrts d25,d25,d27\n"
        "fmul d27,d27,d25\n"
        "msr fpsr,x21\n"
        // x11:x14 = a.signif << (64 - odd)
        "lsl x14,x11,#63\n"
        "cmp w16,#0\n"
        "csel x14,xzr,x14,eq\n"
        "lsr x17,x11,#1\n"
        "csel x11,x11,x17,eq\n"
        "fmov x15,d26\n"
        "fmov x16,d27\n"
        "lsl x15,x15,#11\n"
        "sub x15,x15,#4096\n"
        "ubfx x16,x16,#21,#31\n"
        "orr x16,x16,#0x80000000\n"
        "mul x20,x15,x15\n"
        "umulh x21,x15,x15\n"
        "subs x20,x14,x20\n"
        "sbc x21,x11,x21\n"
        "extr x17,x21,x20,#32\n"
        "umulh x17,x17,x16\n"
        "add x15,x15,x17\n"
        "mul x20,x15,x15\n"
        "umulh x21,x15,x15\n"
        "subs x20,x14,x20\n"
        "sbc x21,x11,x21\n"
        // Try one more unit, retaining the full 65-bit residual.
        "lsl x13,x15,#1\n"
        "orr x13,x13,#1\n"
        "lsr x14,x15,#63\n"
        "subs x17,x20,x13\n"
        "sbcs x16,x21,x14\n"
        "cinc x15,x15,hs\n"
        "csel x20,x17,x20,hs\n"
        "csel x21,x16,x21,hs\n"
        "lsl x13,x15,#1\n"
        "orr x13,x13,#1\n"
        "lsr x14,x15,#63\n"
        "cmp x20,x13\n"
        "sbcs xzr,x21,x14\n");
    fp_guard(f, put(e, 0x54000000 | CS));
    fp_guard(f, put(e, 0xb6f80000 | 15)); // TBZ X15,#63
    RS87_EMIT(
        "orr x16,x20,x21\n"
        "cmp x16,#0\n"
        "mov w9,#16\n"
        "csel w9,w9,wzr,ne\n"
        "orr w10,w10,w9\n"
        "cmp x15,x20\n"
        "sbcs xzr,xzr,x21\n"
        "cinc x11,x15,lo\n"
        "mov w13,#0x3fff\n"
        "add w12,w12,w13\n"
        "lsr w12,w12,#1\n");
    put(e, 0x9e670000 | (11 << 5) | dst);
    put(e, 0x4e181c00 | (12 << 5) | dst);
    bind(e, zero, e->n);
}

// FRNDINT with nearest-even control. Clear the discarded fraction at
// its original scale, then add a unit when the tail and last bit say
// to round up. A carry out of bit 63 raises the exponent by one.
static void ext_round(Emit *e, unsigned dst)
{
    put(e, 0x9e660000 | (dst << 5) | 11);
    put(e, 0x0e143c00 | (dst << 5) | 12);
    RS87_EMIT(
        "mov w9,#0\n"
        "cbz x11,3f\n"
        "and w13,w12,#0x7fff\n"
        "mov w14,#0x403e\n" // bias + 63
        "subs w13,w14,w13\n"
        "b.le 3f\n"
        "mov x14,#0x8000000000000000\n"
        "cmp w13,#64\n"
        "b.hs 2f\n"
        "neg w15,w13\n"
        "lsl x16,x11,x15\n"
        "cbz x16,3f\n"
        "lsr x11,x11,x13\n"
        "and x17,x11,#1\n"
        "cmp x17,#1\n"
        "sbcs xzr,x16,x14\n"
        "cinc x11,x11,hs\n"
        "lsl x11,x11,x13\n"
        "cmp x11,#0\n"
        "csel x11,x11,x14,ne\n"
        "cinc w12,w12,eq\n"
        "b 1f\n"
        // |x| < 1. Only the interval strictly above 0.5 rounds to 1.
        "2: ccmp x11,x14,#4,eq\n"
        "csel x11,x14,xzr,hi\n"
        "and w12,w12,#0x8000\n"
        "orr w13,w12,#0x3fff\n"
        "csel w12,w13,w12,hi\n"
        "1: mov w9,#16\n"
        "orr w10,w10,w9\n"
        "3:\n");
    put(e, 0x9e670000 | (11 << 5) | dst);
    put(e, 0x4e181c00 | (12 << 5) | dst);
}

// Input significands are normalized or zero. Use the same integer
// residual refinement as np2a_f80_div. Only the final exact remainder
// determines rounding. On an unrepresentable exponent or a zero divisor
// leave the complete x87 expression to the machine's ordinary handler.
static void ext_divide(FPStack *f)
{
    Emit *e = f->e;
    fp_guard(f, put(e, 0xb4000000 | 13)); // CBZ X13
    RS87_EMIT("eor w20,w12,w14\n");
    unsigned zero_input = put(e, 0xb4000000 | 11);
    RS87_EMIT(
        "lsr x16,x13,#32\n"
        "add x16,x16,#1\n"
        "mov x15,#0x8000000000000000\n"
        "udiv x16,x15,x16\n"
        "and w12,w12,#0x7fff\n"
        "and w14,w14,#0x7fff\n"
        "mov w17,#0x3fff\n"
        "sub w12,w12,w14\n"
        "add w12,w12,w17\n"
        // Initial quotient in X15, 128-bit numerator in X11:X14.
        "umulh x17,x11,x16\n"
        "mul x15,x11,x16\n"
        "extr x21,x17,x15,#31\n"
        "extr x15,x17,x15,#32\n"
        "cmp x11,x13\n"
        "csel x15,x21,x15,lo\n"
        "sbc w12,w12,wzr\n"
        "lsl x14,x11,#63\n"
        "csel x14,xzr,x14,lo\n"
        "lsr x17,x11,#1\n"
        "csel x11,x11,x17,lo\n"
        // First correction from the upper part of a < 2^99 residual.
        "mul x21,x15,x13\n"
        "umulh x17,x15,x13\n"
        "subs x21,x14,x21\n"
        "sbc x17,x11,x17\n"
        "extr x17,x17,x21,#36\n"
        "mul x21,x17,x16\n"
        "umulh x17,x17,x16\n"
        "extr x17,x17,x21,#59\n"
        "add x15,x15,x17\n"
        // Refine once more. This product fits in one word.
        "mul x21,x15,x13\n"
        "umulh x17,x15,x13\n"
        "subs x21,x14,x21\n"
        "sbc x17,x11,x17\n"
        "extr x17,x17,x21,#60\n"
        "mul x17,x17,x16\n"
        "add x15,x15,x17,lsr #35\n"
        // Resolve a possible last unit and certify 0 <= rem < divisor.
        "mul x21,x15,x13\n"
        "umulh x17,x15,x13\n"
        "subs x21,x14,x21\n"
        "sbc x17,x11,x17\n"
        "subs x14,x21,x13\n"
        "sbcs x17,x17,xzr\n"
        "cinc x11,x15,hs\n"
        "csel x21,x14,x21,hs\n"
        "csel x17,x17,xzr,hs\n"
        "cmp x17,#0\n"
        "ccmp x21,x13,#2,eq\n");
    fp_guard(f, put(e, 0x54000000 | CS));
    fp_guard(f, put(e, 0xb6f80000 | 11)); // TBZ X11,#63
    // rem compared with divisor - rem avoids overflowing 2 * rem.
    RS87_EMIT(
        "sub x14,x13,x21\n"
        "cmp x21,x14\n"
        "cset x15,hs\n"
        "lsl x15,x15,#63\n"
        "ccmp x21,#0,#4,ne\n"
        "cinc x15,x15,ne\n");
    unsigned done = put(e, 0x14000000);
    bind(e, zero_input, e->n);
    imm(e, 12, 0);
    imm(e, 15, 0);
    bind(e, done, e->n);
}

// A and B use x11/w12 and x13/w14. Form the upper word of the
// normalized result in x11, its tail in x15, exponent in w12 and
// sign in bit 15 of w20. Keep all 128 bits up to the final rounding.
static void ext_binary(FPStack *f, unsigned group, unsigned dst, unsigned u, unsigned v)
{
    Emit *e = f->e;
    put(e, 0x9e660000 | (u << 5) | 11); // FMOV X11,Du
    put(e, 0x0e143c00 | (u << 5) | 12); // UMOV W12,Vu.S[2]
    put(e, 0x9e660000 | (v << 5) | 13);
    put(e, 0x0e143c00 | (v << 5) | 14);
    // For finite nonzero values track |unbiased exponent| locally.
    // Products and quotients combine the bounds with room for rounding.
    // Addition cannot cancel below the smaller operand's least unit
    // (its exponent minus 63). A signed zero needs no range bound.
    unsigned a_exp = f->magnitude[u], b_exp = f->magnitude[v];
    unsigned bound = group == 1 || group >= 6 ? a_exp + b_exp + 2 :
                     (a_exp > b_exp ? a_exp : b_exp) + 64;
    unsigned a_bits = f->significant[u], b_bits = f->significant[v];
    f->significant[dst] = 0;
    bool proven = a_exp && b_exp && bound < 16382;
    if (group == 1 && proven && a_bits && b_bits && a_bits + b_bits <= 64) {
        // All product bits are in UMULH. A zero input has CLZ=64 and
        // a zero output, with the independent XOR sign preserved.
        f->significant[dst] = a_bits + b_bits;
        f->magnitude[dst] = (uint16_t)bound;
        RS87_EMIT(
            "umulh x11,x11,x13\n"
            "eor w20,w12,w14\n"
            "and w12,w12,#0x7fff\n"
            "and w14,w14,#0x7fff\n"
            "add w12,w12,w14\n"
            "mov w16,#0x3ffe\n"
            "sub w12,w12,w16\n"
            "clz x15,x11\n"
            "lsl x11,x11,x15\n"
            "sub w12,w12,w15\n"
            "and w20,w20,#0x8000\n"
            "cmp x11,#0\n"
            "csel w12,w12,wzr,ne\n"
            "orr w12,w12,w20\n"
            "mov w9,#0\n");
        put(e, 0x9e670000 | (11 << 5) | dst);
        put(e, 0x4e181c00 | (12 << 5) | dst);
        return;
    }
    if (group >= 6) {
        ext_divide(f);
    } else if (group == 1) {
        RS87_EMIT(
            "eor w20,w12,w14\n"
            "cbz x11,1f\n"
            "cbz x13,1f\n"
            "and w12,w12,#0x7fff\n"
            "and w14,w14,#0x7fff\n"
            "umulh x16,x11,x13\n"
            "mul x15,x11,x13\n"
            "add w12,w12,w14\n"
            "mov w17,#0x3fff\n"
            "sub w12,w12,w17\n"
            "extr x11,x16,x15,#63\n"
            "lsl x17,x15,#1\n"
            "tst x16,#0x8000000000000000\n"
            "csel x11,x16,x11,ne\n"
            "csel x15,x15,x17,ne\n"
            "cinc w12,w12,ne\n"
            "b 3f\n"
            "1: mov x11,#0\n"
            "mov x15,#0\n"
            "mov w12,#0\n"
            "3:\n");
    } else {
        if (group >= 4) { RS87_EMIT("eor w14,w14,#0x8000\n"); }
        // Put the larger magnitude first. In the equal-exponent
        // case, adding the two integer bits always generates a carry.
        RS87_EMIT(
            "eor w21,w12,w14\n"
            "and w16,w12,#0x7fff\n"
            "and w17,w14,#0x7fff\n"
            // Subtract the concatenated magnitudes to compare both
            // words, including a tie on the exponent, with one carry.
            "subs xzr,x11,x13\n"
            "sbcs wzr,w16,w17\n"
            "csel w20,w12,w14,hs\n"
            "sub w14,w16,w17\n"
            "csel w12,w16,w17,hs\n"
            "cneg w14,w14,lo\n"
            "csel x16,x11,x13,hs\n"
            "csel x13,x13,x11,hs\n"
            "mov x11,x16\n"
            "mov x15,#0\n"
            "cbnz x13,3f\n"
            "cbnz x11,7f\n"
            "bic w20,w20,w21\n" // -0 only for two negative zeros
            "b 7f\n"
            "3: cmp w14,#64\n"
            "b.hs 4f\n"
            "lsr x16,x13,x14\n"
            // Rotate the discarded fraction to the top and clear the
            // aligned high word. At distance zero this also gives zero.
            "ror x15,x13,x14\n"
            "eor x15,x15,x16\n"
            // Select +/-B using two's complement across both words.
            // An unsigned carry normalizes only a sum, never a difference.
            "sbfx x17,x21,#15,#1\n"
            "eor x16,x16,x17\n"
            "eor x15,x15,x17\n"
            "cmp x17,#1\n"
            "adcs x15,x15,xzr\n"
            "adcs x11,x11,x16\n"
            // Normalize from a uniform 128-bit window. As |A|>=|B|,
            // subtraction always produces a carry. Add that carry to
            // its sign mask (-1 for a subtraction, 0 for an addition)
            // to isolate bit 128 without a conditional select. The
            // alignment shift was <=63: bit zero of the sum is exact 0.
            "adc x16,x17,xzr\n"
            "extr x15,x11,x15,#1\n"
            "extr x11,x16,x11,#1\n"
            "add w12,w12,#1\n"
            "cbz x11,5f\n"
            "clz x17,x11\n"
            // Shift by 1 then 63 - clz, allowing a full 64-bit shift.
            "lsr x16,x15,#1\n"
            "mvn w14,w17\n"
            "lsr x16,x16,x14\n"
            "lsl x11,x11,x17\n"
            "orr x11,x11,x16\n"
            "lsl x15,x15,x17\n"
            "sub w12,w12,w17\n"
            "b 7f\n"
            // At a power of two the lower neighbour is only half
            // an ulp away. Only gaps of 66 or more are always sticky.
            "4: cmp w14,#66\n"
            "b.hs 6f\n"
            // Keep all 64 tail bits at gap 64. At gap 65 merge the
            // lost low bit into sticky. A subtract below a power of
            // two needs one more left shift before rounding.
            "and x17,x13,#1\n"
            "orr x17,x17,x13,lsr #1\n"
            "cmp w14,#64\n"
            "csel x15,x13,x17,eq\n"
            "tbz w21,#15,7f\n"
            "neg x15,x15\n"
            "sub x11,x11,#1\n"
            "tbnz x11,#63,7f\n"
            "extr x11,x11,x15,#63\n"
            "lsl x15,x15,#1\n"
            "sub w12,w12,#1\n"
            "b 7f\n"
            // Cancellation can leave the entire magnitude in the
            // lower word. This path has no discarded bits either.
            "5: cbz x15,0f\n"
            "clz x14,x15\n"
            "lsl x11,x15,x14\n"
            "mov x15,#0\n"
            "sub w12,w12,#64\n"
            "sub w12,w12,w14\n"
            "b 7f\n"
            "0: mov w12,#0\n"
            "mov w20,#0\n" // exact cancellation is +0
            "b 7f\n"
            "6: mov x15,#1\n"
            "7:\n");
    }
    if (!proven) {
        f->magnitude[dst] = 0;
        // Reject an out-of-range normalized exponent before rounding.
        // A sticky inexact bit is not a rounding bit at an exact tie.
        RS87_EMIT(
            "sub w16,w12,#1\n"
            "cmp x11,#0\n"
            "mov w17,#0x7ffd\n"
            "ccmp w16,w17,#0,ne\n");
        fp_guard(f, put(e, 0x54000000 | CS));
    } else f->magnitude[dst] = (uint16_t)bound;
    RS87_EMIT(
        "cmp x15,#0\n"
        "mov w9,#16\n"
        "csel w9,w9,wzr,ne\n"
        "orr w10,w10,w9\n"
        // Round to nearest even. Borrow one at half for an even
        // retained word. A carry out of its increment renormalizes.
        // X11 is normalized or zero. Adding its low bit shifted
        // into the integer bit puts exactly that low bit into C.
        "mov x17,#0x8000000000000000\n"
        "adds xzr,x11,x11,lsl #63\n"
        "sbcs xzr,x15,x17\n"
        "adcs x11,x11,xzr\n"
        "csel x11,x17,x11,cs\n"
        "cinc w12,w12,cs\n"
        "and w20,w20,#0x8000\n"
        "orr w12,w12,w20\n");
    put(e, 0x9e670000 | (11 << 5) | dst); // FMOV Dd,X11
    put(e, 0x4e181c00 | (12 << 5) | dst); // INS Vd.D[1],X12
}

// Both operands are finite normals or signed zeros. Sign-extend
// bit 15 to reverse both magnitude words for a negative number.
// Bias only the high word for the final unsigned comparison.
// Inputs are Q23 (entry TOP-1) and Q24 (FCOMP memory operand).
static void ext_predicate(Emit *e)
{
    RS87_EMIT(
        "fmov x11,d23\n"
        "umov w12,v23.h[4]\n"
        "fmov x13,d24\n"
        "umov w14,v24.h[4]\n"
        "cmp x11,#0\n"
        "csel w12,wzr,w12,eq\n"
        "cmp x13,#0\n"
        "csel w14,wzr,w14,eq\n"
        "sbfx x15,x12,#15,#1\n"
        "sbfx x16,x14,#15,#1\n"
        "eor x11,x11,x15\n"
        "eor w12,w12,w15\n"
        "eor w12,w12,#0x80000000\n"
        "eor x13,x13,x16\n"
        "eor w14,w14,w16\n"
        "eor w14,w14,#0x80000000\n"
        "cmp w12,w14\n"
        "b.ne 1f\n"
        "cmp x11,x13\n"
        "1: cset w12,lo\n"
        "cset w13,eq\n"
        "lsl w12,w12,#8\n"
        "orr w12,w12,w13,lsl #14\n");
}

// Sum of three m32 products at PC64. The three pairs are gathered
// with their original DTLB checks into lanes 0..2 of Q25 and Q26.
// Lane 3 duplicates lane 0 for the reductions. Q6/Q7 are available
// only in a transaction with neither deferred stores nor a MOV prefix.
// Use integer NEON operations only, including on signed zeros.
static void ext_dot(FPStack *f, unsigned dst, unsigned popped, bool keep)
{
    f->magnitude[dst] = 384;
    f->significant[dst] = 0;
    if (popped) f->significant[popped] = 48;
    f->significant[24] = keep ? 24 : 0;
    if (popped) f->magnitude[popped] = 256;
    f->magnitude[24] = keep ? 128 : 0;
    Emit *e = f->e;
    if (keep) { RS87_EMIT("umov w21,v26.s[2]\n"); }
    // Strip the sign, rotate E=255 and E=0 to the lowest two bins.
    // Exempt exact signed zeros. Reject every other value in the bins.
    RS87_EMIT(
        "shl v6.4s,v25.4s,#1\n"
        "shl v7.4s,v26.4s,#1\n"
        "movi v27.4s,#1,lsl #24\n"
        "cmeq v24.4s,v6.4s,#0\n"
        "add v6.4s,v6.4s,v27.4s\n"
        "orr v6.16b,v6.16b,v24.16b\n"
        "cmeq v24.4s,v7.4s,#0\n"
        "add v7.4s,v7.4s,v27.4s\n"
        "orr v7.16b,v7.16b,v24.16b\n"
        "umin v27.4s,v6.4s,v7.4s\n"
        "uminv s27,v27.4s\n"
        "fmov w11,s27\n"
        "lsr w11,w11,#25\n");
    fp_guard(f, put(e, 0x34000000 | 11)); // CBZ W11
    // E is the maximum exponent sum of nonzero products. Their
    // unsigned 24x24-bit mantissas scale by 2^(13 - (E - ei)).
    // Hence even the sum of three magnitudes fits a signed int64,
    // and no bit in either scalar FADDP could have rounded.
    RS87_EMIT(
        "ushr v6.4s,v25.4s,#23\n"
        "ushr v7.4s,v26.4s,#23\n"
        "bic v6.4s,#1,lsl #8\n"
        "bic v7.4s,#1,lsl #8\n"
        "umin v24.4s,v6.4s,v7.4s\n"
        "add v6.4s,v6.4s,v7.4s\n"
        "cmeq v24.4s,v24.4s,#0\n"
        "bic v6.16b,v6.16b,v24.16b\n"
        "umaxv s7,v6.4s\n"
        "fmov w12,s7\n"
        "dup v7.4s,v7.s[0]\n"
        "sub v7.4s,v7.4s,v6.4s\n"
        "bic v7.16b,v7.16b,v24.16b\n"
        "umaxv s27,v7.4s\n"
        "fmov w11,s27\n"
        "cmp w11,#13\n");
    fp_guard(f, put(e, 0x54000000 | HI));
    RS87_EMIT(
        "eor v6.16b,v25.16b,v26.16b\n"
        "sshr v6.4s,v6.4s,#31\n"
        "shl v25.4s,v25.4s,#9\n"
        "shl v26.4s,v26.4s,#9\n"
        "ushr v25.4s,v25.4s,#9\n"
        "ushr v26.4s,v26.4s,#9\n"
        "orr v25.4s,#0x80,lsl #16\n"
        "orr v26.4s,#0x80,lsl #16\n"
        "bic v25.16b,v25.16b,v24.16b\n"
        "eor v25.16b,v25.16b,v6.16b\n"
        "sub v25.4s,v25.4s,v6.4s\n"
        "movi v27.4s,#13\n"
        "sub v7.4s,v27.4s,v7.4s\n"
        "smull v27.2d,v25.2s,v26.2s\n"
        "smull2 v26.2d,v25.4s,v26.4s\n"
        "ushll v25.2d,v7.2s,#0\n"
        "ushll2 v7.2d,v7.4s,#0\n"
        "sshl v27.2d,v27.2d,v25.2d\n"
        "sshl v26.2d,v26.2d,v7.2d\n"
        "addp d27,v27.2d\n"
        "uminv s24,v6.4s\n"
        "fmov w17,s24\n"
        "fmov x11,d27\n"
        "fmov x13,d26\n"
        // Each signed term is now multiplied by 2^(E - 313).
        "mov w15,#0x3f05\n" // 16383 + 63 - 313
        "add w12,w12,w15\n"
        "adds x11,x11,x13\n"
        "asr x15,x11,#63\n"
        "csel w17,w17,w15,eq\n" // -0 only for three negative zeros
        "cneg x11,x11,mi\n"
        "and w17,w17,#0x8000\n"
        "clz x15,x11\n"
        "lsl x11,x11,x15\n"
        "sub w14,w12,w15\n"
        "csel w14,wzr,w14,eq\n"
        "orr w14,w14,w17\n"
        "mov w9,#0\n");
    put(e, 0x9e670000 | (11 << 5) | dst);
    put(e, 0x4e181c00 | (14 << 5) | dst);
    // Restore the last popped product, even an exact negative zero.
    if (popped) {
        RS87_EMIT(
            "umov w15,v6.s[2]\n"
            "cmp x13,#0\n"
            "cneg x13,x13,mi\n"
            "clz x16,x13\n"
            "lsl x13,x13,x16\n"
            "sub w12,w12,w16\n"
            "csel w12,wzr,w12,eq\n"
            "and w15,w15,#0x8000\n"
            "orr w12,w12,w15\n");
        put(e, 0x9e670000 | (13 << 5) | popped);
        put(e, 0x4e181c00 | (12 << 5) | popped);
    }
    if (keep) {
        RS87_EMIT(
            "ubfx w12,w21,#23,#8\n"
            "lsr w13,w21,#31\n"
            "lsl x11,x21,#40\n"
            "mov w14,#0x3f80\n"
            "cbz w12,1f\n"
            "orr x11,x11,#0x8000000000000000\n"
            "add w12,w12,w14\n"
            "1: orr w12,w12,w13,lsl #15\n"
            "fmov d24,x11\n"
            "mov v24.d[1],x12\n");
    }
}

#undef RS87_EMIT
