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
    access_reg(e, false, width, 11, ptr, 0);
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
// D register through commit. Conversion adds to the working exception
// flags only. Decline exponent edges, including possible overflow.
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
        "cbnz x11,1f\n"
        "mov x15,#0\n"
        "mov w13,#0\n"
        "1: cbz x14,2f\n"
        "orr w9,w9,#16\n"
        "and x17,x11,#1\n"
        "orr x14,x14,x17\n"
        "mov x17,#0x8000000000000000\n"
        "cmp x14,x17\n"
        "cinc x11,x11,hi\n"
        "2: add x11,x11,x15\n"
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

// A and B use x11/w12 and x13/w14. Form the upper word of the
// normalized result in x11, its tail in x15, exponent in w12 and
// sign in bit 15 of w20. Keep all 128 bits up to the final rounding.
static void ext_binary(FPStack *f, unsigned group, unsigned dst, unsigned u, unsigned v)
{
    Emit *e = f->e;
    ext_copy(e, 26, u);
    ext_copy(e, 27, v);
    RS87_EMIT(
        "fmov x11,d26\n"
        "umov w12,v26.s[2]\n"
        "fmov x13,d27\n"
        "umov w14,v27.s[2]\n"
        "mov w9,#0\n");
    if (group == 1) {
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
            "mov x11,x16\n"
            "tbnz x16,#63,2f\n"
            "extr x11,x16,x15,#63\n"
            "lsl x15,x15,#1\n"
            "b 3f\n"
            "2: add w12,w12,#1\n"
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
            "mov w20,w12\n"
            "and w12,w12,#0x7fff\n"
            "and w14,w14,#0x7fff\n"
            "cmp w12,w14\n"
            "b.hi 2f\n"
            "b.lo 1f\n"
            "cmp x11,x13\n"
            "b.hs 2f\n"
            "1: eor w20,w20,w21\n"
            "mov x16,x11\n"
            "mov x11,x13\n"
            "mov x13,x16\n"
            "mov w16,w12\n"
            "mov w12,w14\n"
            "mov w14,w16\n"
            "2: mov x15,#0\n"
            "cbnz x13,3f\n"
            "cbnz x11,7f\n"
            "bic w20,w20,w21\n" // -0 only for two negative zeros
            "b 7f\n"
            "3: subs w14,w12,w14\n"
            "b.ne 1f\n"
            "tbnz w21,#15,4f\n"
            "add x11,x11,x13\n"
            "b 2f\n"
            // At a power of two the lower neighbour is only half
            // an ulp away. For a gap of 65 subtracting can therefore
            // round down. Only gaps of 66 or more are always sticky.
            "1: cmp w14,#66\n"
            "b.lo 1f\n"
            "mov x15,#1\n"
            "b 7f\n"
            "1: cmp w14,#64\n"
            "b.hs 6f\n"
            "lsr x16,x13,x14\n"
            "neg w14,w14\n"
            "lsl x15,x13,x14\n"
            "tbnz w21,#15,3f\n"
            "adds x11,x11,x16\n"
            "b.cc 7f\n"
            "2: extr x15,x11,x15,#1\n"
            "lsr x11,x11,#1\n"
            "orr x11,x11,#0x8000000000000000\n"
            "add w12,w12,#1\n"
            "b 7f\n"
            "3: negs x15,x15\n"
            "sbc x11,x11,x16\n"
            "cbz x11,6f\n" // cancellation requiring >63 shifts
            "b 5f\n"
            "4: subs x11,x11,x13\n"
            "b.ne 5f\n"
            "mov w12,#0\n"
            "mov w20,#0\n" // exact cancellation is +0
            "b 7f\n"
            "5: clz x17,x11\n"
            "cbz x17,7f\n"
            "sub w12,w12,w17\n"
            "lsl x11,x11,x17\n"
            "neg w16,w17\n"
            "lsr x16,x15,x16\n"
            "orr x11,x11,x16\n"
            "lsl x15,x15,x17\n"
            "b 7f\n"
            "6: mov x11,#-1\n"
            "mov w12,#-1\n" // out of range, retry in reference
            "7:\n");
    }
    // Reject an out-of-range normalized exponent before rounding.
    // A sticky inexact bit is not a rounding bit at an exact tie.
    RS87_EMIT(
        "sub w16,w12,#1\n"
        "cmp x11,#0\n"
        "csel w16,wzr,w16,eq\n"
        "mov w17,#0x7ffd\n"
        "cmp w16,w17\n");
    fp_guard(f, put(e, 0x54000000 | CS));
    RS87_EMIT(
        "cbz x15,1f\n"
        "mov w9,#16\n"
        "orr w10,w10,#16\n"
        "and x16,x11,#1\n"
        "orr x15,x15,x16\n"
        "mov x17,#0x8000000000000000\n"
        "cmp x15,x17\n"
        "cinc x11,x11,hi\n"
        "cbnz x11,1f\n"
        "mov x11,x17\n"
        "add w12,w12,#1\n"
        "1: and w20,w20,#0x8000\n"
        "orr w12,w12,w20\n"
        "fmov d26,x11\n"
        "mov v26.d[1],x12\n");
    ext_copy(e, dst, 26);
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

#undef RS87_EMIT
