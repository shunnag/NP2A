/* Appended only to the temporary build of rs/x87.c. Compare decoded,
 * masked loops with the ordinary sequence, including the operand slot,
 * the final SoftFloat environment and every byte of aliased storage.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#include "cache.h"
#include "nd2.h"

#define XCHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: case %u: %s\n", __FILE__, __LINE__, id, #expr); return 0; \
} } while (0)

// Test only cached privileges. A speculative chain must never call
// through to the bus to set a missing descriptor flag or fill the TLB.
static int user_fs_permissions(void)
{
    CPU_STAT c = {0};
    descriptor_t *d = &c.sreg[RS_FS];
    for (unsigned id = 0; id < 4096; ++id) {
        d->valid = id & 1;
        d->p = (id >> 1) & 1;
        d->s = (id >> 2) & 1;
        d->u.seg.c = !(id & 8);
        d->u.seg.wr = (id >> 4) & 1;
        d->u.seg.ec = !(id & 32);
        d->flag = (id >> 6) & 7;
        d->u.seg.limit = (id & 512) ? (id & 1024 ? UINT32_MAX : 4095) : 4094;
        d->u.seg.segbase = (id & 2048) ? 0x7ffde000 : 0x1234fff3;
        descriptor_t before;
        memcpy(&before, d, sizeof before);
        bool readable = (id & 0x27f) == 0x27f;
        bool writable = (id & 0x2ff) == 0x2ff;
        XCHECK(rs_fs_permissions(&c) == ((readable ? RS_DATA_R : 0) | (writable ? RS_DATA_W : 0)));
        XCHECK(!memcmp(d, &before, sizeof before));
    }
    puts("RS FS: 4096 user descriptor, cached permissions and segment limit cases OK");
    return 1;
}

static uint32_t x87_seed = 0x98212000;
static uint32_t x87_sample(void)
{
    x87_seed ^= x87_seed << 13;
    x87_seed ^= x87_seed >> 17;
    x87_seed ^= x87_seed << 5;
    return x87_seed;
}

static uint64_t x87_operand(void)
{
    // Binary64 signed zero, subnormal, infinity, signaling and quiet NaN
    // plus a mixture of ordinary values and exponent extremes.
    static const uint64_t edges[] = {
        0, 1, UINT64_C(0x7ff0000000000000), UINT64_C(0x7ff0000000000021),
        UINT64_C(0x7ff800000000005a), UINT64_C(0x3ff0000000000000),
        UINT64_C(0x0010000000000000), UINT64_C(0x7fefffffffffffff)
    };
    uint32_t a = x87_sample(), b = x87_sample();
    if (a & 1) return edges[(a >> 1) & 7] | ((uint64_t)(b >> 31) << 63);
    return (uint64_t)a << 32 | b;
}


// Feed complete 64-bit significands to native x87 math, then compare
// its 80-bit result and sticky inexact flag with upstream SoftFloat.
// Explicitly include equal exponents, both operand orders, ties, wide
// alignment gaps, exact cancellation and a 64-bit normalization shift.
static uint64_t order_sample(uint64_t *word)
{
    *word ^= *word << 13;
    *word ^= *word >> 7;
    *word ^= *word << 17;
    return *word;
}

// A failed division or sqrt must not commit an earlier exchange,
// clocks or any change to the x87 environment. Retry through the
// ordinary handler, comparing its masked exception and the full bank.
static int extended_faults(void)
{
    extern const void * MEMCALL cpu_rs_user_map(void);
    const FPU_STAT_S original = FPU_STAT;
    const __typeof__(FPU_REGS) regs = FPU_REGS;
    unsigned previous = softfloat_exceptionFlags;
    FPU_CTRLWORD = 0x037f;
    rs_x87_select();
    for (unsigned id = 0; id < 512; ++id) {
        unsigned k = id & 3, top = (id >> 2) & 7, next = (top + 1) & 7;
        uint8_t code[] = {0xd9,0xc9, 0xd9,0xe0, k == 3 ? 0xd9 : 0xd8,
                          k == 3 ? 0xfa : k == 1 ? 0xf9 : 0xf1};
        RSBlock b = {0};
        rs_decode_block(&b, code, sizeof code, RS_OP32 | RS_AS32);
        XCHECK(rs_x87_compile(&b) && b.plan.stack.run);
        FPU_STAT_TOP = top;
        FPU_STATUSWORD = FP_C1_FLAG;
        FPU_STAT.tag[top] = FPU_STAT.tag[next] = TAG_Valid;
        sw_extFloat80_t one = np2a_f80_words(UINT64_C(1) << 63, 0x3fff);
        sw_extFloat80_t zero = np2a_f80_words(0, (id & 32) << 10);
        FPU_STAT.reg[top].d = k == 1 ? one : zero;
        FPU_STAT.reg[next].d = k == 0 || k == 3 ? one : zero;
        softfloat_exceptionFlags = softfloat_flag_inexact;
        FPU_STAT_S before = FPU_STAT;
        __typeof__(FPU_REGS) start = FPU_REGS;
        RSChain x = {.issue=&b, .pc=0x418201, .code=code, .ram=cpu_rs_user_map()};
        x.frame.budget = 400;
        XCHECK(!stack_run(&x, &b) && x.frame.budget == 400);
        XCHECK(!memcmp(&before, &FPU_STAT, sizeof before) && !memcmp(&start, &FPU_REGS, sizeof start));
        XCHECK(softfloat_exceptionFlags == softfloat_flag_inexact);
        for (unsigned j = 0; j < 3; ++j) {
            record(b.op + j, x.pc + 2*j);
            compute(b.op + j);
        }
        FPU_STAT_S expected = FPU_STAT;
        __typeof__(FPU_REGS) after = FPU_REGS;
        unsigned raised = softfloat_exceptionFlags;
        XCHECK(raised & (k < 2 ? softfloat_flag_infinite : softfloat_flag_invalid));
        FPU_STAT = before;
        FPU_REGS = start;
        softfloat_exceptionFlags = softfloat_flag_inexact;
        b.plan.native(&x);
        XCHECK(rs_unpack(x.frame.iterations).count == 3 && x.frame.budget == 400 - b.plan.stack.clocks);
        XCHECK(!memcmp(&expected, &FPU_STAT, sizeof expected) && !memcmp(&after, &FPU_REGS, sizeof after));
        XCHECK(softfloat_exceptionFlags == raised);
    }
    FPU_STAT = original;
    FPU_REGS = regs;
    softfloat_exceptionFlags = previous;
    rs_x87_select();
    puts("RS x87: 512 masked zero divisors, negative roots and clean restarts OK");
    return 1;
}

static int extended_orders(void)
{
    extern const void * MEMCALL cpu_rs_user_map(void);
    const FPU_STAT_S saved = FPU_STAT;
    const __typeof__(FPU_REGS) regs = FPU_REGS;
    const unsigned previous = softfloat_exceptionFlags;
    const uint8_t kinds[] = {0xc1, 0xc9, 0xe1, 0xe9, 0xf1, 0xf9, 0xfa, 0xfc};
    const uint64_t one = UINT64_C(1) << 63;
    unsigned id = 0;
    uint64_t word = UINT64_C(0x9821005af20ab43d);
    FPU_CTRLWORD = 0x037f;
    rs_x87_select();
    for (unsigned k = 0; k < sizeof kinds; ++k) {
        uint8_t code[] = {k >= 6 ? 0xd9 : 0xd8,kinds[k],0xd9,0xc9,0xd9,0xc9};
        RSBlock b = {0};
        rs_decode_block(&b, code, sizeof code, RS_OP32 | RS_AS32);
        XCHECK(rs_x87_compile(&b) && b.plan.stack.run);
        for (unsigned i = 0; i < 65536; ++i, ++id) {
            uint64_t a = one | order_sample(&word), c = one | order_sample(&word);
            unsigned gap = (i >> 3) & 127;
            unsigned hi = 0x3800 + (order_sample(&word) & 4095);
            switch (i >> 12) {
            case 0: gap = 0; c = a; break;
            case 1: gap = 1; a = one; c = UINT64_MAX; break;
            case 2: gap = 0; c = a ^ 1; break;
            case 3: gap = 1; c |= 1; break;
            case 4: gap = 63; a = UINT64_MAX; break;
            case 5: a = one; break;
            case 6: case 7: {
                gap = 64 + ((i >> 12) & 1);
                static const uint64_t small[] = {0, 1, (UINT64_C(1) << 62) - 1, UINT64_C(1) << 62,
                                                 (UINT64_C(1) << 62) + 1, UINT64_MAX - 1, UINT64_MAX};
                if (i & 8) a = one | small[(i >> 4) % 7];
                if (i & 16) c = one | small[(i >> 7) % 7];
                break;
            }
            }
            sw_extFloat80_t u = np2a_f80_words(a, hi | ((i & 1) << 15));
            sw_extFloat80_t v = np2a_f80_words(c, (hi - gap) | ((i & 2) << 14));
            if (i & 4) {
                sw_extFloat80_t t = v;
                v = u;
                u = t;
            }
            if (k >= 6) {
                unsigned exponent = i % 0x7ffe + 1;
                if (k == 7 && i < 49152) exponent = 0x3ffd + ((i >> 2) % 68);
                if (!(i & 63)) u = np2a_f80_words(0, (i & 64) << 9);
                else {
                    if ((i & 3) == 1) a = one;
                    if ((i & 3) == 2) a = UINT64_MAX;
                    if ((i & 3) == 3 && exponent - 0x3fff < 63) {
                        unsigned n = 62 - (exponent - 0x3fff);
                        a = (a >> n | 1) << n;
                    }
                    u = np2a_f80_words(a, exponent | (k == 7 ? (i & 256) << 7 : 0));
                }
            }
            softfloat_exceptionFlags = 0;
            sw_extFloat80_t want = k == 0 ? extF80_add(u, v) : k == 1 ? extF80_mul(u, v) :
                                    k == 2 ? extF80_sub(u, v) : k == 3 ? extF80_sub(v, u) :
                                    k == 4 ? extF80_div(u, v) : k == 5 ? extF80_div(v, u) :
                                    k == 6 ? extF80_sqrt(u) : extF80_roundToInt(u, softfloat_round_near_even, true);
            unsigned flags = softfloat_exceptionFlags;
            softfloat_exceptionFlags = 0;
            unsigned top = (i ^ (i >> 6)) & 7, next = (top + 1) & 7;
            FPU_STATUSWORD = 0;
            FPU_STAT_TOP = top;
            FPU_STAT.tag[top] = FPU_STAT.tag[next] = TAG_Valid;
            FPU_STAT.reg[top].d = u;
            FPU_STAT.reg[next].d = v;
            RSChain x = {.issue=&b, .pc=0x418201, .code=code, .ram=cpu_rs_user_map()};
            x.frame.budget = 400;
            uint64_t control, status, got_control, got_status;
            __asm__ volatile("mrs %0, fpcr\n" "mrs %1, fpsr" : "=r"(control), "=r"(status) :: "memory");
            uint64_t alt = control ^ ((uint64_t)(i & 7) << 22), initial = status ^ (i & 31);
            __asm__ volatile("msr fpcr, %0\n" "msr fpsr, %1" :: "r"(alt), "r"(initial) : "memory");
            bool ok = stack_run(&x, &b);
            __asm__ volatile("mrs %0, fpcr\n" "mrs %1, fpsr\n" "msr fpcr, %2\n" "msr fpsr, %3"
                             : "=&r"(got_control), "=&r"(got_status) : "r"(control), "r"(status) : "memory");
            XCHECK(ok && got_control == alt && got_status == initial);
            sw_extFloat80_t out = FPU_STAT.reg[top].d;
            XCHECK(out.signExp == want.signExp && out.signif == want.signif);
            XCHECK(FPU_STAT.reg[next].d.signExp == v.signExp && FPU_STAT.reg[next].d.signif == v.signif);
            XCHECK(softfloat_exceptionFlags == flags);
            XCHECK(!!(FPU_STATUSWORD & FP_PE_FLAG) == !!(flags & softfloat_flag_inexact));
            XCHECK(FPU_STAT_TOP == top && x.frame.budget == 400 - b.plan.stack.clocks);
        }
    }
    FPU_STAT = saved;
    FPU_REGS = regs;
    softfloat_exceptionFlags = previous;
    rs_x87_select();
    printf("RS x87: %u full-precision operations match SoftFloat without restarts\n", id);
    return 1;
}

// Verify extended range and exact midpoint carries without any trailing
// narrowing store which could otherwise hide a missing fast path.
static int extended_edges(void)
{
    enum { id = 32772 };
    const uint64_t one = UINT64_C(1) << 63, a = one | (one >> 1);
    const uint64_t c = one | (one >> 3);
    struct Edge { uint8_t op; unsigned x, y, exponent; uint64_t u, v, result; bool rounded, fast; };
    const struct Edge edges[] = {
        {0xc9, 0x3fff,0x3fff,0x3fff, a,one+1,a+2, true,true},
        {0xc9, 0x3fff,0x3fff,0x3fff, a,one+3,a+4, true,true},
        {0xc9, 0x3fff,0x3fff,0x4000, a,a+2,c+2, true,true},
        {0xc9, 0x3fff,0x3fff,0x4000, a,a+6,c+4, true,true},
        {0xc9, 0xbffe,0x0002,0x8001, one,one,one, false,true},
        {0xc9, 0x7ffd,0xbfff,0xfffd, one,one,one, false,true},
        {0xc1, 0x3fff,0x3ffe,0x4000, a-1,one+1,one, true,true},
        {0xc1, 0x7ffd,0x7ffc,0x7ffe, a-1,one+1,one, true,true},
        {0xc1, 0x8001,0x8001,0x8002, one,one,one, false,true},
        {0xe1, 0x3fff,0x3fbe,0x3ffe, one,a,UINT64_MAX, true,true},
        {0xe1, 0x3fff,0x3fbe,0x3fff, one,one,one, true,true},
        {0xe1, 0x3fff,0x3fbe,0x3ffe, one,one+1,UINT64_MAX, true,true},
        {0xe1, 0x3fff,0x3fbf,0x3ffe, one,one,UINT64_MAX, false,true},
        {0xe1, 0x3fff,0x3fbf,0x3ffe, one,a,UINT64_MAX-1, true,true},
        {0xc1, 0x3fff,0x3fbf,0x3fff, one+1,one,one+2, true,true},
        {0xe1, 0x3fff,0x3ffe,0x3fbf, one,UINT64_MAX,one, false,true},
        // An exact quotient, both directions, and signed zero.
        {0xf1, 0xbfff,0xc000,0x3ffe, a,one,a, false,true},
        {0xf9, 0x3fff,0xc000,0xc000, one,a,a, false,true},
        {0xf1, 0,0xbfff,0x8000, 0,one,0, false,true},
        {0xf9, 0xbfff,0x8000,0, one,0,0, false,true},
        {0xf1, 0x3fff,0x3fff,0x3ffe, one,a,UINT64_C(0xaaaaaaaaaaaaaaab), true,true},
        {0xf9, 0xbfff,0x3fff,0xbffe, a,one,UINT64_C(0xaaaaaaaaaaaaaaab), true,true},
        {0xf1, 0x7ffe,0x3fff,0x7ffe, one,one,one, false,false},
        // The exponent is checked before the final rounding step.
        {0xc9, 0x7ffe,0x3fff,0x7ffe, one,one,one, false,false},
        {0xe1, 0x3fff,0x3fbd,0x3fff, one,UINT64_MAX,one, true,true},
        {0xe1, 0x7ffd,0x0001,0x7ffd, one,one,one, true,true},
        {0xe1, 0x3fff,0x3fff,0, a,a,0, false,true},
        {0xc1, 0x8000,0x8000,0x8000, 0,0,0, false,true},
    };
    extern const void * MEMCALL cpu_rs_user_map(void);
    const FPU_STAT_S saved = FPU_STAT;
    const __typeof__(FPU_REGS) regs = FPU_REGS;
    unsigned previous = softfloat_exceptionFlags;
    for (unsigned i = 0; i < sizeof edges / sizeof edges[0]; ++i) {
        const struct Edge *t = edges + i;
        uint8_t bytes[] = {0xd8,t->op,0xd9,0xc9,0xd9,0xc9};
        RSBlock b = {0};
        FPU_CTRLWORD = 0x037f;
        FPU_STATUSWORD = 0;
        FPU_STAT_TOP = i & 7;
        for (unsigned j = 0; j < 2; ++j) {
            unsigned slot = (i+j) & 7;
            FPU_STAT.tag[slot] = TAG_Valid;
            FPU_STAT.reg[slot].d = np2a_f80_words(j ? t->v : t->u, j ? t->y : t->x);
        }
        softfloat_exceptionFlags = 0;
        rs_x87_select();
        rs_decode_block(&b, bytes, sizeof bytes, RS_OP32 | RS_AS32);
        XCHECK(rs_x87_compile(&b) && b.plan.stack.run);
        RSChain x = {.issue=&b, .pc=0x418201, .code=bytes, .ram=cpu_rs_user_map()};
        x.frame.budget = b.plan.stack.clocks - b.op[2].cycles + 1;
        bool fast = stack_run(&x, &b);
        XCHECK(fast == t->fast);
        if (!fast) b.plan.native(&x);
        sw_extFloat80_t out = FPU_STAT.reg[i & 7].d;
        if (out.signExp != t->exponent || out.signif != t->result)
            fprintf(stderr, "Extended case %u: %04x %016llx\n", i, out.signExp,
                    (unsigned long long)out.signif);
        XCHECK(out.signExp == t->exponent && out.signif == t->result);
        XCHECK(!!(FPU_STATUSWORD & FP_PE_FLAG) == t->rounded);
        XCHECK(softfloat_exceptionFlags == (t->rounded ? softfloat_flag_inexact : 0));
        XCHECK(x.frame.budget == 1 - b.op[2].cycles && FPU_STAT_TOP == (i & 7));
    }
    FPU_STAT = saved;
    FPU_REGS = regs;
    softfloat_exceptionFlags = previous;
    rs_x87_select();
    return 1;
}

// FST after an exact register exchange. Select the retained word and
// its tail independently, including a carry out of the significand.
static int extended_narrow(uint32_t linear, unsigned physical)
{
    extern const void * MEMCALL cpu_rs_user_map(void);
    const FPU_STAT_S saved = FPU_STAT;
    const __typeof__(FPU_REGS) regs = FPU_REGS;
    unsigned previous = softfloat_exceptionFlags, id = 0;
    FPU_CTRLWORD = 0x037f;
    rs_x87_select();
    for (unsigned wide = 0; wide < 2; ++wide) {
        const uint8_t code[] = {0xd9,0xc9,0xd9,0xc9,wide ? 0xdd : 0xd9,0x17};
        RSBlock b = {0};
        rs_decode_block(&b, code, sizeof code, RS_OP32 | RS_AS32);
        XCHECK(rs_x87_compile(&b) && b.plan.stack.run);
        unsigned w = wide ? 8 : 4, lost = wide ? 11 : 40;
        uint64_t one = UINT64_C(1) << (63 - lost), half = UINT64_C(1) << (lost - 1);
        const uint64_t tails[] = {0, 1, half - 1, half, half + 1, 2 * half - 1};
        uint8_t *dst = mem + physical + 16;
        for (unsigned i = 0; i < 32; ++i)
        for (unsigned j = 0; j < 6; ++j, ++id) {
            unsigned top = i & 7, sign = (i >> 3) & 1;
            uint64_t hi = i & 4 ? 2 * one - 1 : one + (i & 3);
            uint64_t tail = tails[j], sig = (hi << lost) | tail;
            uint64_t result = ((wide ? 1022u : 126u) * one) + hi;
            result += tail > half || (tail == half && (hi & 1));
            unsigned exp = 0x3fff;
            if (i & 16) sig = tail = result = exp = 0;
            result |= (uint64_t)sign << (8 * w - 1);
            FPU_STAT_TOP = top;
            FPU_STATUSWORD = 0;
            FPU_STAT.tag[top] = FPU_STAT.tag[(top + 1) & 7] = TAG_Valid;
            FPU_STAT.reg[top].d = np2a_f80_words(sig, exp | (sign << 15));
            FPU_STAT.reg[(top + 1) & 7].d = np2a_f80_from_f32(0x3f800000);
            softfloat_exceptionFlags = softfloat_flag_invalid;
            RSChain x = {.pc = 0x418201, .code = code, .issue = &b, .ram = cpu_rs_user_map()};
            x.frame.budget = 400;
            x.frame.r[RS_DI] = linear + 16;
            memset(dst, 0xa5, 9);
            XCHECK(stack_run(&x, &b));
            XCHECK(!memcmp(dst, &result, w) && dst[w] == 0xa5);
            // Sticky precision follows every conversion. C1 describes
            // this store alone, including carries into the next exponent.
            bool carry = tail > half || (tail == half && (hi & 1));
            XCHECK(FPU_STAT_TOP == top && !!(FPU_STATUSWORD & FP_PE_FLAG) == !!tail);
            XCHECK(!!(FPU_STATUSWORD & FP_C1_FLAG) == carry);
            XCHECK(softfloat_exceptionFlags == (softfloat_flag_invalid |
                                                 (tail ? softfloat_flag_inexact : 0)));
        }
    }
    FPU_STAT = saved;
    FPU_REGS = regs;
    rs_x87_select();
    softfloat_exceptionFlags = previous;
    printf("RS x87: %u signed f32 and f64 stores, ties and exponent carries OK\n", id);
    return 1;
}

// Compare against +1 on either side. A fault retains C0, C2, C3 and
// both operands, including in the double-pop forms. Quiet comparisons
// accept quiet NaNs, but still flag signalling and unsupported values.
static int compare_status(void)
{
    const FPU_STAT_S saved = FPU_STAT;
    const __typeof__(FPU_REGS) regs = FPU_REGS;
    unsigned prior = softfloat_exceptionFlags, id = 0;
    const uint8_t code[][2] = {{0xd8,0xd1},{0xdd,0xe1},{0xd8,0xd9},
                               {0xdd,0xe9},{0xde,0xd9},{0xda,0xe9}};
    const uint64_t bit = UINT64_C(1) << 63;
    const struct {
        uint64_t sig;
        unsigned exp;
        int order; // 2 for unordered
        unsigned fault;
    } vectors[] = {
        {bit, 0x3ffe, -1, 0}, {bit, 0x3fff, 0, 0}, {bit, 0x4000, 1, 0},
        {0, 0x8000, -1, 0}, {bit, 0x7fff, 1, 0}, {1, 0, -1, FP_DE_FLAG},
        {bit | (bit >> 1), 0x7fff, 2, 0}, {bit | 1, 0x7fff, 2, FP_IE_FLAG},
        {1, 0x3fff, 2, FP_IE_FLAG}, {bit, 0x3fff, 2, FP_IE_FLAG | FP_SF_FLAG}
    };
    for (unsigned op = 0; op < sizeof code / sizeof *code; ++op) {
        RSBlock b = {0};
        rs_decode_block(&b, code[op], 2, RS_OP32 | RS_AS32);
        XCHECK(b.count == 1 && b.op[0].kind == RS_X87);
        for (unsigned v = 0; v < sizeof vectors / sizeof *vectors; ++v)
        for (unsigned side = 0; side < 2; ++side)
        for (unsigned trap = 0; trap < 2; ++trap)
        for (unsigned top = 0; top < 8; ++top, ++id) {
            unsigned slot = (top + side) & 7;
            bool unordered = vectors[v].order == 2;
            int order = side ? -vectors[v].order : vectors[v].order;
            unsigned fault = vectors[v].fault;
            if (unordered && !(op & 1)) fault |= FP_IE_FLAG;
            bool blocked = trap && fault;
            unsigned pops = blocked ? 0 : op >> 1;
            unsigned cc = blocked ? FP_C2_FLAG : unordered ? FP_C0_FLAG | FP_C2_FLAG | FP_C3_FLAG :
                          order < 0 ? FP_C0_FLAG : order == 0 ? FP_C3_FLAG : 0;
            FPU_CTRLWORD = trap ? 0x37c : 0x37f;
            FPU_STATUSWORD = FP_PE_FLAG | FP_C1_FLAG | FP_C2_FLAG;
            FPU_STAT_TOP = top;
            FPU_STAT.tag[top] = FPU_STAT.tag[(top+1)&7] = TAG_Valid;
            if (fault & FP_SF_FLAG) FPU_STAT.tag[slot] = TAG_Empty;
            FPU_STAT.reg[slot].d = np2a_f80_words(vectors[v].sig, vectors[v].exp);
            FPU_STAT.reg[(top+1-side)&7].d = np2a_f80_words(bit, 0x3fff);
            uint8_t *stored = NULL;
            XCHECK(rs_x87(b.op, 0x418201, &stored) && !stored);
            XCHECK(FPU_STATUSWORD == (FP_PE_FLAG | cc | fault | (blocked ? FP_ES_FLAG | FP_B_FLAG : 0)));
            XCHECK(FPU_STAT_TOP == ((top + pops) & 7));
            for (unsigned i = 0; i < 2; ++i) {
                bool empty = i < pops || ((fault & FP_SF_FLAG) && i == side);
                XCHECK(FPU_STAT.tag[(top+i)&7] == (empty ? TAG_Empty : TAG_Valid));
            }
        }
    }
    FPU_STAT = saved;
    FPU_REGS = regs;
    rs_x87_select();
    softfloat_exceptionFlags = prior;
    printf("RS x87: %u ordered and quiet comparisons, masks and pops OK\n", id);
    return 1;
}

// A single leaf may retire several conversions. PE accumulates over
// all of them, C1 tracks the last writer and FXCH preserves it. Compute
// both from the input bits, independently of either conversion helper.
static int store_status(uint32_t linear, unsigned physical)
{
    extern const void * MEMCALL cpu_rs_user_map(void);
    const FPU_STAT_S saved = FPU_STAT;
    const __typeof__(FPU_REGS) regs = FPU_REGS;
    unsigned prior = softfloat_exceptionFlags, id = 0;
    uint8_t *data = mem + physical;
    for (unsigned mode = 0; mode < 3; ++mode)
    for (unsigned tail = 0; tail < 4; ++tail) {
        bool real = mode == 2, swap = tail == 1;
        unsigned control = mode ? 0x27f : 0x7f;
        // FLD, F[I]ST(P), optionally forward through MOV and FXCH,
        // or supersede C1 with an exact integer or single store.
        uint8_t code[] = {real ? 0xdd : 0xd9, 0x06, real ? 0xd9 : 0xdb, swap ? 0x17 : 0x1f,
                          0xd9, 0x46, 8, tail == 2 ? 0xdb : 0xd9, 0x5f, 4};
        if (tail < 2) memcpy(code+4, (uint8_t[]){0x8b,0x07,0xd9,0xc9}, 4);
        RSBlock b = {0};
        FPU_CTRLWORD = control;
        rs_x87_select();
        rs_decode_block(&b, code, tail < 2 ? (swap ? 8 : 6) : sizeof code, RS_OP32 | RS_AS32);
        XCHECK(rs_x87_compile(&b) && b.plan.stack.run);
        for (unsigned sign = 0; sign < 2; ++sign)
        for (unsigned odd = 0; odd < 2; ++odd)
        for (unsigned part = 0; part < 4; ++part)
        for (unsigned rc = 0; rc < 4; ++rc, ++id) {
            // 2 or 3 plus a multiple of 1/4, or 1 + (odd + part/4) ulp.
            uint64_t input = real ? ((uint64_t)sign << 63) | UINT64_C(0x3ff0000000000000) |
                                    ((uint64_t)(4 * odd + part) << 27) :
                                    (sign << 31) | 0x40000000u | ((4 * odd + part) << 20);
            bool carry = part && (rc == 0 ? part > 2 || (part == 2 && odd) :
                                  rc == 1 ? sign : rc == 2 ? !sign : 0);
            uint32_t expected = real ? (sign << 31) | (0x3f800000 + odd + carry) :
                                sign ? -(2 + odd + carry) : 2 + odd + carry;
            memcpy(data, &input, sizeof input);
            rs_write(data+8, 4, 0x40000000);
            memset(data+16, 0xa5, 9);
            FPU_CTRLWORD = control | (rc << 10);
            FPU_STATUSWORD = FP_C1_FLAG | FP_C2_FLAG;
            unsigned top = FPU_STAT_TOP = id & 7;
            for (unsigned i = 0; i < 8; ++i) FPU_STAT.tag[i] = TAG_Empty;
            if (swap) {
                FPU_STAT.tag[top] = TAG_Valid;
                FPU_STAT.reg[top].d = np2a_f80_from_f32(0x40000000);
            }
            rs_x87_select();
            softfloat_exceptionFlags = softfloat_flag_invalid;
            RSChain x = {.pc = 0x418201, .code = code, .issue = &b, .ram = cpu_rs_user_map()};
            x.frame.budget = 400;
            x.frame.r[RS_SI] = linear;
            x.frame.r[RS_DI] = linear + 16;
            XCHECK(stack_run(&x, &b));
            XCHECK(rs_read(data+16, 4) == expected && data[24] == 0xa5);
            XCHECK(rs_read(data+20, 4) == (tail == 2 ? 2 : tail == 3 ? 0x40000000 : 0xa5a5a5a5));
            XCHECK(tail >= 2 || x.frame.r[RS_AX] == expected);
            XCHECK(FPU_STAT_TOP == ((top - swap) & 7));
            XCHECK((FPU_STATUSWORD & (FP_C2_FLAG | FP_C1_FLAG | FP_PE_FLAG)) ==
                   (FP_C2_FLAG | (carry && tail < 2 ? FP_C1_FLAG : 0) | (part ? FP_PE_FLAG : 0)));
            unsigned scratch = tail == 2 ? 0 : (real ? softfloat_flag_invalid : 0) |
                                                     (part ? softfloat_flag_inexact : 0);
            XCHECK(softfloat_exceptionFlags == scratch);
        }
    }
    FPU_STAT = saved;
    FPU_REGS = regs;
    rs_x87_select();
    softfloat_exceptionFlags = prior;
    printf("RS x87: %u signed store, forwarding, FXCH and C1 replacement cases OK\n", id);
    return 1;
}

// +/-1 plus another value of the same sign, just below, on or
// above a half-ulp. Check a single published leaf in all four modes
// against bit patterns independent of both SoftFloat and the host ALU.
static int narrow_rounding(uint32_t linear, unsigned physical)
{
    extern const void * MEMCALL cpu_rs_user_map(void);
    unsigned id = 0;
    const FPU_STAT_S saved = FPU_STAT;
    const __typeof__(FPU_REGS) regs = FPU_REGS;
    unsigned prior = softfloat_exceptionFlags;
    uint8_t *data = mem + physical;
    for (unsigned wide = 0; wide <= 1; ++wide) {
        unsigned cw = wide ? 0x27f : 0x7f;
        unsigned width = wide ? 8 : 4;
        uint8_t bytes[] = {wide ? 0xdd : 0xd9,0x06, wide ? 0xdc : 0xd8,0x46,8,
                           wide ? 0xdd : 0xd9,0x1f};
        RSBlock b = {0};
        // Compile with truncation selected, then change RC both ways.
        FPU_CTRLWORD = cw | 0xc00;
        rs_decode_block(&b, bytes, sizeof bytes, RS_OP32 | RS_AS32);
        XCHECK(rs_x87_compile(&b) && b.plan.stack.run);
        for (unsigned sign = 0; sign < 2; ++sign)
        for (unsigned odd = 0; odd < 2; ++odd)
        for (unsigned step = 0; step < 3; ++step)
        for (unsigned rc = 0; rc < 4; ++rc, ++id) {
            uint64_t high = (uint64_t)sign << (width*8 - 1);
            uint64_t one = wide ? UINT64_C(0x3ff0000000000000) : 0x3f800000;
            uint64_t half = wide ? UINT64_C(0x3ca0000000000000) : 0x33800000;
            uint64_t a = (high | one) + odd, b2 = (high | half) + step - 1;
            uint64_t expected = a + (!rc ? (step == 2 || (step == 1 && odd)) :
                                      rc == 1 ? sign : rc == 2 ? !sign : 0);
            memcpy(data, &a, width);
            memcpy(data+8, &b2, width);
            memset(data+16, 0xa5, width+1);
            FPU_CTRLWORD = cw | (rc << 10);
            FPU_STATUSWORD = 0;
            FPU_STAT_TOP = id & 7;
            for (unsigned j = 0; j < 8; ++j) FPU_STAT.tag[j] = TAG_Empty;
            softfloat_exceptionFlags = softfloat_flag_invalid;
            rs_x87_select();
            RSChain x = {.pc = 0x418201, .code = bytes, .issue = &b, .ram = cpu_rs_user_map()};
            x.frame.r[RS_SI] = linear;
            x.frame.r[RS_DI] = linear + 16;
            x.frame.budget = 400;
            XCHECK(stack_run(&x, &b));
            XCHECK(!memcmp(&expected, data+16, width) && data[16+width] == 0xa5);
            XCHECK(FPU_STAT_TOP == (id & 7) && (FPU_STATUSWORD & FP_PE_FLAG));
            XCHECK(softfloat_exceptionFlags == softfloat_flag_inexact);
        }
    }
    FPU_STAT = saved;
    FPU_REGS = regs;
    rs_x87_select();
    softfloat_exceptionFlags = prior;
    printf("RS x87 rounding: %u signed halfway neighborhoods across all four RC modes OK\n", id);
    return 1;
}

// Compare the linked interpreter and native execution on the same CPU,
// including popped slots, operand scratch, and the exact failure edge.
static int x87_stack_check(uint32_t linear, unsigned physical)
{
    enum { N = 4096 };
    unsigned id = 32769;
    static const struct { unsigned size; uint8_t code[64]; } patterns[] = {
        {15, {0xd9,0x06, 0xd8,0x4e,4, 0xd9,0x46,8, 0xd8,0x4e,12, 0xde,0xc1, 0xd9,0x1f}},
        {18, {0xd9,0x06, 0xd9,0x46,4, 0xd9,0xc9, 0xd9,0xe0, 0xde,0xe1, 0xd9,0x17,
              0xdd,0x5f,8, 0xd9,0xe8}},
        {14, {0xd9,0x06, 0xd8,0x4e,4, 0xd9,0x1f, 0xd9,0x46,8, 0xd8,0xe9, 0xd9,0xe1}},
        {13, {0x8b,0x06, 0xd9,0x46,4, 0xd8,0x46,8, 0x89,0x07, 0xd9,0x5f,4}},
        {14, {0xdd,0x06, 0xdc,0x4e,8, 0xdd,0x46,16, 0xde,0xf9, 0xd9,0x17, 0xdd,0x1f}},
        {13, {0xd9,0xc0, 0xd8,0xc9, 0xd9,0x5f,4, 0xd9,0xe0, 0xd8,0x36, 0xdd,0xda}},
        {6, {0xd9,0xc9, 0xd9,0xc9, 0xd9,0xc9}},
        {6, {0xd9,0xe8, 0xd9,0xe8, 0xde,0xc1}},
        {10, {0xd9,0x06, 0xd8,0x4e,4, 0xd8,0x76,4, 0xd9,0x1f}},
        // Full significands, precision boundaries, and stores on
        // either side of the operation which resets the working flags.
        {7, {0xd8,0xc1, 0xd9,0x17, 0xdd,0x57,8}},
        {7, {0xd8,0xe1, 0xdd,0x17, 0xd9,0x57,8}},
        {7, {0xd8,0xe9, 0xd9,0x17, 0xdd,0x57,8}},
        {7, {0xd8,0xc9, 0xdd,0x17, 0xd9,0x57,8}},
        {7, {0xdd,0x17, 0xde,0xc1, 0xd9,0x57,8}},
        {7, {0xd9,0x17, 0xde,0xc9, 0xdd,0x57,8}},
        {7, {0xdd,0x06, 0xdc,0x4e,8, 0xde,0xe9}},
        {8, {0xdd,0x06, 0xdc,0x46,8, 0xdc,0x66,16}},
        {8, {0xd8,0xc1, 0xd8,0xca, 0xd8,0xe1, 0xdd,0x1f}},
        // Descending displacements, register reassignment and a read
        // after a deferred write through the other virtual alias.
        {12, {0xd9,0x46,12, 0xd8,0x46,8, 0xd8,0x4e,4, 0xd9,0x5f,4}},
        {12, {0xd9,0x06, 0xd8,0x4e,4, 0x8b,0xf7, 0xd8,0x46,4, 0xd9,0x1f}},
        {13, {0xd9,0x06, 0xd9,0x57,4, 0xd8,0x4e,8, 0xd8,0x46,12, 0xd9,0x1f}},
        // Final ordered, unordered, memory and zero comparisons. Include
        // each status suffix and both pop counts with varied entry TOP.
        {15, {0xd9,0x06, 0xd8,0x4e,4, 0xd8,0x5e,8, 0xdf,0xe0, 0xf6,0xc4,0x41, 0x75,0}},
        {11, {0xd9,0x06, 0xd9,0xe1, 0xd8,0xd1, 0xdf,0xe0, 0xf6,0xc4,0x05}},
        {8,  {0xd9,0xc1, 0xd9,0xe0, 0xd9,0xe4, 0xdf,0xe0}},
        {6,  {0xd9,0x06, 0xd9,0xe8, 0xde,0xd9}},
        {8,  {0xd9,0x06, 0xd8,0xc9, 0xda,0xe9, 0xdf,0xe0}},
        {8,  {0xd9,0xc0, 0xd8,0xc9, 0xdd,0xe9, 0xdf,0xe0}},
        {8,  {0xd9,0xe0, 0xd9,0xe1, 0xd8,0xc9, 0xdf,0xe0}},
        // Widened products without a trailing store cover the largest
        // and smallest finite operands and every combination of signs.
        {7,  {0xd9,0x06, 0xd8,0x4e,4, 0xd9,0xe1}},
        {11, {0xd9,0x06, 0xd8,0x4e,4, 0xd9,0x46,4, 0xd8,0x4e,8}},
        // Reload an uncommitted store into a product, forward a double
        // via another virtual page, prefer the newer of two stores,
        // preserve raw MOV bits, then change the base before reloading.
        {9, {0xd9,0x06, 0xd9,0x1f, 0xd9,0x07, 0xd8,0x4e,4}},
        {9, {0xdd,0x06, 0xdd,0x1f, 0xdd,0x46,8, 0xdc,0x07}},
        {12,{0xd9,0x06, 0xd9,0x17, 0xd9,0x46,4, 0xd9,0x1f, 0xd8,0x46,8}},
        {14,{0xd9,0x06, 0xd9,0x17, 0x8b,0x07, 0xd9,0xe0, 0x89,0x47,4, 0xd9,0x47,4}},
        {11,{0xd9,0x06, 0xd9,0x17, 0x8b,0xfe, 0xd9,0x07, 0xd8,0x4e,8}},
        {10,{0xd9,0x06, 0xd9,0x1f, 0xd9,0x46,8, 0xd8,0x4e,8}},
        // Read both halves and an unaligned window inside FST m64,
        // first directly then via a different virtual page. Exercise
        // reads just outside the covered interval and a newer store.
        {14,{0xd9,0x06, 0xdd,0x17, 0x8b,0x07, 0x8b,0x57,4, 0x8b,0x4f,2, 0xd9,0xe0}},
        {15,{0xd9,0x06, 0xdd,0x17, 0x8b,0x46,8, 0x8b,0x56,12, 0x8b,0x4e,10, 0xd9,0xe0}},
        {12,{0xd9,0x06, 0xdd,0x1f, 0xd9,0x46,8, 0xd8,0x4e,4, 0xd9,0xe1}},
        {15,{0xd9,0x06, 0xdd,0x17, 0x8b,0x46,4, 0x89,0x47,2, 0x8b,0x4f,2, 0xd9,0xe0}},
        {14,{0xd9,0x06, 0xdd,0x17, 0x8b,0x46,4, 0x89,0x47,2, 0x8b,0x0e, 0xd9,0xe0}},
        {12,{0xd9,0x06, 0xdd,0x1f, 0xd9,0x46,8, 0xd8,0x4e,0, 0xd9,0xe1}},
        // FILD/FIST(P) m32. Read the integer back as a raw MOV, or
        // convert it again before commit. Include earlier inexact
        // arithmetic, integer range failures, and a late memory fault.
        {6,  {0xdb,0x06, 0xd9,0xe0, 0xdb,0x1f}}, // FILD, FCHS, FISTP
        {6,  {0xd9,0x06, 0xdb,0x17, 0x8b,0x07}},
        {9,  {0xd9,0x06, 0xdb,0x1f, 0xdb,0x07, 0xd9,0x5f,4}},
        {12, {0xd9,0x06, 0xd8,0x4e,4, 0xdb,0x17, 0xd8,0x46,8, 0xdb,0x1f}},
        {9,  {0xd9,0x06, 0xd9,0x17, 0xdb,0x5f,4, 0x8b,0x07}},
        {10, {0xd9,0x06, 0xdb,0x1f, 0xdb,0x46,8, 0xdb,0x5f,4}},
        {9,  {0xdd,0x06, 0xdb,0x17, 0x8b,0x07, 0xd9,0x5f,4}},
        // Three m32 products and both intermediate FADDPs. Observe
        // the popped slot, its replacement and the ninth operand.
#define RS_TEST_DOT 0xd9,0x06, 0xd8,0x4e,4, 0xd9,0x46,8, 0xd8,0x4e,12, \
                    0xde,0xc1, 0xd9,0x46,16, 0xd8,0x4e,20, 0xde,0xc1
        {21,{RS_TEST_DOT}},
        {25,{RS_TEST_DOT, 0xd9,0x06, 0xde,0xc1}},
        {31,{RS_TEST_DOT, 0xd8,0x5e,24, 0xdf,0xe0, 0xf6,0xc4,0x41, 0x75,0}},
        {54,{RS_TEST_DOT, RS_TEST_DOT, 0xde,0xe9, 0xd8,0x5e,24, 0xdf,0xe0, 0xf6,0xc4,0x41, 0x75,0}},
#undef RS_TEST_DOT
        // Repeated squaring eventually exhausts the m64 exponent proof.
        // Exercise both FMUL and FDIVR, cancellation, a live-in via
        // FXCH, and two narrow products flowing into a register add.
        {12,{0xdd,0x06, 0xd8,0xc8, 0xd8,0xc8, 0xd8,0xc8, 0xd8,0xc8, 0xd8,0xc8}},
        {10,{0xdd,0x06, 0xdd,0x46,8, 0xde,0xf1, 0xdc,0x4e,16}},
        {10,{0xdd,0x06, 0xdd,0x46,8, 0xde,0xe9, 0xdc,0x46,16}},
        {10,{0xdd,0x06, 0xd9,0xc9, 0xd8,0xc8, 0xd9,0xc9, 0xde,0xc1}},
        {13,{0xd9,0x06, 0xd8,0x4e,4, 0xd9,0x46,8, 0xd8,0x4e,12, 0xde,0xc1}},
        {10,{0xdd,0x06, 0xd9,0xc0, 0xd8,0xc9, 0xd9,0xc9, 0xde,0xe9}},
        // Each significand fits a single or double. Check both sides of
        // the fixed-point alignment limit, including signed zero,
        // cancellation and reversed operands.
        {7, {0xd9,0x06, 0xd9,0x46,4, 0xde,0xc1}},
        {7, {0xd9,0x06, 0xd9,0x46,4, 0xde,0xe9}},
        {7, {0xd9,0x06, 0xd9,0x46,4, 0xde,0xe1}},
        {7, {0xd9,0x06, 0xd9,0x46,4, 0xde,0xc9}},
        {9, {0xd9,0x06, 0xd9,0x46,4, 0xde,0xc9, 0xdd,0x1f}},
        {8, {0xd9,0x06, 0xd9,0xc0, 0xd8,0xc9, 0xd9,0xe0}},
        {7, {0xdd,0x06, 0xdd,0x46,8, 0xde,0xc1}},
        {7, {0xdd,0x06, 0xdd,0x46,8, 0xde,0xe1}},
        {8, {0xdd,0x06, 0xd9,0xe8, 0xd9,0xc9, 0xde,0xc9}},
        {9, {0xdd,0x06, 0xd9,0x46,8, 0xd9,0xc9, 0xde,0xe9}},
        {9, {0xd9,0x06, 0xd9,0x46,4, 0xde,0xc9, 0xd8,0xc0}},
        {13,{0xd9,0x06, 0xd8,0x4e,4, 0xd9,0x46,8, 0xd8,0x4e,12, 0xde,0xe9}},
        // Exercise products outside the FLD/FMUL memory peephole.
        // Include copies, changed signs, an unknown live-in via FXCH,
        // sqrt invalidating a narrow input and a third factor (>64 bits).
        {7, {0xd9,0x06, 0xd9,0x46,4, 0xde,0xc9}},
        {6, {0xd9,0x06, 0xd8,0xc8, 0xd9,0xe0}},
        {8, {0xd9,0x06, 0xdd,0xd1, 0xd9,0xe0, 0xde,0xc9}},
        {7, {0xd9,0x06, 0xd9,0xfa, 0xd8,0x4e,4}},
        {7, {0xd9,0x06, 0xd9,0xfc, 0xd8,0x4e,4}},
        {10,{0xd9,0x06, 0xd9,0xe1, 0xd8,0x4e,4, 0xd8,0x4e,8}},
        {8, {0xd9,0x06, 0xd9,0xc9, 0xd8,0xc8, 0xde,0xc9}},
        {8, {0xd9,0x06, 0xd8,0xc8, 0xd9,0x1f, 0xdd,0x06}},
        // A tie followed by an exact multiply, odd and even ties,
        // carry into the exponent and repeated squaring of FLD1.
        {9, {0xd9,0xe8, 0xdc,0x06, 0xd9,0x46,16, 0xd8,0xc8}},
        {7, {0xd9,0xe8, 0xdc,0x06, 0xdc,0x46,8}},
        {7, {0xd9,0xe8, 0xdc,0x26, 0xdc,0x46,8}},
        {16,{0xd9,0xe8, 0xd8,0xc8, 0xd8,0xc8, 0xd8,0xc8, 0xd8,0xc8, 0xd8,0xc8, 0xd8,0xc8, 0xd8,0xc8}}
    };
    extern const void * MEMCALL cpu_rs_user_map(void);
    if (!rs_host_can_compile()) return 1;
    XCHECK(extended_edges());
    XCHECK(extended_orders());
    XCHECK(extended_faults());
    unsigned ran = 0, declined = 0, wide = 0, restarts = 0;
    memp_write32(0x61010, physical | 7);
    tlb_flush_all();
    for (unsigned j = 0; j < 2; ++j) {
        laddr2paddr(linear + j*8192, CPU_PAGE_READ_DATA | CPU_STAT_USER_MODE);
        laddr2paddr(linear + j*8192, CPU_PAGE_WRITE_DATA | CPU_STAT_USER_MODE);
    }
    XCHECK(extended_narrow(linear, physical));
    XCHECK(narrow_rounding(linear, physical));
    XCHECK(store_status(linear, physical));
    XCHECK(compare_status());
    enum { products = sizeof patterns / sizeof patterns[0] - 12,
           pairs = products - 12, bounds = pairs - 6,
           dots = bounds - 4, integers = dots - 7 };
    uint32_t product_seed = 0;
    for (unsigned kind = 0; kind < sizeof patterns / sizeof patterns[0]; ++kind)
    for (unsigned mode = 0; mode < 3; ++mode) {
        if (kind == products && !mode) product_seed = x87_seed;
        // Keep a distinct case number for each program and precision.
        id = 32769 + (kind * 3 + mode) * N;
        bool integer = kind >= integers && kind < dots;
        if (integer && (mode == 2 || (!mode && kind == dots-1))) continue;
        if (kind >= dots && mode != 2) continue;
        if ((kind == 4 || kind == 31) && !mode) continue;
        if (kind >= 9 && kind < 21 && mode != 2) continue;
        unsigned cw = mode == 2 ? 0x037f : mode ? 0x027f : 0x007f;
        FPU_CTRLWORD = cw;
        RSBlock b = {0};
        rs_decode_block(&b, patterns[kind].code, patterns[kind].size, RS_OP32 | RS_AS32);
        XCHECK(rs_x87_compile(&b) && b.plan.stack.run);
        RSNative leaf = b.plan.stack.run;
        unsigned hits = 0, switched = 0;
        unsigned alt = mode == 2 ? 0x007f : 0x037f;
        if (!kind) {
            // One linear routine called by threads with different
            // precision controls. Never publish during a live chain.
            RSChain probe = {.issue = &b};
            FPU_CTRLWORD = cw | 0x400;
            XCHECK(!stack_run(&probe, &b) && !probe.fp_request);
            FPU_CTRLWORD = alt;
            XCHECK(!stack_run(&probe, &b) && probe.fp_request == &b);
            XCHECK(!b.plan.alternate);
            RSBlock stale = b;
            stale.plan.generation--;
            rs_x87_alternate(&stale);
            XCHECK(!stale.plan.alternate);
            rs_x87_alternate(&b);
            RSNative other = b.plan.alternate;
            XCHECK(other && other != leaf && b.plan.stack.run == leaf);
            rs_x87_alternate(&b);
            XCHECK(b.plan.alternate == other);
        }
        unsigned extra = kind >= dots && kind < bounds ? 32768 : 0;
        uint32_t resume = 0;
        for (unsigned i = 0; i < N + extra; ++i) {
            if (i == N) resume = x87_seed; // Keep the next pattern's original samples.
            id = i < N ? 32769 + (kind * 3 + mode) * N + i :
                         2000000 + (kind - dots) * extra + i - N;
            bool second = !kind && (i & 32);
            unsigned active = second ? alt : cw;
            // A published narrow leaf is reusable across all four RC
            // values. Directed PC64 still must decline without changes.
            unsigned rounding = active == 0x37f ? ((i & 31) == 11) : (i >> 6) & 3;
            FPU_CTRLWORD = active | (rounding << 10);
            CPU_CR0 &= ~(CPU_CR0_TS | CPU_CR0_EM);
            FPU_STATUSWORD = x87_sample() & 0x473f;
            FPU_STAT_TOP = x87_sample() & 7;
            for (unsigned j = 0; j < 8; ++j) FPU_STAT.tag[j] = TAG_Empty;
            for (unsigned j = 0; j < 3; ++j) {
                unsigned k = (FPU_STAT_TOP + j) & 7;
                FPU_STAT.tag[k] = TAG_Valid;
                FPU_STAT.reg[k].d = np2a_f80_from_f32(0x3f000000 | (x87_sample() & 0x807fffff));
                if (mode != 2) continue;
                uint64_t one = UINT64_C(1) << 63;
                uint64_t sig = one | ((uint64_t)x87_sample() << 32) | x87_sample();
                unsigned exp = 0x3fff, sign = (x87_sample() & 1) << 15;
                switch ((i >> 5) & 15) {
                case 0: case 1: exp -= j ? i & 1 : 0; break;
                case 2: sig = j ? one : UINT64_MAX; break;
                case 3: sig = j ? UINT64_MAX : one; exp -= j ? 1 : 0; break;
                case 4: sig = one; break;
                case 5: if (!j) sig = exp = 0; break;
                case 6: sig = exp = 0; break;
                case 7: case 8: {
                    unsigned shift = (i >> 5) & 1 ? 39 : 10;
                    sig = one + ((uint64_t)(i & 1 ? 3 : 1) << shift);
                    if (j) sig = exp = 0;
                    break;
                }
                case 9: exp = (i & 1) ? 1 : 0x7ffe; break;
                case 10: exp -= j ? 63 + (i & 1) : 0; break;
                default: exp += (x87_sample() % 85) - 42; break;
                }
                FPU_STAT.reg[k].d = np2a_f80_words(sig, (uint16_t)(exp | sign));
            }
            if ((i & 31) == 9) FPU_STAT.tag[(FPU_STAT_TOP + 7) & 7] = TAG_Valid;
            uint8_t *base = mem + physical;
            for (unsigned j = 0; j < 8; ++j) {
                uint32_t word = x87_sample();
                if (!(i & 1)) word = 0x3f000000 | (word & 0x807fffff);
                memcpy(base + j*4, &word, 4);
            }
            if (mode == 2 && !(i & 1)) {
                for (unsigned j = 0; j < 4; ++j) {
                    uint64_t x = ((uint64_t)x87_sample() << 32) | x87_sample();
                    x = (x & UINT64_C(0x800fffffffffffff)) | UINT64_C(0x3fe0000000000000);
                    memcpy(base + j*8, &x, 8);
                }
            }
            if ((kind == 28 || kind == 29) && !(i & 1)) {
                const uint32_t edge[] = {0,0x00800000,0x7f7fffff,0x3f800000,0x3fffffff,1,0x7f800000,0x7fcabcde};
                for (unsigned j = 0; j < 3; ++j)
                    rs_write(base+4*j, 4, edge[(i >> (j*3+1)) & 7] | (((i >> (9+j)) & 1) << 31));
            }
            if ((i & 31) == 5) rs_write(base, 4, 0x7fc00002);
            if ((i & 31) == 7) rs_write(base, 4, 0x80000000);
            if ((i & 31) == 13) rs_write(base, 4, 1);
            if (kind == 8 && (i & 31) == 15) {
                rs_write(base, 4, 0x7f7fffff);
                rs_write(base + 4, 4, 0x40000000); // x*2/2 leaves the single exponent range
            }
            if (kind == 8 && (i & 31) == 17) {
                rs_write(base, 4, 0x00800000);
                rs_write(base + 4, 4, 0x3f7fffff); // rounds up to smallest normal
            }
            if (kind >= 30 && kind < bounds && ((i & 31) == 16 || (i & 31) == 18 || (i & 31) == 19)) {
                const uint32_t samples[] = {0x3f000000,0x40000000,0xbf400000,0x3fe00000};
                memcpy(base, samples, sizeof samples);
            }
            if (integer) {
                static const uint32_t ints[] = {
                    0, 1, -1u, 0x1000000, 0xff000000, 0xffffff, 0xff000001,
                    0x1000001, 0xfeffffff, 0x7fffffff, 0x80000000, 0x2000000
                };
                static const uint32_t floats[] = {
                    0, 0x80000000, 0x3effffff, 0x3f000000, 0x3f000001,
                    0xbfc00000, 0x40200000, 0x4effffff, 0x4f000000,
                    0xcf000000, 0xcf000001, 0x7fc00001
                };
                unsigned sample = (i & 31) == 18 ? 1 : (i >> 2) % 12;
                rs_write(base, 4, kind == integers ? ints[sample] : floats[sample]);
                rs_write(base+4, 4, 0x3fc00000);
                rs_write(base+8, 4, kind == integers+5 ? ints[sample] : 0x3e800000);
                if (kind == dots-1) {
                    const uint64_t values[] = {
                        0, UINT64_C(0x3ff8000000000000), UINT64_C(0xbfe0000000000000),
                        UINT64_C(0x41dfffffffe00000), UINT64_C(0x41dffffffff00000),
                        UINT64_C(0x41e0000000000000), UINT64_C(0xc1e0000000000000),
                        UINT64_C(0xc1e0000000100000), UINT64_C(0x7ff0000000000000),
                        UINT64_C(0x3ff0000000000001), UINT64_C(0x3fffffffffffffff),
                        UINT64_C(0x8000000000000000)
                    };
                    memcpy(base, values+sample, 8);
                }
            }
            if (kind >= dots && kind < bounds) {
                unsigned test = i & 31;
                // The second form adds another unscaled m32 after the
                // dot. Keep that addition outside its own 64/65-bit
                // rounding guard when checking the vector path.
                unsigned e = kind == dots + 1 ? 120 + (i / 32) % 16 : 1 + (i % N / 32) * 239 / 128;
                for (unsigned j = 0; j < 6; ++j) {
                    uint32_t v = (e << 23) | (x87_sample() & 0x807fffffu);
                    if (test >= 2 && test <= 4 && j == 4) v += (test + 10) << 23;
                    if (test == 5) v = 0x7f7fffffu;
                    if (test == 6) v = 0x00800000u;
                    if (test == 7 || test == 8) v = !(j & 1) ? 0x80000000u : 0x3f800000u;
                    if (test == 8 && j == 2) v = 0;
                    if (test == 10 || test == 12) {
                        v = j == 2 ? 0xbf800000u : 0x3f800000u;
                        if (j == 4) v = test == 10 ? 0 : 0xb9800000;
                    }
                    if (i >= N) {
                        // Test all 507 possible differences between the
                        // sums of two normal m32 exponents. Rotate the
                        // smallest product through all three positions.
                        unsigned gap = ((i - N) >> 5) % 507;
                        unsigned lane = (j/2 + test) % 3;
                        bool edge = i >= N + 16384;
                        if (edge) gap = ((i - N - 16384) >> 5) % 19;
                        unsigned shift = lane == 0 ? gap : (edge || lane == 1) ? 0 : gap/2;
                        if (edge && test >= 24) {
                            // Two same-sign large products and the third
                            // at the selected distance. Exercise overflow
                            // in each addition, cancellation and low bits.
                            v = (test & 1) ? 0x7fffff : 0;
                            if ((j & 1) && ((test & 2) || ((test & 4) && lane == 1)))
                                v |= 0x80000000;
                        }
                        unsigned sub = (shift + (j & 1)) >> 1;
                        v = ((254 - sub) << 23) | (v & 0x807fffffu);
                        if (test == 16 || test == 17) v &= 0xff800000;
                    }
                    if (test >= 13 && test <= 15 && j == ((i >> 5) % 6))
                        v = test == 13 ? 1 : test == 14 ? 0x7f800000 : 0xffc00001;
                    if (i < N && test >= 20 && (i >> (j + 5) & 1)) v &= 0x80000000u;
                    rs_write(base + 4*j, 4, v);
                }
                rs_write(base + 24, 4, 0x3f000000u);
            }
            if (kind >= bounds && kind < pairs && (i & 1)) {
                static const uint64_t edges[] = {
                    0, 1, UINT64_C(0x0010000000000000), UINT64_C(0x7fefffffffffffff),
                    UINT64_C(0x7ff0000000000000), UINT64_C(0x3ff0000000000000),
                    UINT64_C(0x3ff0000000000001), UINT64_C(0x3fefffffffffffff)
                };
                for (unsigned j = 0; j < 3; ++j) {
                    uint64_t v = edges[(i >> (1+3*j)) & 7];
                    v ^= (uint64_t)((i >> (9+j)) & 1) << 63;
                    memcpy(base + 8*j, &v, sizeof v);
                }
            }
            if (kind >= pairs && kind < products) {
                const unsigned gaps[] = {0, 1, 8, 9, 10, 13, 14, 15, 37, 38, 39, 63, 64, 65, 66, 87};
                unsigned gap = gaps[(i >> 4) & 15];
                for (unsigned j = 0; j < 4; ++j) {
                    unsigned shift = j == ((i >> 8) & 1) ? gap : 0;
                    unsigned sign = (i >> j) & 1;
                    uint32_t single = (127u - shift) << 23;
                    if (i & 512) single |= x87_sample() & 0x7fffff;
                    if (((i >> 10) & 3) == (j & 1)) single = 0;
                    single |= sign << 31;
                    memcpy(base+4*j, &single, sizeof single);
                }
                if (kind >= pairs+6 && kind <= pairs+9) {
                    for (unsigned j = 0; j < 2; ++j) {
                        uint64_t shift = j == ((i >> 8) & 1) ? gap : 0;
                        uint64_t dbl = (UINT64_C(1023) - shift) << 52;
                        if (i & 512) {
                            dbl |= x87_sample();
                            dbl |= (uint64_t)(x87_sample() & 0xfffff) << 32;
                        }
                        if (((i >> 10) & 3) == j) dbl = 0;
                        dbl |= ((uint64_t)((i >> j) & 1)) << 63;
                        memcpy(base+8*j, &dbl, sizeof dbl);
                    }
                }
            }
            if (kind >= products) {
                static const uint32_t values[] = {
                    0, 0x00800000u, 0x7f7fffffu, 0x3f800000u,
                    0x3f800001u, 0x3fffffffu, 0x3fc00000u, 0x3f000001u
                };
                for (unsigned j = 0; j < 5; ++j) {
                    uint32_t v = values[(i >> (3*j % 8)) & 7];
                    if (i & 2048) {
                        v = (1u + x87_sample() % 254) << 23;
                        v |= x87_sample() & 0x7fffff;
                    }
                    v |= ((i >> (6 + j)) & 1u) << 31;
                    rs_write(base + 4*j, 4, v);
                }
                if (kind == products+7 && (i & 1)) {
                    // The reload must fail after the pending store.
                    rs_write(base + 4, 4, 0x7ff80000u);
                }
                if (kind >= products+8) {
                    unsigned test = kind - products;
                    unsigned shift = test == 9 ? 63 : 64;
                    uint64_t first = (uint64_t)(1023 - shift) << 52;
                    uint64_t second_add = (uint64_t)(1022 - shift) << 52;
                    if (i & 32) second_add += (i & 64) ? 1 : UINT64_MAX;
                    memcpy(base, &first, 8);
                    memcpy(base+8, &second_add, 8);
                }
            }
            memcpy(base + 64, patterns[kind].code, patterns[kind].size);
            rs_x87_select();
            RSChain x = {.issue = &b, .pc = 0x418201, .code = base + 64, .ram = cpu_rs_user_map()};
            x.frame.budget = (i & 31) == 1 ? 2 : 600;
            x.frame.r[RS_SI] = linear;
            x.frame.r[RS_DI] = linear + ((i & 31) == 2 ? 65 : (i & 31) == 3 ? 8 : (i & 31) == 4 ? 4094 : 37);
            if ((i & 31) == 19) x.frame.r[RS_DI] = linear + 8192 + 7;
            if (kind >= 30 && (i & 31) == 18) x.frame.r[RS_DI] = linear + 8192 + 8;
            const unsigned prior = i & 1 ? softfloat_flag_inexact : softfloat_flag_invalid;
            softfloat_exceptionFlags = prior;
            FPU_STAT_S original = FPU_STAT;
            __typeof__(FPU_REGS) initial_regs = FPU_REGS;
            uint8_t before[96], expected[96];
            memcpy(before, base, sizeof before);
            RSChain initial = x;
            b.plan.stack.run = NULL;
            b.plan.native(&x);
            unsigned result_flags = softfloat_exceptionFlags;
            RSChain want = x;
            __typeof__(FPU_REGS) final_regs = FPU_REGS;
            FPU_STAT_S after = FPU_STAT;
            memcpy(expected, base, sizeof expected);
            FPU_STAT = original;
            FPU_REGS = initial_regs;
            softfloat_exceptionFlags = prior;
            memcpy(base, before, sizeof before);
            x = initial;
            b.plan.stack.run = leaf;
            // A rejected transaction must leave no prefix effects.
#if defined(__aarch64__)
            uint64_t fpcr, fpsr, fpcr2, fpsr2;
            __asm__ volatile("mrs %0, fpcr\n" "mrs %1, fpsr" : "=r"(fpcr), "=r"(fpsr) :: "memory");
#endif
            bool fast = stack_run(&x, &b);
            if (fast && second) ++switched;
#if defined(__aarch64__)
            __asm__ volatile("mrs %0, fpcr\n" "mrs %1, fpsr" : "=r"(fpcr2), "=r"(fpsr2) :: "memory");
            XCHECK(fpcr == fpcr2 && fpsr == fpsr2);
#endif
            if (kind == products+7 && (i & 1)) XCHECK(!fast);
            if (kind >= products+8 && (i & 31) == 0) XCHECK(fast);
            if (i < N && kind >= 30 && kind < bounds && (i & 31) == 18) XCHECK(fast);
            if (i < N && kind >= dots && kind < bounds) {
                if ((i & 31) == 4 || ((i & 31) >= 13 && (i & 31) <= 15)) XCHECK(!fast);
                if ((i & 31) >= 2 && (i & 31) <= 8 && (i & 31) != 4) XCHECK(fast);
            }
            // FST starts at byte 7. Reads at 12 and 4 straddle an
            // edge. The factor at 0 does not overlap the store.
            if ((kind == 37 || kind == 38 || kind == 41) && (i & 31) == 19)
                XCHECK(fast == (kind == 41));
            if ((kind == 32 || kind == 35) && (i & 31) == 19) XCHECK(!fast);
            if ((kind == 2 && (i & 31) == 19) || (kind == 8 && !mode && (i & 31) == 15))
                XCHECK(!fast);
            if (!fast) {
                XCHECK(!memcmp(before, base, sizeof before) &&
                       !memcmp(x.frame.r, initial.frame.r, sizeof x.frame.r));
                XCHECK(!memcmp(&FPU_STAT, &original, sizeof original) &&
                       !memcmp(&FPU_REGS, &initial_regs, sizeof initial_regs));
                XCHECK(softfloat_exceptionFlags == prior);
                XCHECK(x.frame.budget == initial.frame.budget &&
                       x.frame.iterations == initial.frame.iterations);
                b.plan.native(&x);
                ++declined;
            } else ++hits;
            XCHECK(!memcmp(base, expected, sizeof expected));
            XCHECK(!memcmp(want.frame.r, x.frame.r, sizeof x.frame.r));
            XCHECK(want.frame.budget == x.frame.budget && want.frame.iterations == x.frame.iterations);
            XCHECK(want.frame.lhs == x.frame.lhs && want.frame.rhs == x.frame.rhs);
            XCHECK(FPU_STAT.top == after.top && !memcmp(FPU_STAT.tag, after.tag, sizeof after.tag));
            XCHECK(FPU_STAT.mmxenable == after.mmxenable);
            for (unsigned j = 0; j < 9; ++j) XCHECK(!memcmp(FPU_STAT.reg[j].b, after.reg[j].b, 10));
            XCHECK(!memcmp(&FPU_REGS, &final_regs, sizeof final_regs));
            XCHECK(result_flags == softfloat_exceptionFlags);
        }
        if (extra) x87_seed = resume;
        if (hits <= (N + extra) / 8 || (!kind && switched <= N / 16)) {
            fprintf(stderr, "x87 pattern %u CW=%04x, hits=%u switched=%u\n", kind, cw, hits, switched);
            return 0;
        }
        ran += hits;
        if (mode == 2) { wide += hits; restarts += N + extra - hits; }
    }
    x87_seed = product_seed; // Preserve all following randomized test vectors.
    XCHECK(declined && ran && wide && restarts);
    printf("RS x87 PC64: %u exact runs, %u restarts, extended edge cases OK\n", wide, restarts);
    printf("RS x87 ARM stack: %u exact runs, %u guarded restarts\n", ran, declined);
    return 1;
}

// The x87 stack survives unrelated integer operations and a backedge.
// A late non-finite load or invalid store must leave all earlier nodes
// committed and every effect of the current node unobservable.
static int x87_mixed_check(uint32_t linear, unsigned physical)
{
    if (!rs_host_can_compile()) return 1;
    unsigned id = 65000, completed = 0, partial = 0, untouched = 0;
    extern const void * MEMCALL cpu_rs_user_map(void);
    const FPU_STAT_S saved = FPU_STAT;
    const __typeof__(FPU_REGS) old = FPU_REGS;
    unsigned cr0 = CPU_CR0, exceptions = softfloat_exceptionFlags;
    bool grouping = rs_runtime.group;
    rs_runtime.group = true;
    CPU_CR0 &= ~(CPU_CR0_EM | CPU_CR0_TS);
    uint8_t *data = mem + physical;
    laddr2paddr(linear, CPU_PAGE_READ_DATA | CPU_STAT_USER_MODE);
    laddr2paddr(linear, CPU_PAGE_WRITE_DATA | CPU_STAT_USER_MODE);
    static const unsigned precision[] = {64, 53, 24};
    enum { real_trials = 2 * 3 * 28 };
    for (unsigned trial = 0; trial < real_trials + 8; ++trial) {
        bool integer = trial >= real_trials;
        bool load_integer = integer && (trial & 1);
        unsigned kind = integer ? trial & 2 : trial % 28;
        unsigned pc_bits = integer ? (trial & 4 ? 53 : 24) : precision[trial / 28 % 3];
        bool alternate = !integer && trial >= 3 * 28;
        unsigned source = !alternate ? pc_bits : pc_bits != 64 ? 64 :
                          (kind & 1) || (kind >= 4 && kind < 10) ? 53 : 24;
        // Binary32 cannot hold an arbitrary FLD m64 before the first
        // arithmetic instruction. That case stays on the existing path.
        if (pc_bits == 24 && ((kind & 1) || (kind >= 4 && kind < 10))) continue;
        uint8_t bytes[] = {
            0xd9,0x06,                  // FLD [ESI]
            0x83,0xc6,16,0x83,0xc7,8,0x8b,0xd0,
            0xd8,0x4e,0xf4,            // FMUL [ESI-12]
            0xd9,0x46,0xf8,0xde,0xc1,  // FLD [ESI-8] / FADDP
            0x8b,0x46,0xfc,            // MOV EAX,[ESI-4]
            0xd9,0x1f,0x89,0x47,4,     // FSTP [EDI] / MOV [EDI+4],EAX
            0x49,0x75,0                 // DEC ECX / JNZ FLD
        };
        unsigned cut[] = {0,2,10,26,sizeof bytes};
        bytes[sizeof bytes-1] = (uint8_t)(0u - sizeof bytes);
        if (integer) {
            if (load_integer) bytes[0] = 0xdb; // FILD m32
            bytes[21] = 0xdb; // FISTP m32
        }
        if (kind & 1) { bytes[0] = 0xdd; bytes[11] = 0x46; } // FLD f64 / FADD
        // A store can set the working inexact bit without replacing
        // the flags from a previous operation.
        if (kind >= 10) {
            // Compare against an earlier stack node, possibly after an
            // arithmetic instruction. Verify the AX image at FNSTSW and
            // the separate TOP seen by the next iteration.
            static const uint8_t reg[] = {
                0xd8,0x4c,0x26,0xf4, 0xd9,0x46,0xf8, 0xde,0xd9,
                0xdf,0xe0,0xf6,0xc4,0x41,0x75,0
            };
            static const uint8_t ram[] = {
                0xd8,0x8e,0xf4,0xff,0xff,0xff, 0xd8,0x5e,0xf8,
                0xdf,0xe0,0xf6,0xc4,0x41,0x75,0
            };
            memcpy(bytes+10, kind < 16 ? reg : ram, sizeof reg);
            if (kind >= 12 && kind < 16) {
                bytes[17] = 0xda; bytes[18] = 0xe9; // FUCOMPP
            }
            if (kind >= 14 && kind < 16) {
                bytes[10] = 0x8b; bytes[11] = 0xda; // MOV EBX,EDX
                bytes[12] = 0x8b; bytes[13] = 0xd3; // MOV EDX,EBX
            }
            if (kind == 18 || kind == 19) {
                // FCOMP ST(1) takes a register borrowed from outside the
                // graph. No additional memory operand at comparison time.
                const uint8_t tail[] = {
                    0xd8,0x4c,0x26,0xf8, 0x8b,0x46,0xfc, 0xd8,0xd9
                };
                memcpy(bytes+10, tail, sizeof tail);
            }
            if (kind == 20 || kind == 21) {
                // Both inputs to the standalone comparison are carried
                // across the integer node with a nonzero relative TOP.
                const uint8_t preload[] = {
                    0xd8,0x4c,0x26,4, 0xd9,0x46,8
                };
                memmove(bytes+9, bytes+2, 8);
                memcpy(bytes+2, preload, sizeof preload);
                bytes[17] = kind == 20 ? 0xde : 0xda;
                bytes[18] = kind == 20 ? 0xd9 : 0xe9;
                cut[1] = 9;
                cut[2] = 17;
            }
            if (kind >= 24) {
                // Run a balanced predicate while another value is
                // already on the stack. Its pop exposes that value.
                static const uint8_t pair[] = {
                    0xd9,0x86,0xf4,0xff,0xff,0xff, 0xd8,0x5e,0xf8
                };
                static const uint8_t product[] = {
                    0xd9,0x46,0xf4, 0xd8,0x4e,0xf4, 0xd8,0x5e,0xf8
                };
                memcpy(bytes+10, kind < 26 ? pair : product, sizeof pair);
            } else if (kind >= 22) {
                // On lap two, branch past the pop. The join at DEC
                // has two incoming TOPs and different tag sets. The
                // next FLD must reject before any output is changed.
                const uint8_t branch[] = {
                    0x83,0xc6,16, 0x83,0xf9,3, 0x74,16
                };
                memcpy(bytes+2, branch, sizeof branch);
            }
        } else if (kind >= 4) {
            const uint8_t narrow[] = {
                0x8b,0x46,0xfc, 0xd9,0x1f, 0x89,0x47,4, // GPRs around FSTP f32
                0x8b,0xd0,0x8b,0xc2,0x8b,0xd0,0x8b,0xc2
            };
            bytes[0] = 0xdd;
            memcpy(bytes+10, narrow, sizeof narrow);
            if (kind >= 6) {
                // More than two deferred stores, then a forwarded load.
                static const uint8_t tail[] = {0x89,0x17,0x89,0x07,0x8b,0x17,0x8b,0xd2};
                memcpy(bytes + 18, tail, sizeof tail);
            }
            if (kind >= 8) bytes[14] = 0x17; // FST, leaves a different TOP on the backedge
        }
        memcpy(data+512, bytes, sizeof bytes);
        RSBlock leaf[4] = {0};
        const RSBlock *nodes[4];
        RSCode code;
        RSRegion g = {0};
        FPU_CTRLWORD = source == 64 ? 0x37f : source == 53 ? 0x27f : 0x7f;
        rs_x87_select();
        int reserve[4];
        for (unsigned n = 0; n < 4; ++n) {
            RSBlock *b = &leaf[n];
            nodes[n] = b;
            b->tag = 0x408200 + cut[n];
            rs_decode_profile(b, bytes+cut[n], cut[n+1]-cut[n], 3, kind < 4 ? kind >> 1 : kind & 1);
            if (!(n & 1)) {
                bool balanced = kind >= 24 && n == 2 && (source == 64 || kind < 26);
                XCHECK(rs_x87_compile(b) && (balanced ? rs_region_predicate(b) : rs_region_stack(b)));
                reserve[n] = b->plan.stack.clocks - b->op[b->plan.count-1].cycles + 1;
            } else {
                XCHECK(rs_lower_chain(b, &code, RS_USER));
                b->plan.native = rs_host_publish(code.words, code.bytes);
                reserve[n] = b->plan.minimum;
            }
            XCHECK(b->plan.native && b->plan.count == b->count && b->plan.size == cut[n+1]-cut[n]);
        }
        XCHECK(rs_lower_region(nodes, 4, &g, &code) && g.fp_stack && g.span == sizeof bytes);
        XCHECK(g.fp_precision == source && !g.other_precision);
        if (alternate) {
            RSRegion other = g;
            XCHECK(rs_lower_region_as(nodes, 4, &other, &code, pc_bits));
            XCHECK(other.fp_precision == pc_bits);
            other.fp_precision = source;
            XCHECK(!memcmp(&g, &other, sizeof g));
            g.other_precision = pc_bits;
            FPU_CTRLWORD = pc_bits == 64 ? 0x37f : pc_bits == 53 ? 0x27f : 0x7f;
            rs_x87_select();
        }
        RSNative graph = rs_host_publish(code.words, code.bytes);
        XCHECK(graph);
        leaf[0].plan.stack.run = leaf[2].plan.stack.run = NULL;
        for (unsigned i = 0; i < 4096; ++i, ++id) {
            unsigned test = i & 31;
            if (pc_bits != 64) {
                FPU_CTRLWORD = (FPU_CTRLWORD & ~0xc00u) | (((i >> 5) & 3) << 10);
                rs_x87_select();
            }
            for (unsigned off = 0; off < 192; off += 4) {
                uint32_t v = (x87_sample() & 0x807fffffu) | 0x3f800000u;
                if (off % 16 == 4 && ((kind & 1) || kind >= 4)) v = 0x3ff00000 | (v & 0x800fffffu);
                if (test == 1 && off == 16+8) v = 0x7fc00000;
                if (test == 1 && off == 16+4 && kind >= 4 && kind < 10) v = 0x7ff80000;
                if (test == 6 && kind >= 10 && off % 16 != 4) v &= 0x80000000;
                memcpy(data+off, &v, 4);
            }
            // Reject overflow/underflow after a successful FLD and
            // integer node. No pending store or working flag can leak.
            if (load_integer) {
                for (unsigned off = 0; off < 64; off += 16) {
                    int32_t q = (int32_t)(x87_sample() & 0x3fffff) - 0x200000;
                    memcpy(data+off, &q, 4);
                }
            }
            bool range = !load_integer && (test == 8 || test == 9) &&
                         ((pc_bits == 24 && kind == 0) || (pc_bits == 53 && kind == 4));
            if (range && pc_bits == 24) {
                uint32_t operands[] = {test == 8 ? 0x7f7fffff : 0x00800001, test == 8 ? 0x40000000 : 0x3e800000};
                memcpy(data, operands, sizeof operands);
            } else if (range) {
                uint64_t operand = test == 8 ? UINT64_C(0x7fefffffffffffff) : UINT64_C(0x0010000000000000);
                memcpy(data, &operand, sizeof operand);
            }
            // An invalid second-node integer conversion may not
            // retire any part of the node, including its MOV.
            if (integer && test == 10) {
                uint32_t too_large[] = {load_integer ? 2u : 0x40000000u, 0x4e800000, 0};
                memcpy(data, too_large, sizeof too_large);
                range = true;
            }
            bool inexact_load = load_integer && test == 11 && pc_bits == 24;
            if (inexact_load) rs_write(data, 4, 0x1000001);
            RSChain x = {.pc=leaf[0].tag, .code=data+512, .ram=cpu_rs_user_map()};
            x.frame.r[RS_SI] = linear;
            x.frame.r[RS_DI] = linear + (test == 2 ? 504 : test == 3 ? 4084 : 96);
            x.frame.r[RS_CX] = 4;
            x.frame.r[RS_AX] = x87_sample();
            x.frame.budget = test < 6 || (i & 32) ? 600 : 1 + x87_sample() % 90;
            FPU_STATUSWORD = x87_sample() & 0x7f3f;
            FPU_STAT_TOP = (i >> 5) & 7;
            FPU_STAT.mmxenable = 0;
            for (unsigned j = 0; j < 8; ++j) FPU_STAT.tag[j] = TAG_Empty;
            FPU_STAT.tag[8] = TAG_Valid;
            if (test == 4 || test == 5) {
                unsigned j = (FPU_STAT_TOP + (test == 4 ? 7 : 6)) & 7;
                FPU_STAT.tag[j] = TAG_Valid;
                FPU_STAT.reg[j].d = np2a_f80_from_f32(0x3f800000);
            }
            if (kind == 18 || kind == 19) {
                FPU_STAT.tag[FPU_STAT_TOP] = TAG_Valid;
                FPU_STAT.reg[FPU_STAT_TOP].d = np2a_f80_from_f32(
                    test == 6 ? UINT32_C(0x80000000) : UINT32_C(0x3f800000));
            }
            softfloat_exceptionFlags = softfloat_flag_invalid;
            uint8_t before[192], expected[192];
            memcpy(before, data, sizeof before);
            RSChain ref = x;
            FPU_STAT_S original = FPU_STAT;
            __typeof__(FPU_REGS) regs = FPU_REGS;
            RSFlags flags = {0}, result = {0};
            uint32_t pc = x.pc, prev = 0;
            for (unsigned step = 0; step < 16; ++step) {
                if ((kind >= 24 && step == 4) || (kind >= 22 && step == 7)) break;
                unsigned n = kind >= 22 && step == 6 ? 3 : step & 3;
                const RSBlock *b = nodes[n];
                bool compare = kind >= 10;
                bool fault = (!compare && (test == 2 || test == 3)) ||
                             (test == 5 && (kind < 4 || (compare && (kind < 16 || kind >= 24))));
                bool preloaded = kind == 20 || kind == 21;
                unsigned nan_step = (kind < 4 || compare) && !preloaded ? 6 : 4;
                if ((kind >= 8 && !compare && step == 4) || ref.frame.budget < reserve[n] ||
                    ((test == 4 || inexact_load || (preloaded && test == 5)) && step == 0) ||
                    (test == 1 && kind < 22 && step == nan_step) ||
                    ((range || fault) && step == 2)) break;
                XCHECK(pc == b->tag);
                ref.issue = b;
                ref.pc = pc;
                ref.code = x.code + cut[n];
                ref.frame.carry = flags.low & RS_CF;
                ref.frame.zero_value = !(flags.low & RS_ZF);
                b->plan.native(&ref);
                RSProgress stop = rs_unpack(ref.frame.iterations);
                XCHECK(stop.count == b->count);
                flags = rs_exit_flags(b, &ref.frame, flags, stop.writer);
                pc += stop.size;
                const RSOp *end = b->op + b->count-1;
                prev = pc - end->len;
                if (end->kind == RS_JCC && rs_take(end, flags, ref.frame.r[RS_CX])) {
                    pc += end->imm;
                    ref.frame.budget -= (int)rs_branch_cost(end) - end->cycles;
                }
            }
            FPU_STAT_S after = FPU_STAT;
            __typeof__(FPU_REGS) final = FPU_REGS;
            unsigned flags_after = softfloat_exceptionFlags;
            memcpy(expected, data, sizeof expected);
            memcpy(data, before, sizeof before);
            FPU_STAT = original;
            FPU_REGS = regs;
            softfloat_exceptionFlags = softfloat_flag_invalid;
            if (!(i & 31)) {
                // Without an alternate, request the other precision.
                // Otherwise use directed PC64 or unmask an exception.
                unsigned reject = !alternate ? 0x200 : pc_bits == 64 ? 0x400 : 1;
                FPU_CTRLWORD ^= reject;
                XCHECK(!rs_x87_enter(&x, &g));
                FPU_CTRLWORD ^= reject;
            }
            XCHECK(rs_x87_enter(&x, &g) && x.fp_precision == pc_bits);
#if defined(__aarch64__)
            uint64_t fpcr, fpsr, control, status, after_control, after_status;
            __asm__ volatile("mrs %0, fpcr\n" "mrs %1, fpsr" : "=r"(fpcr), "=r"(fpsr) :: "memory");
            control = fpcr ^ ((uint64_t)(i & 7) << 22);
            status = fpsr ^ (i & 31);
            __asm__ volatile("msr fpcr, %0\n" "msr fpsr, %1" :: "r"(control), "r"(status) : "memory");
#endif
            graph(&x);
#if defined(__aarch64__)
            __asm__ volatile("mrs %0, fpcr\n" "mrs %1, fpsr\n" "msr fpcr, %2\n" "msr fpsr, %3"
                             : "=&r"(after_control), "=&r"(after_status) : "r"(fpcr), "r"(fpsr) : "memory");
            XCHECK(control == after_control && status == after_status);
#endif
            if (x.fp_id) rs_x87_leave(&x, &g);
            XCHECK(!!x.last == !!prev);
            if (x.last) {
                uint32_t next, last;
                XCHECK(rs_region_finish(&g, &x, &next, &last, &result));
                XCHECK(next == pc && last == prev && result.low == flags.low && result.ov == flags.ov);
                if (next == g.low + g.span) ++completed;
                else ++partial;
            } else ++untouched;
            XCHECK(!memcmp(x.frame.r, ref.frame.r, sizeof x.frame.r));
            XCHECK(x.frame.budget == ref.frame.budget);
            XCHECK(!memcmp(expected, data, sizeof expected) && !memcmp(bytes, data+512, sizeof bytes));
            XCHECK(!memcmp(&FPU_REGS, &final, sizeof final));
            XCHECK(!memcmp(&FPU_STAT, &after, sizeof after));
            XCHECK(softfloat_exceptionFlags == flags_after);
        }
    }
    XCHECK(completed && partial && untouched);
    FPU_STAT = saved;
    FPU_REGS = old;
    CPU_CR0 = cr0;
    softfloat_exceptionFlags = exceptions;
    rs_runtime.group = grouping;
    printf("RS x87 mixed: %u loops, %u partial exits, %u restarts\n", completed, partial, untouched);
    return 1;
}

// Cross an x87/integer backedge, including a bad operand on the next
// lap after a successful FCOMP. The reference executes only whole nodes
// with the existing linked SoftFloat path and the scalar integer leaf.
static int x87_graph_check(uint32_t linear, unsigned physical)
{
    unsigned id = 32771, ran = 0, restarts = 0, later = 0;
    extern const void * MEMCALL cpu_rs_user_map(void);
    if (!rs_host_can_compile()) return 1;
    CPU_CR0 &= ~(CPU_CR0_EM | CPU_CR0_TS);
    laddr2paddr(linear, CPU_PAGE_READ_DATA | CPU_STAT_USER_MODE);
    for (unsigned kind = 0; kind < 5; ++kind) {
        uint8_t bytes[37] = {
            0xd9,0x06,        // FLD [ESI]
            0xd8,0x4e,8,      // FMUL [ESI+8]
            0xd8,0x5e,16,     // FCOMP [ESI+16]
            0xdf,0xe0,        // FNSTSW AX
            0xf6,0xc4,0x41,   // TEST AH,C0|C3
            0x75,0x40,        // JNZ outside
            0x83,0xc6,24,0x49,0x75,0xeb // ADD ESI,24 / DEC ECX / JNZ FLD
        };
        if (kind & 1) { bytes[0] = 0xdd; bytes[2] = 0xdc; }
        if (kind & 2) { bytes[5] = 0xdc; bytes[12] = 0x45; bytes[13] = 0x7a; }
        unsigned split = 15;
        if (kind == 4) {
            // Keep the integer edge live across three products, FCOMP
            // and a failed access or numeric guard on the next lap.
            const uint8_t dot[] = {
                0xd9,0x06, 0xd8,0x4e,4, 0xd9,0x46,8, 0xd8,0x4e,12,
                0xde,0xc1, 0xd9,0x46,16, 0xd8,0x4e,20, 0xde,0xc1
            };
            memmove(bytes + sizeof dot, bytes + 5, 16);
            memcpy(bytes, dot, sizeof dot);
            split = sizeof dot + 10;
            bytes[split + 5] = (uint8_t)(0u - split - 6);
        }
        RSBlock a = {.tag = 0x408020}, b = {.tag = 0x408020 + split};
        const RSBlock *nodes[] = {&a, &b};
        RSCode code;
        RSRegion g = {0};
        FPU_CTRLWORD = 0x37f;
        rs_x87_select();
        rs_decode_block(&a, bytes, split, RS_OP32 | RS_AS32);
        rs_decode_block(&b, bytes + split, 6, RS_OP32 | RS_AS32);
        XCHECK(rs_x87_compile(&a) && rs_region_predicate(&a));
        XCHECK(rs_lower_chain(&b, &code, RS_USER));
        b.plan.native = rs_host_publish(code.words, code.bytes);
        XCHECK(b.plan.native && rs_lower_region(nodes, 2, &g, &code));
        XCHECK(g.fp_empty == (kind == 4 ? 192u : 128u) && !g.vectors && g.ram && g.span == split + 6);
        RSNative graph = rs_host_publish(code.words, code.bytes);
        XCHECK(graph);
        int reserve = a.plan.stack.clocks - a.op[a.plan.count-1].cycles + 1;
        a.plan.stack.run = NULL;
        memcpy(mem + physical + 192, bytes, split + 6);
        for (unsigned i = 0; i < 4096; ++i) {
            id = 40000 + kind*4096 + i;
            unsigned test = i & 31, fault = test == 1 || test == 2 ? 0 : test == 3 || test == 4 ? 1 : 7;
            unsigned delta = test == 2 ? 4078 : 0;
            RSChain x = {.pc = a.tag, .ram = cpu_rs_user_map(), .code = mem + physical + 192};
            x.frame.r[RS_SI] = linear + delta;
            x.frame.r[RS_CX] = 4;
            x.frame.r[RS_AX] = x87_sample();
            x.frame.budget = i & 32 ? 500 : 1 + x87_sample() % 70;
            FPU_CTRLWORD = test == 5 ? 0x27f : 0x37f;
            rs_x87_select();
            FPU_STATUSWORD = x87_sample() & 0x473f;
            FPU_STAT_TOP = x87_sample() & 7;
            FPU_STAT.tag[(FPU_STAT_TOP + 7) & 7] = test == 6 ? TAG_Valid : TAG_Empty;
            if (kind == 4) FPU_STAT.tag[(FPU_STAT_TOP + 6) & 7] = TAG_Empty;
            FPU_STAT.tag[8] = test == 7 ? TAG_Empty : TAG_Valid;
            if (test == 8) CPU_CR0 |= CPU_CR0_TS;
            else CPU_CR0 &= ~CPU_CR0_TS;
            softfloat_exceptionFlags = 0;
            if (test >= 5 && test <= 8) {
                XCHECK(!rs_x87_enter(&x, &g));
                continue;
            }
            for (unsigned j = 0; j < 12; ++j) {
                unsigned k = j % 3;
                bool wide = k == 2 ? (kind & 2) : (kind & 1);
                uint64_t v = x87_sample();
                if (wide) v = (v << 32) | x87_sample();
                // Finite normals, both signs, with frequent equality
                // and signed-zero pairs. A known fault is never read.
                v = wide ? (v & UINT64_C(0x800fffffffffffff)) | UINT64_C(0x3ff0000000000000)
                         : (v & 0x807fffffu) | 0x3f800000u;
                if (test <= 4 || test == 9) v = wide ? UINT64_C(0x3ff0000000000000) : 0x3f800000;
                if (test <= 4 && k == 2) v = 0;
                if (test == 10 || test == 11) v &= UINT64_C(1) << (wide ? 63 : 31);
                if (test == 12 && k == 2) v = 0;
                if (j == fault * 3 + 2)
                    v = test == 4 ? 1 : wide ? UINT64_C(0x7ff8000000000000) : 0x7fc00000;
                if (kind == 4) {
                    unsigned factor = test <= 4 ? 0x3f800000u : 0x3f800000u | (x87_sample() & 0x807fffffu);
                    v |= (uint64_t)factor << 32;
                }
                memcpy(mem + physical + 8*j, &v, 8);
            }
            FPU_STAT_S original = FPU_STAT;
            __typeof__(FPU_REGS) regs = FPU_REGS;
            RSChain want = x;
            RSFlags flags = {0}, actual = {0};
            uint32_t pc = a.tag, prev = 0;
            unsigned laps = 0;
            while (pc == a.tag || pc == b.tag) {
                const RSBlock *leaf = pc == a.tag ? &a : &b;
                if (want.frame.budget < (leaf == &a ? reserve : b.plan.minimum)) break;
                if (leaf == &a && laps++ == fault) break;
                want.issue = leaf;
                want.pc = pc;
                want.code = x.code + pc - a.tag;
                leaf->plan.native(&want);
                RSProgress stop = rs_unpack(want.frame.iterations);
                XCHECK(stop.count == leaf->plan.count);
                flags = rs_exit_flags(leaf, &want.frame, flags, stop.writer);
                const RSOp *last = leaf->op + stop.count - 1;
                pc += stop.size;
                prev = pc - last->len;
                if (rs_take(last, flags, want.frame.r[RS_CX])) {
                    pc += last->imm;
                    want.frame.budget -= (int)rs_branch_cost(last) - last->cycles;
                }
            }
            FPU_STAT_S after = FPU_STAT;
            __typeof__(FPU_REGS) final = FPU_REGS;
            unsigned exceptions = softfloat_exceptionFlags;
            FPU_STAT = original;
            FPU_REGS = regs;
            softfloat_exceptionFlags = 0;
            XCHECK(rs_x87_enter(&x, &g));
            graph(&x);
            if (x.fp_dirty) rs_x87_leave(&x, &g);
            XCHECK(!!x.last == !!prev);
            if (x.last) {
                uint32_t next, last;
                XCHECK(rs_region_finish(&g, &x, &next, &last, &actual));
                XCHECK(next == pc && last == prev && actual.low == flags.low && !!actual.ov == !!flags.ov);
                ++ran;
                if (fault == 1 && laps == 2) ++later;
            } else ++restarts;
            XCHECK(!memcmp(want.frame.r, x.frame.r, sizeof x.frame.r));
            XCHECK(want.frame.budget == x.frame.budget);
            XCHECK(FPU_STAT.top == after.top && !memcmp(FPU_STAT.tag, after.tag, sizeof after.tag));
            XCHECK(FPU_STAT.mmxenable == after.mmxenable);
            for (unsigned j = 0; j < 9; ++j) XCHECK(!memcmp(FPU_STAT.reg[j].b, after.reg[j].b, 10));
            XCHECK(!memcmp(&FPU_REGS, &final, sizeof final));
            XCHECK(exceptions == softfloat_exceptionFlags);
        }
    }
    XCHECK(ran && restarts && later);
    printf("RS x87 graphs: %u completed prefixes, %u restarts, %u late guards\n", ran, restarts, later);
    return 1;
}

static int x87_predicate_check(uint32_t linear, unsigned physical)
{
    enum { id = 32770 };
    unsigned hit = 0, retry = 0;
    extern const void * MEMCALL cpu_rs_user_map(void);
    for (unsigned kind = 0; kind < 8; ++kind) {
        uint8_t bytes[] = {
            0x8b,0x37,           // MOV ESI,[EDI]
            0xd9,0x06,           // FLD [ESI]
            0xd8,0x19,           // FCOMP [ECX]
            0xdf,0xe0,           // FNSTSW AX
            0xf6,0xc4,0x45,      // TEST AH,C0|C2|C3
            0x7a,0xe1            // JP
        };
        if (kind & 1) bytes[2] = 0xdd;
        if (kind & 2) bytes[4] = 0xdc;
        unsigned start = kind & 4 ? 0 : 2;
        RSBlock b = {0};
        rs_decode_block(&b, bytes + start, sizeof bytes - start, RS_OP32 | RS_AS32);
        b.tag = 0x408020;
        XCHECK(rs_x87_compile(&b) && b.plan.native == linked_predicate);
        // The taken and sequential exits both leave this graph. Include
        // an unrelated second node so each compiled path is exercised
        // with a non-trivial graph span and the original live budget.
        const uint8_t suffix[] = {0x49,0x75,0x43};
        RSBlock tail = {.tag = 0x408040};
        rs_decode_block(&tail, suffix, sizeof suffix, RS_OP32 | RS_AS32);
        RSCode code;
        RSRegion g = {0};
        RSNative graph = NULL;
        unsigned native = 0, exit = 0;
        if (rs_host_can_compile()) {
            const RSBlock *nodes[] = {&b, &tail};
            XCHECK(rs_lower_chain(&tail, &code, RS_USER));
            XCHECK(rs_lower_region(nodes, 2, &g, &code) && g.fp_empty == 128 && !g.fp_math);
            graph = rs_host_publish(code.words, code.bytes);
            XCHECK(graph);
        }
        for (unsigned i = 0; i < 4096; ++i) {
            RSChain x = {.pc = 0x408020, .code = mem + physical + 64, .issue = &b,
                         .ram = (i & 31) == 2 ? NULL : cpu_rs_user_map()};
            x.frame.budget = i & 32 ? 200 : 1 + (int)(x87_sample() % 28);
            x.frame.r[RS_AX] = x87_sample();
            x.frame.r[RS_SI] = start ? linear : 0xdeadbeef;
            x.frame.r[RS_CX] = linear + ((i & 31) == 1 ? 4094 : 8);
            x.frame.r[RS_DI] = linear + ((i & 31) == 3 ? 4095 : 24);
            uint64_t values[] = {x87_operand(), x87_operand()};
            memcpy(mem + physical, values, sizeof values);
            memcpy(mem + physical + 24, &linear, 4);
            FPU_CTRLWORD = 0x7f | ((i & 15) << 8);
            if ((i & 31) == 4) FPU_CTRLWORD &= ~1;
            FPU_STATUSWORD = x87_sample() & 0x473f;
            FPU_STAT_TOP = x87_sample() & 7;
            FPU_STAT.tag[8] = x87_sample() % 4;
            FPU_STAT.tag[(FPU_STAT_TOP + 7) & 7] = x87_sample() % 4;
            rs_x87_select();
            softfloat_exceptionFlags = 0;
            FPU_STAT_S original = FPU_STAT;
            __typeof__(FPU_REGS) regs = FPU_REGS;
            RSChain expected = x;
            linked_x87(&expected);
            unsigned flags = softfloat_exceptionFlags;
            FPU_STAT_S after = FPU_STAT;
            __typeof__(FPU_REGS) final = FPU_REGS;
            FPU_STAT = original;
            FPU_REGS = regs;
            softfloat_exceptionFlags = 0;
            RSChain test = x;
            if (graph && rs_x87_enter(&test, &g)) {
                softfloat_exceptionFlags = softfloat_flag_inexact;
                graph(&test);
                if (test.last) {
                    ++native;
                    XCHECK(test.fp_dirty == 384);
                    rs_x87_leave(&test, &g);
                    XCHECK(softfloat_exceptionFlags == softfloat_flag_inexact);
                    XCHECK(!memcmp(test.frame.r, expected.frame.r, sizeof test.frame.r));
                    XCHECK(!memcmp(FPU_STAT.tag, after.tag, sizeof after.tag) && FPU_STAT.top == after.top);
                    for (unsigned j = 0; j < 9; ++j)
                        XCHECK(!memcmp(FPU_STAT.reg[j].b, after.reg[j].b, 10));
                    XCHECK(!memcmp(&FPU_REGS, &final, sizeof final));
                    const RSOp *last = b.op + b.plan.count - 1;
                    RSFlags f = rs_exit_flags(&b, &expected.frame, (RSFlags){0}, b.plan.count - 1);
                    bool branch = rs_take(last, f, expected.frame.r[RS_CX]);
                    XCHECK(!!(test.last & RS_REGION_TAKEN) == branch);
                    XCHECK(test.frame.budget == expected.frame.budget -
                           (branch ? (int)rs_branch_cost(last) - last->cycles : 0));
                } else {
                    ++exit;
                    XCHECK(!test.fp_dirty && test.frame.budget == x.frame.budget);
                    XCHECK(!memcmp(test.frame.r, x.frame.r, sizeof test.frame.r));
                    XCHECK(!memcmp(&FPU_REGS, &regs, sizeof regs));
                }
                FPU_STAT = original;
                FPU_REGS = regs;
                softfloat_exceptionFlags = 0;
            }
            if (predicate_run(&x, &b)) ++hit;
            else {
                XCHECK(!memcmp(&FPU_REGS, &regs, sizeof regs));
                XCHECK(x.frame.r[RS_SI] == (start ? linear : 0xdeadbeef));
                b.plan.native(&x);
                ++retry;
            }
            XCHECK(x.frame.iterations == expected.frame.iterations && x.frame.budget == expected.frame.budget);
            XCHECK(!memcmp(x.frame.r, expected.frame.r, sizeof x.frame.r));
            XCHECK(x.frame.lhs == expected.frame.lhs && x.frame.rhs == expected.frame.rhs);
            XCHECK(!memcmp(FPU_STAT.tag, after.tag, sizeof after.tag) && FPU_STAT.top == after.top);
            XCHECK(FPU_STAT.mmxenable == after.mmxenable && softfloat_exceptionFlags == flags);
            for (unsigned j = 0; j < 9; ++j) XCHECK(!memcmp(FPU_STAT.reg[j].b, after.reg[j].b, 10));
            XCHECK(!memcmp(&FPU_REGS, &final, sizeof final));
        }
        XCHECK(!graph || (native && exit));
    }
    XCHECK(hit && retry);
    printf("RS x87 predicates: %u exact, %u split at guards\n", hit, retry);
    return 1;
}

// Retire the same FP prefix twice. The second execution starts with
// *different* architectural GPRs and budget. Only the live chain frame
// contains the real address and remaining cycles.
// Exercise real decoded slots and the paged entry path. A slot
// number alone never authorizes execution after eviction or remapping.
static RSBlock *cache_leaf_profile(uint32_t tag, const uint8_t *bytes, unsigned count, bool issue,
                                   RSPath path)
{
    RSBlock *b = rs_slot(tag);
    *b = (RSBlock){.tag = tag};
    rs_decode_profile(b, bytes, count, RS_OP32 | RS_AS32, issue);
    RSCode code;
    if (b->size != count || !rs_lower_chain(b, &code, path)) return NULL;
    b->plan.native = rs_host_publish(code.words, code.bytes);
    b->plan.generation = rs_host_generation();
    b->plan.visits = RS_HOT;
    return b->plan.native ? b : NULL;
}

static RSBlock *cache_leaf(uint32_t tag, const uint8_t *bytes, unsigned count)
{
    return cache_leaf_profile(tag, bytes, count, false, RS_USER);
}

// Exercise publication and selection through the ordinary cache. A
// halfway addition must distinguish 24-bit and extended significands.
static int cache_precisions(uint32_t linear, unsigned physical)
{
    unsigned id = 102000;
    static const uint8_t bytes[] = {
        0xd9,0x06, 0xd8,0x46,4, 0xdd,0x1f, // FLD, FADD, FSTP m64
        0x8b,0x16, 0xeb,0                   // MOV EDX,[ESI], JMP next
    };
    uint8_t *code = mem + physical + 1728;
    memcpy(code, bytes, sizeof bytes);
    unsigned tag = linear + 1728;
    unsigned cr0 = CPU_CR0, exceptions = softfloat_exceptionFlags;
    const FPU_STAT_S saved = FPU_STAT;
    const __typeof__(FPU_REGS) old = FPU_REGS;
    bool group = rs_runtime.group;
    rs_runtime.group = true;
    CPU_CR0 &= ~(CPU_CR0_TS | CPU_CR0_EM);
    FPU_CTRLWORD = 0x37f;
    FPU_STATUSWORD = FPU_STAT_TOP = 0;
    for (unsigned i = 0; i < 8; ++i) FPU_STAT.tag[i] = TAG_Empty;
    FPU_STAT.tag[8] = TAG_Valid;
    rs_x87_select();
    RSBlock *head = rs_slot(tag);
    *head = (RSBlock){.tag = tag};
    rs_decode_block(head, code, 7, RS_OP32 | RS_AS32);
    XCHECK(rs_x87_compile(head) && rs_region_stack(head));
    head->plan.visits = RS_HOT;
    XCHECK(cache_leaf(tag + 7, code + 7, 4));
    rs_region_build(head);
    XCHECK(head->plan.visits == RS_LINKED && rs_region_cached(head));
    unsigned page = linear >> 12;
    RSUserMap *map = calloc(1, sizeof(*map));
    XCHECK(map);
    uintptr_t bias = (uintptr_t)(mem + physical) - linear;
    map->read[page] = map->write[page] = bias;
    uint32_t operands[] = {0x3f800000, 0x33800000};
    memcpy(code+32, operands, sizeof operands);
    for (unsigned i = 0; i <= 4096; ++i, ++id) {
        RSChain x = {.ram=map};
        RSFlags flags = {0};
        uint32_t pc = tag, prev = 0;
        x.frame.budget = 100;
        x.frame.r[RS_SI] = tag + 32;
        x.frame.r[RS_DI] = tag + 48;
        FPU_CTRLWORD = (i & 1) ? 0x37f : 0x7f;
        if ((i & 7) == 2) FPU_CTRLWORD = 0x27f; // third precision
        if ((i & 7) == 3) FPU_CTRLWORD |= 0x400; // rounding down
        map->write[page] = (i & 7) == 4 ? 0 : bias;
        rs_x87_select();
        memset(code+48, 0, 8);
        const RSOp *op = rs_region_run(head, &x, code, &pc, &prev, &flags);
        uint64_t result;
        memcpy(&result, code+48, 8);
        if (!i) {
            XCHECK(!op && !result && head->plan.visits == RS_HOT && head->plan.region_precision == 24);
            rs_region_build(head);
            const RSRegionCode *e = rs_region_cached(head);
            XCHECK(e && e->run && e->alternate && e->graph.other_precision == 24);
            continue;
        }
        if ((i & 7) >= 2 && (i & 7) <= 4) {
            XCHECK(!op && !result && pc == tag && !prev && x.frame.budget == 100);
        } else {
            XCHECK(op && pc == tag + sizeof bytes && prev == tag + 9);
            XCHECK(x.frame.r[RS_DX] == operands[0]);
            XCHECK(result == ((i & 1) ? UINT64_C(0x3ff0000010000000) : UINT64_C(0x3ff0000000000000)));
        }
        XCHECK(head->plan.visits == RS_LINKED && FPU_STAT_TOP == 0);
    }
    free(map);
    FPU_STAT = saved;
    FPU_REGS = old;
    CPU_CR0 = cr0;
    softfloat_exceptionFlags = exceptions;
    rs_runtime.group = group;
    rs_x87_select();
    puts("RS regions: 4096 alternating x87 entries, unsupported modes and revoked stores OK");
    return 1;
}

// Check both dispatch paths against byte arithmetic. Reject the
// overlapping code and partial-page stores after the earlier MMX ops.
static int cache_mmx(uint32_t linear, unsigned physical)
{
    unsigned id = 98400;
    I386STAT initial = CPU_STATSAVE;
    __typeof__(i386cpuid) identity = i386cpuid;
    i386cpuid.cpu_family = RS_FAMILY;
    i386cpuid.cpu_model = RS_MODEL;
    i386cpuid.cpu_stepping = RS_STEPPING;
    i386cpuid.cpu_feature |= CPU_FEATURE_MMX | CPU_FEATURE_SSE | CPU_FEATURE_SSE2;
    CPU_CR0 &= ~(CPU_CR0_TS | CPU_CR0_EM);
    uint8_t *code = mem + physical + 2312;
    uint32_t tag = linear + 2312;
    static const uint8_t bytes[] = {
        0x0f,0x6f,0x06, 0x0f,0xdc,0xc1, 0x0f,0x7f,0x07, 0xeb,0,
        0x0f,0xef,0xc2, 0x0f,0x7f,0x47,8, 0xeb,0x1a
    };
    memcpy(code, bytes, sizeof bytes);
    RSBlock *nodes[] = {rs_slot(tag), rs_slot(tag + 11)};
    for (unsigned n = 0; n < 2; ++n) {
        RSBlock *b = nodes[n];
        unsigned pos = n ? 11 : 0, length = n ? sizeof bytes - 11 : 11;
        *b = (RSBlock){.tag = tag + pos};
        rs_decode_block(b, code + pos, length, RS_OP32 | RS_AS32);
        RSCode text;
        XCHECK(b->size == length);
        XCHECK(rs_lower_chain_target(b, &text, RS_USER, RS_CHAIN_XMM) && b->plan.bank == 8);
        b->plan.native = rs_host_publish(text.words, text.bytes);
        b->plan.generation = rs_host_generation();
        b->plan.visits = RS_HOT;
        XCHECK(b->plan.native && b->count == b->plan.count);
    }
    XCHECK(laddr2paddr(tag, CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE) == physical + 2312);
    laddr2paddr(linear, CPU_PAGE_READ_DATA | CPU_STAT_USER_MODE);
    laddr2paddr(linear, CPU_PAGE_WRITE_DATA | CPU_STAT_USER_MODE);
    rs_region_build(nodes[0]);
    XCHECK(nodes[0]->plan.visits == RS_LINKED && rs_region_cached(nodes[0]));
    nodes[1]->plan.visits = RS_DECLINED;
    for (unsigned i = 0; i < 16384; ++i, ++id) {
        nodes[0]->plan.visits = i & 8 ? RS_LINKED : RS_DECLINED;
        unsigned test = i & 7;
        CPU_CR0 = (CPU_CR0 & ~CPU_CR0_TS) | (test == 6 ? CPU_CR0_TS : 0);
        i386cpuid.cpu_feature |= CPU_FEATURE_MMX;
        if (test == 7) i386cpuid.cpu_feature &= ~CPU_FEATURE_MMX;
        unsigned src = test == 2 ? 4089 : 128 + (i >> 5 & 31);
        unsigned dst = test == 3 ? 4090 : test == 4 ? 2312 : test == 5 ? 4088 : 320 + (i >> 4 & 63);
        FPU_STAT.mmxenable = 0;
        FPU_STAT_TOP = (i >> 4) & 7;
        FPU_STATUSWORD = i ^ 0x3f38;
        uint8_t sum[8], out[8], a[8];
        for (unsigned k = 0; k < 8; k++) {
            FPU_STAT.tag[k] = k & 1 ? TAG_Empty : TAG_Valid;
            a[k] = (i * 41 + k * 7) & 255;
            FPU_STAT.reg[1].b[k] = (i / 17 + k * 53) & 255;
            FPU_STAT.reg[2].b[k] = (i / 31 + k * 23) & 255;
            unsigned c = a[k] + FPU_STAT.reg[1].b[k];
            sum[k] = c > 255 ? 255 : c;
            out[k] = sum[k] ^ FPU_STAT.reg[2].b[k];
        }
        if (test != 2) memcpy(mem + physical + src, a, 8);
        FPU_STAT_S after = FPU_STAT;
        CPU_EIP = tag;
        CPU_ESI = linear + src;
        CPU_EDI = linear + dst;
        CPU_BASECLOCK = CPU_REMCLOCK = 512;
        bool run = test != 2 && test < 6;
        XCHECK(rs_chain_execute(nodes[0], tag, code) == run);
        if (run) {
            after.mmxenable = 1;
            for (unsigned k = 0; k < 8; k++) {
                after.tag[k] = TAG_Valid;
                after.reg[k].ul.ext = 0xffff;
            }
            memcpy(after.reg[0].b, test == 3 || test == 4 ? sum : out, 8);
            XCHECK(!FPU_STAT_TOP && !(FPU_STATUSWORD & 0x3800));
        }
        XCHECK(CPU_EIP == tag + (!run ? 0 : (test == 3 || test == 4) ? 6 :
                                     test == 5 ? 14 : sizeof bytes + 0x1a));
        XCHECK(!memcmp(code, bytes, sizeof bytes));
        XCHECK(!memcmp(after.reg, FPU_STAT.reg, sizeof after.reg));
        XCHECK(!memcmp(after.tag, FPU_STAT.tag, sizeof after.tag));
        XCHECK(FPU_STAT.mmxenable == after.mmxenable);
        if (test == 5 || test < 2) XCHECK(!memcmp(sum, mem + physical + dst, 8));
        if (test < 2) XCHECK(!memcmp(out, mem + physical + dst + 8, 8));
    }
    for (unsigned n = 0; n < 2; ++n) nodes[n]->plan = (RSPlan){0};
    CPU_STATSAVE = initial;
    i386cpuid = identity;
    puts("RS MMX: 16384 comparisons with x87 aliases, late guards and TS OK");
    return 1;
}

// Standalone EMMS, a pair of MOVQ transfers, then integer MOVs.
// Only a complete EMMS can make the x87 registers empty.
static int cache_emms(uint32_t linear, unsigned physical)
{
    unsigned id = 0;
    I386STAT initial = CPU_STATSAVE;
    __typeof__(i386cpuid) identity = i386cpuid;
    i386cpuid.cpu_family = RS_FAMILY;
    i386cpuid.cpu_model = RS_MODEL;
    i386cpuid.cpu_stepping = RS_STEPPING;
    static const uint8_t bytes[][9] = {
        {2, 0x0f,0x77},
        {8, 0x0f,0x6f,0x06, 0x0f,0x7f,0x07, 0x0f,0x77},
        {6, 0x89,0xd8, 0x8b,0x0e, 0x0f,0x77}
    };
    static const uint8_t prefix[] = {0x66,0x67,0x26,0x2e,0x36,0x3e,0x64,0x65,0xf0,0xf2,0xf3};
    RSOp op;
    for (unsigned j = 0; j < sizeof prefix; ++j) {
        uint8_t data[] = {prefix[j],0x0f,0x77};
        XCHECK(rs_decode(&op, data, 3, 3) && op.kind == RS_SERVICE);
    }
    XCHECK(rs_decode(&op, bytes[0] + 1, 1, 3) == 1 && op.kind == RS_SERVICE);
    XCHECK(rs_decode(&op, bytes[0] + 1, 2, 0) == 1 && op.kind == RS_SERVICE);
    XCHECK(rs_decode(&op, bytes[0] + 1, 2, 3) == 2 && op.kind == RS_EMMS && op.cycles == 2);
    uint32_t tag = linear + 2608;
    uint8_t *code = mem + physical + 2608;
    XCHECK(laddr2paddr(tag, CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE) == physical + 2608);
    laddr2paddr(linear, CPU_PAGE_READ_DATA | CPU_STAT_USER_MODE);
    laddr2paddr(linear, CPU_PAGE_WRITE_DATA | CPU_STAT_USER_MODE);
    for (unsigned seq = 0; seq < 3; ++seq) {
        RSBlock *b = rs_slot(tag);
        unsigned len = bytes[seq][0];
        memcpy(code, bytes[seq] + 1, len);
        *b = (RSBlock){.tag = tag};
        rs_decode_block(b, code, len, RS_OP32 | RS_AS32);
        RSCode text;
        XCHECK(b->size == len && b->op[b->count - 1].kind == RS_EMMS);
        XCHECK(rs_lower_chain_target(b, &text, RS_USER, RS_CHAIN_XMM));
        XCHECK(b->plan.emms && b->plan.count == b->count && !rs_region_node(b));
        b->plan.native = rs_host_publish(text.words, text.bytes);
        XCHECK(b->plan.native);
        b->plan.generation = rs_host_generation();
        b->plan.visits = RS_DECLINED;
        for (unsigned i = 0; i < 4096; ++i, ++id) {
            unsigned gate = i & 7;
            CPU_CR0 &= ~(CPU_CR0_TS | CPU_CR0_EM);
            if (gate == 0 || gate == 1) CPU_CR0 |= CPU_CR0_TS;
            if (gate == 0 || gate == 2) CPU_CR0 |= CPU_CR0_EM;
            i386cpuid.cpu_feature |= CPU_FEATURE_MMX | CPU_FEATURE_SSE | CPU_FEATURE_SSE2;
            if (gate == 3) i386cpuid.cpu_feature &= ~CPU_FEATURE_MMX;
            if (gate == 4) i386cpuid.cpu_feature &= ~CPU_FEATURE_SSE2;
            CPU_EIP = tag;
            CPU_ESI = linear + ((i & 8) ? 4095 : 160);
            CPU_EDI = linear + ((i & 16) ? 4091 : 256);
            CPU_BASECLOCK = CPU_REMCLOCK = 128;
            FPU_STAT.mmxenable = (i >> 5) & 1;
            FPU_STAT_TOP = (i >> 6) & 7;
            FPU_STATUSWORD = x87_sample();
            for (unsigned k = 0; k < 9; ++k) {
                FPU_STAT.tag[k] = x87_sample() & 3;
                for (unsigned j = 0; j < 8; ++j) FPU_STAT.reg[k].b[j] = x87_sample();
            }
            FPU_STAT_S want = FPU_STAT;
            __typeof__(FPU_REGS) regs = FPU_REGS;
            bool valid = gate >= 5, fetched = valid && !(i & 8);
            unsigned count = valid ? b->count : 0;
            if (seq == 1 && valid && !fetched) count = 0;
            if (seq == 1 && fetched && (i & 16)) count = 1;
            if (seq == 2 && valid && !fetched) count = 1;
            if (seq == 1 && fetched) {
                memcpy(want.reg[0].b, mem + physical + 160, 8);
                if (!want.mmxenable) for (unsigned k = 0; k < 8; ++k) {
                    want.tag[k] = TAG_Valid;
                    want.reg[k].ul.ext = 0xffff;
                }
                want.mmxenable = 1;
                want.top = 0;
                regs.status &= ~0x3800;
            }
            if (count == b->count) {
                for (unsigned k = 0; k < 8; ++k) want.tag[k] = TAG_Empty;
                want.mmxenable = 0;
                want.top = 0;
                regs.status &= ~0x3800;
            }
            XCHECK(rs_chain_execute(b, tag, code) == (count != 0));
            XCHECK(!memcmp(&want, &FPU_STAT, sizeof want));
            XCHECK(!memcmp(&regs, &FPU_REGS, sizeof regs));
            unsigned pc = tag, cycles = 0;
            for (unsigned k = 0; k < count; ++k) {
                XCHECK(k + 1 != count || CPU_PREV_EIP == pc);
                pc += b->op[k].len;
                cycles += b->op[k].cycles;
            }
            XCHECK(CPU_EIP == pc && CPU_REMCLOCK == 128 - (int)cycles);
        }
        b->plan = (RSPlan){0};
    }
    i386cpuid = identity;
    CPU_STATSAVE = initial;
    puts("RS EMMS: 12288 complete, declined and partial exits OK");
    return 1;
}

// Two stack reads fit. A third one is beyond the page and might
// never execute. Only failed entry probes can retire the eager plan.
static int cache_frame(uint32_t linear, unsigned physical)
{
    unsigned id = 98400;
    static const uint8_t bytes[] = {
        0x8b,0x45,0xfc, 0x8b,0x55,0, 0x85,0xc9, 0x75,5, // MOV, MOV, TEST, JNZ
        0x8b,0x5d,4, 0xeb,0                            // MOV EBX,[EBP+4], JMP next
    };
    uint8_t *code = mem + physical + 1536;
    memcpy(code, bytes, sizeof bytes);
    RSBlock *h = cache_leaf(linear + 1536, code, 10);
    XCHECK(h && cache_leaf(linear + 1546, code + 10, 5));
    rs_region_build(h);
    XCHECK(h->plan.visits == RS_LINKED && rs_region_cached(h));
    const RSRegion *g = &rs_region_cached(h)->graph;
    XCHECK(g->base == RS_BP && g->minimum == h->plan.minimum);
    uint32_t values[] = {0x13579,0x2468a};
    memcpy(mem + physical + 4088, values, sizeof values);
    unsigned page = linear >> 12;
    RSUserMap *map = calloc(1, sizeof(*map));
    XCHECK(map);
    map->read[page] = (uintptr_t)(mem + physical) - linear;
    for (unsigned i = 0; i < RS_SLOT_RETRY + 3; ++i, ++id) {
        RSChain x = {.ram=map};
        RSFlags flags = {0};
        uint32_t pc = h->tag, prev = 0;
        x.frame.r[RS_BP] = linear + (i == 2 ? 64 : 4092);
        x.frame.r[RS_CX] = 1;
        int budget = i == 1 ? h->plan.minimum - 1 : 100;
        x.frame.budget = budget;
        const RSOp *op = rs_region_run(h, &x, code, &pc, &prev, &flags);
        if (i == 2) {
            XCHECK(op && !h->plan.slot_misses && pc == h->tag + sizeof bytes);
        } else {
            XCHECK(!op && pc == h->tag && !prev && x.frame.budget == budget);
            XCHECK(h->plan.slot_misses == (i < 2 ? 1 : i - 2));
        }
    }
    XCHECK(h->plan.visits == RS_HOT);
    rs_region_build(h);
    XCHECK(h->plan.visits == RS_LINKED && rs_region_cached(h));
    XCHECK(rs_region_cached(h)->graph.base == RS_NONE);
    for (unsigned i = 0; i < 2048; ++i, ++id) {
        RSChain x = {.ram=map};
        RSFlags flags = {0};
        uint32_t pc = h->tag, prev = 0;
        x.frame.r[RS_BP] = linear + 4092;
        x.frame.r[RS_CX] = i & 1;
        x.frame.r[RS_BX] = 0x55;
        x.frame.budget = (i & 4) ? 100 : h->plan.minimum - 1;
        map->read[page] = i & 2 ? (uintptr_t)(mem + physical) - linear : 0;
        const RSOp *op = rs_region_run(h, &x, code, &pc, &prev, &flags);
        if ((i & 6) == 6) {
            XCHECK(op && prev == h->tag + 8 && pc == h->tag + ((i & 1) ? 15 : 10));
            XCHECK(x.frame.r[RS_AX] == values[0] && x.frame.r[RS_DX] == values[1]);
        } else XCHECK(!op && pc == h->tag && !prev && !x.frame.r[RS_AX] && !x.frame.r[RS_DX]);
        XCHECK(x.frame.r[RS_BX] == 0x55 && h->plan.visits == RS_LINKED);
    }
    // Four consecutive loads form one local interval. Split it on the
    // previously observed boundary. A later shift of BP can put either
    // half across a different boundary and must be checked all over.
    static const uint8_t across[] = {
        0x8b,0x45,0xfc, 0x8b,0x55,0, 0x8b,0x5d,4, 0x8b,0x7d,8, 0xeb,0,
        0x8b,0xf2, 0xeb,0
    };
    code += 128;
    memcpy(code, across, sizeof across);
    h = cache_leaf(linear + 1664, code, 14);
    XCHECK(h && cache_leaf(linear + 1678, code + 14, 4));
    h->plan.slot_misses = RS_SLOT_RETRY;
    h->plan.slot_hint = ((RS_BP + 1) << 12) | 4092;
    rs_region_build(h);
    XCHECK(h->plan.visits == RS_LINKED && rs_region_cached(h));
    XCHECK(rs_region_cached(h)->graph.slot_hint == h->plan.slot_hint);
    uint32_t right[] = {0x3344,0x789a,0xacce};
    memcpy(mem + physical + 1920, right, sizeof right);
    map->read[page] = (uintptr_t)(mem + physical) - linear;
    for (unsigned i = 0; i < 2048; ++i, ++id) {
        RSChain x = {.ram=map};
        RSFlags flags = {0};
        uint32_t pc = h->tag, prev = 0;
        x.frame.budget = 80;
        unsigned pos = i % 3;
        x.frame.r[RS_BP] = linear + 4092 + (pos == 1 ? 4 : pos == 2 ? -4 : 0);
        map->read[page+1] = i & 8 ? (uintptr_t)(mem + physical + 1920) - linear - 4096 : 0;
        const RSOp *op = rs_region_run(h, &x, code, &pc, &prev, &flags);
        if (pos == 1) {
            XCHECK(!op && !prev && pc == h->tag && !x.frame.r[RS_AX]);
        } else if (pos == 2 || !(i & 8)) {
            XCHECK(op && prev == h->tag + 3 && pc == h->tag + 6);
            XCHECK(x.frame.r[RS_DX] == values[pos == 0] && !x.frame.r[RS_BX]);
        } else {
            XCHECK(op && prev == h->tag + 16 && pc == h->tag + sizeof across);
            XCHECK(x.frame.r[RS_AX] == values[0] && x.frame.r[RS_DX] == values[1]);
            XCHECK(x.frame.r[RS_BX] == right[0] && x.frame.r[RS_DI] == right[1]);
        }
    }
    free(map);
    puts("RS regions: 4096 cross-page frame, split, timer and revoked read cases OK");
    return 1;
}

// A stale predictor may point anywhere in the decode table. Run every
// index, including 0xffff, and change the real target on alternating
// visits. Failed identity checks must stop before the very first INC.
static int cache_prefetch(uint32_t linear, unsigned physical)
{
    unsigned id = 104000;
    const I386STAT initial = CPU_STATSAVE;
    static const uint8_t bytes[] = {
        0x42, 0x89,0xd0, 0xeb,0,    // INC EDX, MOV EAX,EDX, JMP next
        0x46, 0x89,0xf1, 0xeb,0x1d  // INC ESI, MOV ECX,ESI, JMP out
    };
    uint8_t *p = mem + physical + 2688;
    uint32_t pc = linear + 2688;
    memcpy(p, bytes, sizeof bytes);
    RSBlock *head = cache_leaf(pc, p, 5);
    RSBlock *tail = cache_leaf(pc + 5, p + 5, 5);
    XCHECK(head && tail);
    head->plan.visits = tail->plan.visits = RS_DECLINED;
    for (unsigned i = 0; i <= UINT16_MAX; ++i, ++id) {
        head->next_slot = (uint16_t)i;
        tail->next_slot = (uint16_t)~i;
        CPU_EDX = i;
        CPU_ESI = i + 10;
        CPU_ECX = 0;
        CPU_EIP = pc;
        CPU_BASECLOCK = CPU_REMCLOCK = 100;
        if (i & 1) p[5] ^= 1;
        XCHECK(rs_chain_execute(head, pc, p));
        if (i & 1) p[5] ^= 1;
        XCHECK(CPU_EAX == i + 1 && CPU_EDX == i + 1);
        XCHECK(CPU_EIP == pc + ((i & 1) ? 5 : 10 + 0x1d));
        XCHECK(CPU_PREV_EIP == pc + ((i & 1) ? 3 : 8));
        XCHECK(CPU_ESI == i + ((i & 1) ? 10 : 11));
        XCHECK(CPU_ECX == ((i & 1) ? 0 : i + 11));
#if defined(__aarch64__) && defined(__clang__)
        XCHECK(head->next_slot == (uint16_t)(tail - rs_blocks));
#endif
    }
    head->plan = tail->plan = (RSPlan){0};
    CPU_STATSAVE = initial;
    puts("RS chain: 65536 prefetch indices with a mutable target OK");
    return 1;
}

// Reach the same target from its own page and from another. At the top of
// the address space a five-byte block can end at FFFFFFFFh, but may
// not use a byte from address zero to complete a linked fetch.
// A data hit alone grants nothing. Exercise a missing translation,
// another address in the very same slot, a supervisor mapping,
// INVLPG after the first fetch and a switch to the other CPU.
static int cache_itlb(uint32_t linear, unsigned physical, uint32_t page, unsigned room, RSPath path)
{
    const I386STAT saved = CPU_STATSAVE;
    const unsigned cpu = rs_mp_id;
    const bool user = path == RS_USER;
    const unsigned access = user ? CPU_PAGE_USER_MODE : 0;
    const unsigned fetch = CPU_PAGE_READ_CODE | access;
    unsigned id = 250000, local_links = 0;
    if (!user) {
        CPU_STAT_CPL = CPU_STAT_USER_MODE = 0;
        if (path == RS_SUPER_WP) CPU_CR0 |= CPU_CR0_WP;
        else CPU_CR0 &= ~CPU_CR0_WP;
        CPU_STAT_WP = (CPU_CR0 & CPU_CR0_WP) ? 0x10 : 0;
    }
    rs_mp_tlb_clear();
    XCHECK(rs_path() == path && laddr2paddr(linear, fetch) == physical);
    uint32_t pc = linear + 3072, target = page + (4096 - room);
    uint32_t alias = page ^ 0x400000;
    uint32_t dir = 0x60000 + (page >> 22) * 4, other = 0x60000 + (alias >> 22) * 4;
    uint32_t entry = 0x61000 + ((page >> 12) & 1023) * 4;
    uint32_t prior = memp_read32(dir), collision = memp_read32(other), slot = memp_read32(entry);
    uint8_t *p = mem + physical + 3072;
    uint8_t bytes[] = {0x42,0x89,0xd0,0xe9,0,0,0,0};
    uint8_t step[] = {0x42,0x89,0xd0,0xeb,0};
    uint8_t end[] = {0x46,0x89,0xf1,0xeb,0x1d};
    XCHECK(room >= sizeof end - 1 && room < sizeof end + 0x1d);
    uint32_t rel = target - pc - sizeof bytes;
    memcpy(bytes + 4, &rel, 4);
    memcpy(p, bytes, sizeof bytes);
    RSBlock *a = cache_leaf_profile(pc, p, sizeof bytes, false, path);
    RSBlock *b = cache_leaf_profile(target, end, sizeof end, false, path);
    RSBlock *adjacent = cache_leaf_profile(target - sizeof step, step, sizeof step, false, path);
    XCHECK(a && b && adjacent && a != b && a != adjacent && b != adjacent);
    a->plan.visits = b->plan.visits = adjacent->plan.visits = RS_DECLINED;
    memp_write32(dir, 0x61007);
    memp_write32(other, 0x61007);
    for (unsigned i = 0; i < 32768; ++i, ++id) {
        unsigned kind = i & 7;
        unsigned pa = 0x64000 + ((i >> 3) & 1) * 4096;
        uint8_t *q = mem + pa + 4096 - room;
        // Even if the next physical byte matches, it cannot complete a
        // truncated instruction at the end of the linear address space.
        uint8_t last = q[4];
        memcpy(q - sizeof step, step, sizeof step);
        memcpy(q, end, sizeof end);
        // Vary every ignored byte even on valid linked hits.
        if (room > sizeof end) memset(q + sizeof end, (i >> 3) & 255, room - sizeof end);
        rs_mp_id = (i >> 4) & 1;
        rs_mp_tlb_select();
        tlb_flush_page(page);
        memp_write32(entry, pa | (kind == 1 ? 3 : 7));
        if (kind == 0)
            XCHECK(laddr2paddr(page, CPU_PAGE_READ_DATA | access) == pa);
        else XCHECK(laddr2paddr(page, kind == 1 ? CPU_PAGE_READ_CODE : fetch) == pa);
        if (kind == 2) tlb_flush_page(page);
        if (kind == 3) XCHECK(laddr2paddr(alias, fetch) == pa);
        if (kind == 4) q[0] ^= 1;
        if (kind == 5 && room >= sizeof end) q[4] ^= 1;
        if (kind == 6) {
            rs_mp_id ^= 1;
            rs_mp_tlb_select();
            tlb_flush_page(page);
        }
        // The supervisor-only mapping is valid with either CR0.WP setting.
        bool valid = kind == 7 || (kind == 1 && !user);
        bool mapped = kind == 4 || kind == 5 || valid;
        for (unsigned local = 0; local < (mapped ? 2u : 1u); ++local) {
            local_links += local;
            RSBlock *head = local ? adjacent : a;
            CPU_EDX = i;
            CPU_ESI = i + 10;
            CPU_ECX = 0;
            CPU_EIP = head->tag;
            CPU_BASECLOCK = CPU_REMCLOCK = 100;
            XCHECK(rs_chain_execute(head, head->tag, local ? q - sizeof step : p));
            bool ok = valid && room >= sizeof end;
            XCHECK(CPU_EDX == i + 1 && CPU_EAX == i + 1);
            XCHECK(CPU_ESI == i + 10 + ok && CPU_ECX == (ok ? i + 11 : 0));
            XCHECK(CPU_EIP == target + (ok ? 5 + 0x1d : 0));
            XCHECK(CPU_PREV_EIP == (ok ? target : head->tag) + 3);
        }
        if (room < sizeof end) q[4] = last;
    }
    rs_mp_id = cpu;
    memp_write32(dir, prior);
    memp_write32(other, collision);
    memp_write32(entry, slot);
    CPU_STATSAVE = saved;
    rs_mp_tlb_clear();
    a->plan = b->plan = adjacent->plan = (RSPlan){0};
    XCHECK(laddr2paddr(linear, CPU_PAGE_READ_CODE | CPU_PAGE_USER_MODE) == physical);
    XCHECK(laddr2paddr(linear, CPU_PAGE_WRITE_DATA | CPU_PAGE_USER_MODE) == physical);
    XCHECK(local_links == (user ? 12288u : 16384u));
    printf("RS chain: 32768 ITLB probes and %u same-page links at %08x path %u OK\n",
           local_links, target, (unsigned)path);
    return 1;
}

// A linked FS load must use the current descriptor, the selected CPU's
// data TLB and the same clock charge as a direct entry. A blocked load
// cannot warm either the descriptor or the translation on its own.
static int cache_supervisor_fs(uint32_t linear, unsigned physical, RSPath path, bool issue)
{
    const I386STAT saved = CPU_STATSAVE;
    const unsigned cpu = rs_mp_id;
    unsigned id = 350000;
    const uint8_t code[] = {
        0x42, 0x89,0xd1, 0xeb,0,        // INC EDX, MOV ECX,EDX, JMP next
        0x64,0xa1,0x20,0,0,0,          // MOV EAX,FS:[20h]
        0x89,0xc3, 0xeb,0x1d            // MOV EBX,EAX, JMP out
    };
    const uint32_t pc = linear + 2816, page = linear + 4096;
    uint8_t *p = mem + physical + 2816;
    memcpy(p, code, sizeof code);
    CPU_STAT_CPL = CPU_STAT_USER_MODE = 0;
    if (path == RS_SUPER_WP) CPU_CR0 |= CPU_CR0_WP;
    else CPU_CR0 &= ~CPU_CR0_WP;
    CPU_STAT_WP = (CPU_CR0 & CPU_CR0_WP) ? 0x10 : 0;
    rs_mp_tlb_clear();
    XCHECK(rs_path() == path && laddr2paddr(linear, CPU_PAGE_READ_CODE) == physical);
    RSBlock *a = cache_leaf_profile(pc, p, 5, issue, path);
    RSBlock *b = cache_leaf_profile(pc + 5, p + 5, sizeof code - 5, issue, path);
    XCHECK(a && b && a != b && b->plan.chain_ram == RS_PAGED_FS_R && !rs_region_node(b));
    a->plan.visits = b->plan.visits = RS_DECLINED;
    uint32_t entry = 0x61000 + ((page >> 12) & 1023) * 4;
    const uint32_t slot = memp_read32(entry);
    for (unsigned i = 0; i < 1024; ++i, ++id) {
        const unsigned kind = i & 7;
        rs_mp_id = (i >> 3) & 1;
        rs_mp_tlb_select();
        uint32_t pa = 0x64000 + ((i >> 4) & 1) * 4096;
        uint32_t off = (i >> 5) * 4 + 0x20;
        memp_write32(entry, pa | 1); // supervisor read-only
        memp_write32(pa + off, 0x75310000 + i);
        tlb_flush_page(page);
        XCHECK(laddr2paddr(page, CPU_PAGE_READ_DATA) == pa);
        descriptor_t *fs = &CPU_STAT_SREG(RS_FS);
        *fs = CPU_STAT_SREG(RS_DS);
        fs->flag = CPU_DESC_FLAG_READABLE;
        fs->u.seg.limit = 4095;
        fs->u.seg.segbase = page + off - 0x20;
        switch (kind) {
        case 0: fs->flag = 0; break;
        case 1: fs->u.seg.limit = 4094; break;
        case 2: fs->u.seg.segbase = page + 4094 - 0x20; break;
        case 3: tlb_flush_page(page); break;
        case 4:
            rs_mp_id ^= 1;
            rs_mp_tlb_select();
            tlb_flush_page(page);
            break;
        case 5: fs->p = 0; break;
        case 6: fs->flag |= CPU_DESC_FLAG_WRITABLE; break;
        }
        bool hit = kind >= 6;
        const unsigned flags = fs->flag;
        const uint32_t pte = memp_read32(entry);
        int load_clocks = 0;
        for (unsigned link = 0; link <= 1; ++link) {
            RSBlock *head = link ? a : b;
            CPU_EAX = CPU_EBX = 0x98765432;
            CPU_EDX = i;
            CPU_EIP = head->tag;
            CPU_BASECLOCK = CPU_REMCLOCK = 100;
            XCHECK(rs_chain_execute(head, head->tag, link ? p : p + 5) == (link || hit));
            XCHECK(CPU_EIP == (hit ? pc + sizeof code + 0x1d : pc + 5));
            XCHECK(CPU_EDX == i + link);
            XCHECK(CPU_EAX == (hit ? 0x75310000 + i : 0x98765432));
            XCHECK(CPU_EBX == CPU_EAX && fs->flag == flags && memp_read32(entry) == pte);
            XCHECK((cpu_rs_page(page, CPU_PAGE_READ_DATA) != NULL) == (kind != 3 && kind != 4));
            if (!link) {
                load_clocks = 100 - CPU_REMCLOCK;
                XCHECK(hit ? load_clocks > 0 : !load_clocks);
            } else {
                int head_clocks = a->op[0].cycles + a->op[1].cycles + rs_branch_cost(&a->op[2]);
                XCHECK(100 - CPU_REMCLOCK == head_clocks + load_clocks);
            }
        }
    }
    rs_mp_id = cpu;
    memp_write32(entry, slot);
    CPU_STATSAVE = saved;
    rs_mp_tlb_clear();
    a->plan = b->plan = (RSPlan){0};
    XCHECK(laddr2paddr(linear, CPU_PAGE_READ_CODE | CPU_PAGE_USER_MODE) == physical);
    XCHECK(laddr2paddr(linear, CPU_PAGE_WRITE_DATA | CPU_PAGE_USER_MODE) == physical);
    printf("RS chain: 2048 direct/linked FS checks path %u issue %u OK\n", path, issue);
    return 1;
}

static int cache_sets(uint32_t linear, unsigned physical)
{
    unsigned id = 98000;
    descriptor_t old_cs = CPU_STAT_SREG(RS_CS);
    CPU_STAT_SREG(RS_CS) = CPU_STAT_SREG(RS_DS);
    CPU_STAT_SREG(RS_CS).u.seg.c = 1;
    CPU_STAT_CPL = old_cs.rpl;
    XCHECK(CPU_STAT_CPL == 3 && !CS_BASE);
    XCHECK(laddr2paddr(linear, CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE) == physical);
    rs_clear_regions();
    RSBlock *heads[5];
    static const uint8_t loop[] = {0x42,0x89,0xd0,0xeb,0, 0x46,0x49,0x75,0xf7};
    // Find five distinct origins in the same set on this mapping.
    unsigned n = 0;
    for (unsigned d = 512; d < 4000 && n < 5; d++) {
        uint32_t pc = linear + d;
        if ((pc * 2654435769u) >> 23) continue;
        uint8_t *p = mem + physical + d;
        memcpy(p, loop, sizeof loop);
        heads[n] = cache_leaf(pc, p, 5);
        XCHECK(heads[n] && cache_leaf(pc + 5, p + 5, 4));
        if (++n != 5) rs_region_build(heads[n - 1]);
    }
    XCHECK(n == 5);
    // Every entry is hot. Touch the second one last and the third
    // one first. Creating a fifth entry must evict only the third.
    for (unsigned i = 0; i < 4; i++, id++) {
        RSBlock *h = heads[(i + 2) % 4];
        XCHECK(h->plan.visits == RS_LINKED && rs_region_cached(h));
        const uint8_t *p = mem + physical + (h->tag - linear);
        RSChain x = {0};
        RSFlags flags = {0};
        uint32_t pc = h->tag, prev = 0;
        x.frame.budget = 100;
        x.frame.r[RS_CX] = 3;
        XCHECK(rs_region_run(h, &x, p, &pc, &prev, &flags));
        XCHECK(pc == h->tag + sizeof loop && prev == pc - 2);
        XCHECK(x.frame.r[RS_AX] == 3 && x.frame.r[RS_SI] == 3 && !x.frame.r[RS_CX]);
    }
    rs_region_build(heads[4]);
    for (unsigned i = 0; i < 5; ++i) XCHECK(!!rs_region_cached(heads[i]) == (i != 2));
    for (unsigned i = 0; i < 2; ++i) {
        RSBlock *h = heads[i ? 4 : 2];
        uint8_t *p = mem + physical + (h->tag - linear);
        if (i) p[5] ^= 1;
        RSChain x = {0};
        RSFlags flags = {0};
        uint32_t pc = h->tag, prev = 0;
        x.frame.budget = 100;
        XCHECK(!rs_region_run(h, &x, p, &pc, &prev, &flags));
        XCHECK(!h->plan.visits && pc == h->tag && !prev && x.frame.budget == 100);
        if (i) p[5] ^= 1;
    }
    for (RSPath path = RS_USER; path <= RS_SUPER_WP; ++path) {
        XCHECK(cache_itlb(linear, physical, linear + 4096, 5, path));
        XCHECK(cache_itlb(linear, physical, linear + 4096, 31, path));
        XCHECK(cache_itlb(linear, physical, linear + 4096, 32, path));
        XCHECK(cache_itlb(linear, physical, linear + 4096, 33, path));
        XCHECK(cache_itlb(linear, physical, 0xfffff000, 4, path));
        XCHECK(cache_itlb(linear, physical, 0xfffff000, 5, path));
    }
    for (RSPath path = RS_SUPER; path <= RS_SUPER_WP; ++path) {
        XCHECK(cache_supervisor_fs(linear, physical, path, false));
        XCHECK(cache_supervisor_fs(linear, physical, path, true));
    }
    XCHECK(cache_prefetch(linear, physical));
    XCHECK(cache_mmx(linear, physical));
    XCHECK(cache_emms(linear, physical));
    XCHECK(cache_frame(linear, physical));
    XCHECK(cache_precisions(linear, physical));
    rs_clear_regions();
    CPU_STAT_SREG(RS_CS) = old_cs;
    puts("RS regions: four colliding roots, recency, eviction and mutable bytes OK");
    return 1;
}

// Use the real per-CPU DTLB. A user address must not survive a
// conflicting data slot, a permission downgrade, or a device mapping.
// The code TLB is separate and global retention follows CR4.PGE.
static int user_page_view(void)
{
    enum { id = 32769, R = 0x80402000, C = R + 0x400000, P = 0x62000 };
    enum { read = CPU_PAGE_READ_DATA | CPU_PAGE_USER_MODE,
           write = CPU_PAGE_WRITE_DATA | CPU_PAGE_USER_MODE };
    extern const void * MEMCALL cpu_rs_user_map(void);
    unsigned saved = rs_mp_id;
    __typeof__(i386cpuid) identity = i386cpuid;
    i386cpuid.cpu_family = RS_FAMILY;
    i386cpuid.cpu_model = RS_MODEL;
    i386cpuid.cpu_stepping = RS_STEPPING;
    XCHECK((rs_mp_features() & (CPU_FEATURE_PSE | CPU_FEATURE_PGE)) ==
           (CPU_FEATURE_PSE | CPU_FEATURE_PGE));
    const unsigned u = R >> 12, v = C >> 12;
    rs_mp_id = 0;
    rs_mp_tlb_clear();
    const RSUserMap *a = cpu_rs_user_map();
    XCHECK(a && !a->read[u] && !a->write[u] && !a->read[v] && !a->write[v]);
    memp_write32(0x60000 + (C >> 22) * 4, 0x61007);
    XCHECK(laddr2paddr(R, read) == P);
    XCHECK(a->read[u] + R == (uintptr_t)(mem + P) && !a->write[u]);
    XCHECK(laddr2paddr(R, write) == P && a->write[u] == a->read[u]);
    XCHECK(laddr2paddr(C, CPU_PAGE_READ_CODE | CPU_PAGE_USER_MODE) == P);
    XCHECK(a->read[u] && a->write[u] && !a->read[v] && !a->write[v]);
    XCHECK(laddr2paddr(C, read) == P);
    XCHECK(!a->read[u] && !a->write[u] && a->read[v] && a->write[v]);
    rs_mp_id = 1;
    rs_mp_tlb_select();
    const RSUserMap *b = cpu_rs_user_map();
    XCHECK(b && a != b && !b->read[v] && !b->write[v]);
    memp_write32(0x61008, (P+4096) | 5);
    XCHECK(laddr2paddr(C, read) == P+4096);
    XCHECK(b->read[v] + C == (uintptr_t)(mem + P+4096) && !b->write[v]);
    XCHECK(a->read[v] + C == (uintptr_t)(mem + P) && a->write[v]);
    tlb_flush_page(C);
    XCHECK(!b->read[v] && !b->write[v] && a->read[v] && a->write[v]);
    memp_write32(0x61008, P | 3);
    XCHECK(laddr2paddr(R, CPU_PAGE_READ_DATA) == P && !b->read[u] && !b->write[u]);
    tlb_flush_all();
    memp_write32(0x61008, ND2_BASE | 7);
    XCHECK(laddr2paddr(R, write) == ND2_BASE && !b->read[u] && !b->write[u]);
    tlb_flush_page(R);
    CPU_CR4 |= CPU_CR4_PGE;
    memp_write32(0x61008, P | CPU_PTE_GLOBAL_PAGE | 7);
    XCHECK(laddr2paddr(R, write) == P && b->read[u] && b->write[u]);
    tlb_flush();
    XCHECK(b->read[u] && b->write[u]);
    CPU_CR4 &= ~CPU_CR4_PGE;
    tlb_flush();
    XCHECK(!b->read[u] && !b->write[u] && a->read[v] && a->write[v]);
    // Populate two different 4 KiB slots through one 4 MiB mapping.
    // INVLPG at a third offset must revoke both, on this CPU only.
    CPU_CR4 |= CPU_CR4_PSE;
    memp_write32(0x60000 + (C >> 22) * 4, CPU_PDE_PAGE_SIZE | 7);
    XCHECK(laddr2paddr(C, write) == 0x2000 && b->read[v] && b->write[v]);
    XCHECK(laddr2paddr(C + 4096, read) == 0x3000 && b->read[v+1] && b->write[v+1]);
    tlb_flush_page(C + 8192);
    XCHECK(!b->read[v] && !b->write[v] && !b->read[v+1] && !b->write[v+1]);
    XCHECK(a->read[v] && a->write[v]);
    CPU_CR4 &= ~CPU_CR4_PSE;
    rs_mp_tlb_clear();
    i386cpuid = identity;
    XCHECK(!a->read[v] && !a->write[v]);
    rs_mp_id = saved;
    rs_mp_tlb_select();
    memp_write32(0x60000 + (C >> 22) * 4, 0);
    memp_write32(0x61008, P | 7);
    puts("RS user pages: DTLB collisions, code fetch, SMP, device, D, PGE and PSE OK");
    return 1;
}

// Keep the first two and last two blocks independently linkable. A trap
// before or after the third block's writer must replay neither prefix.
static int cache_integer_exits(uint32_t linear, unsigned physical)
{
    unsigned id = 0, guards = 0, partial = 0, branches = 0, graphs = 0;
    I386STAT initial = CPU_STATSAVE;
    CPU_STAT_SREG(RS_CS) = CPU_STAT_SREG(RS_DS);
    CPU_STAT_SREG(RS_CS).u.seg.c = 1;
    CPU_STAT_CPL = initial.cpu_stat.sreg[RS_CS].rpl;
    XCHECK(CPU_STAT_CPL == 3 && !CS_BASE);
    static const uint8_t writers[][2] = {
        {0x01,0xd8}, {0x39,0xd8}, {0x85,0xd2}, {0x30,0xe0},
        {0x29,0xd8}, {0x08,0xd8}, {0x21,0xd8}, {0xf7,0xd8}
    };
    static const uint8_t consumers[][4] = {
        {2,0x11,0xd3}, {2,0x19,0xd3}, {1,0x43}, {1,0x4b},
        {2,0xd3,0xe3}, {3,0xc1,0xeb,2}, {3,0x0f,0x94,0xc2}, {2,0x89,0xd3},
        {2,0x01,0xd3}, {2,0x39,0xd3}, {2,0x85,0xd3}, {2,0x29,0xd3}
    };
    enum { start = 2176, step = 32 };
    uint8_t *code = mem + physical + start;
    uint32_t tag = linear + start;
    XCHECK(laddr2paddr(tag, CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE) == physical + start);
    laddr2paddr(linear, CPU_PAGE_READ_DATA | CPU_STAT_USER_MODE);
    // Repeat each writer under both the original and RS issue costs.
    for (unsigned q = 0; q < 2 * (sizeof writers / sizeof *writers); ++q) {
        unsigned w = q / 2;
        bool issue = (q & 1) != 0;
        for (unsigned r = 0; r < sizeof consumers / sizeof *consumers; ++r) {
            RSBlock *nodes[4];
            for (unsigned j = 0; j < 4; ++j) {
                uint8_t *p = code + j * step;
                unsigned n = 0;
                if (j == 0) { memcpy(p, writers[w], 2); n = 2; }
                if (j == 1) { p[n++] = 0x89; p[n++] = 0xd5; }
                if (j == 2) {
                    p[n++] = 0x8b; p[n++] = 0x16; // MOV edx,[esi]
                    memcpy(p + n, consumers[r] + 1, consumers[r][0]);
                    n += consumers[r][0];
                    p[n++] = 0x8b; p[n++] = 0x2f; // MOV ebp,[edi]
                }
                if (j == 3) { p[n++] = 0x89; p[n++] = 0xda; }
                p[n] = j == 3 ? 0x72 + (w % 6) : 0xeb;
                p[n+1] = step - n - 2;
                nodes[j] = cache_leaf_profile(tag + j * step, p, n + 2, issue, RS_USER);
                XCHECK(nodes[j] && nodes[j]->plan.count == nodes[j]->count);
                nodes[j]->plan.visits = 0;
            }
            for (unsigned pair = 0; pair < 2; ++pair) {
                RSBlock *head = nodes[2*pair];
                head->plan.visits = nodes[2*pair+1]->plan.visits = RS_HOT;
                rs_region_build(head);
                XCHECK(head->plan.visits == RS_LINKED);
                nodes[2*pair+1]->plan.visits = RS_DECLINED;
                ++graphs;
            }
            for (unsigned i = 0; i < 1024; ++i, ++id) {
                nodes[0]->plan.visits = (i & 1) ? RS_LINKED : RS_DECLINED;
                nodes[2]->plan.visits = (i & 2) ? RS_LINKED : RS_DECLINED;
                RSChain ref = {0};
                RSFrame *s = &ref.frame;
                for (unsigned k = 0; k < 8; ++k) s->r[k] = x87_sample();
                s->r[RS_CX] = (s->r[RS_CX] & ~31u) | (i >> 4 & 31);
                s->r[RS_SI] = linear + ((i & 12) == 4 ? 4093 : 80);
                s->r[RS_DI] = linear + ((i & 12) == 8 ? 4095 : 84);
                uint32_t data[2] = {x87_sample(), x87_sample()};
                memcpy(mem + physical + 80, data, sizeof data);
                if (i & 128) s->r[RS_AX] = s->r[RS_BX] = i & 256 ? 0x80000000u : 0;
                memcpy(CPU_STATSAVE.cpu_regs.reg, s->r, sizeof s->r);
                CPU_EIP = tag;
                CPU_FLAGL = (x87_sample() & 0xd5) | 2;
                CPU_OV = (i & 32) ? 0x80000000u : 0;
                CPU_BASECLOCK = CPU_REMCLOCK = s->budget = nodes[0]->plan.minimum +
                    ((i & 512) ? 127 : (i >> 2) % 64);
                RSEdge state = {.pc = tag, .flags = {CPU_FLAGL, CPU_OV}};
                for (unsigned j = 0; j < 4 && s->budget >= nodes[j]->plan.minimum; ++j) {
                    RSBlock *b = nodes[j];
                    XCHECK(state.pc == b->tag);
                    for (unsigned k = 0; k < b->plan.count; ++k) {
                        const RSOp *o = b->op + k;
                        uint8_t *operand = NULL;
                        if (rs_memory(o)) {
                            unsigned offset = s->r[o->base] - linear;
                            if (offset > 4092) {
                                ++guards;
                                if (k) ++partial;
                                goto compare_integer;
                            }
                            operand = mem + physical + offset;
                        }
                        XCHECK(rs_edge_op(o, &ref, &state, operand));
                        if (o->kind == RS_JCC) ++branches;
                    }
                }
compare_integer:
                XCHECK(rs_chain_execute(nodes[0], tag, code));
                XCHECK(CPU_EIP == state.pc && CPU_PREV_EIP == state.prev);
                XCHECK(CPU_FLAGL == state.flags.low && CPU_OV == state.flags.ov);
                XCHECK(CPU_REMCLOCK == s->budget);
                XCHECK(!memcmp(CPU_STATSAVE.cpu_regs.reg, s->r, sizeof s->r));
            }
            for (unsigned i = 0; i < 4; i++) nodes[i]->plan = (RSPlan){0};
        }
    }
    XCHECK(guards && partial && branches);
    CPU_STATSAVE = initial;
    printf("RS chain flags: %u trials, %u graphs, %u guards, %u partial, %u conditional exits OK\n",
           id, graphs, guards, partial, branches);
    return 1;
}

// The tag snapshot and dirty masks remain relative to the original
// TOP. Test all physical tags on entry and every valid/empty change.
static int x87_tag_check(void)
{
    I386STAT initial = CPU_STATSAVE;
    unsigned accepted = 0, exits = 0;
    RSRegion g = {.fp_stack = true, .fp_precision = 64};
    g.op[1] = (RSOp){.mode = RS_OP32 | RS_AS32, .opcode = 0xd9, .imm = 0xe0};
    RSChain x = {.ram = cpu_rs_user_map()};
    FPU_CTRLWORD = 0x37f;
    FPU_STATUSWORD = 0;
    FPU_STAT.tag[8] = TAG_Zero;
    for (unsigned i = 0; i < 8; ++i) {
        FPU_STAT.reg[i].d = np2a_f80_words(UINT64_C(0x8000000000000000) | i, 0x3fff);
    }
    for (unsigned id = 0; id < 8 * 65536; ++id) {
        unsigned top = id >> 16, live = 0;
        bool valid = true;
        FPU_STAT_TOP = top;
        for (unsigned j = 0; j < 8; ++j) {
            FP_TAG tag = (id >> (2 * j)) & 3;
            FPU_STAT.tag[(top + j) & 7] = tag;
            if (tag == TAG_Valid) live |= 1u << j;
            else if (tag != TAG_Empty) valid = false;
        }
        XCHECK(rs_x87_enter(&x, &g) == valid);
        if (!valid) continue;
        ++accepted;
        XCHECK(x.fp_status == 0x10001u * live);
        for (unsigned j = 0; j < 8; ++j)
            if (live & (1u << j))
                XCHECK(x.extended_fp[j][0] == FPU_STAT.reg[(top + j) & 7].d.signif);
        for (unsigned out = 0; out < 256; ++out) {
            for (unsigned j = 0; j < 8; ++j)
                FPU_STAT.tag[(top + j) & 7] = live & (1u << j) ? TAG_Valid : TAG_Empty;
            unsigned move = (live ^ out) & 7;
            FPU_STAT_TOP = top;
            x.fp_status = (live << 16) | out | (move << 8);
            x.fp_id = 1;
            rs_x87_leave(&x, &g);
            XCHECK(FPU_STAT_TOP == ((top + move) & 7) && FPU_STAT.tag[8] == TAG_Zero);
            for (unsigned j = 0; j < 8; ++j) {
                FP_TAG want = out & (1u << j) ? TAG_Valid : TAG_Empty;
                XCHECK(FPU_STAT.tag[(top + j) & 7] == want);
            }
            ++exits;
        }
    }
    CPU_STATSAVE = initial;
    printf("RS x87 tags: %u admitted inputs, %u physical stack transitions OK\n", accepted, exits);
    return accepted == 8 * 256 && exits == 8 * 65536;
}

static int x87_link_check(void)
{
    enum { id = 32768, trials = 8192, R = 0x80402000, P = 0x62000 };
    const uint8_t bytes[] = {
        0xdd,0x04,0xd6,    // FLD  qword [esi + edx*8]
        0xdc,0x01,         // FADD qword [ecx]
        0xd8,0xc8,         // FMUL st, st
        0xdd,0x1f,         // FSTP qword [edi]
        0xd9,0xe8,         // FLD1
        0xdf,0xe0,         // FNSTSW ax (GPR handoff)
        0xf6,0xc4,0x45,    // TEST ah, C0 | C2 | C3
        0x7a,0x21          // JP taken on even parity
    };
    insttable_1byte[1][0xd9] = SF_ESC1;
    CPU_CR0 &= ~(CPU_CR0_EM | CPU_CR0_TS);
    CPU_CR4 = CPU_STAT_VM86 = CPU_STAT_WP = 0;
    CPU_STAT_CPL = 3;
    CPU_STAT_USER_MODE = CPU_PAGE_USER_MODE;
    CPU_STAT_PM = CPU_STAT_PAGING = CPU_STAT_SS32 = 1;
    CPU_ADRSMASK = CPU_EIPMASK = UINT32_MAX;
    CPU_CR3 = CPU_STAT_PDE_BASE = 0x60000;
    CPU_STATSAVE.cpu_inst_default.op_32 = CPU_STATSAVE.cpu_inst_default.as_32 = 1;
    CPU_INST_AS32 = CPU_INST_OP32 = 1;
    CPU_INST_SEGUSE = CPU_TRAP = CPU_STAT_BP = CPU_STAT_BP_EVENT = 0;
    descriptor_t *d = &CPU_STAT_SREG(RS_DS);
    memset(d, 0, sizeof(*d));
    d->s = d->valid = d->d = d->p = d->u.seg.wr = 1;
    d->u.seg.limit = UINT32_MAX;
    d->flag = CPU_DESC_FLAG_WHOLEADR | CPU_DESC_FLAG_READABLE | CPU_DESC_FLAG_WRITABLE;
    memset(mem + 0x60000, 0, 0x3000);
    memp_write32(0x60000 + (R >> 22) * 4, 0x61007);
    memp_write32(0x61008, P | 7);
    tlb_flush_all();
    XCHECK(user_fs_permissions());
    XCHECK(user_page_view());
    XCHECK(x87_tag_check());
    laddr2paddr(R, CPU_PAGE_READ_DATA | CPU_STAT_USER_MODE);
    laddr2paddr(R, CPU_PAGE_WRITE_DATA | CPU_STAT_USER_MODE);
    RSBlock b = {0};
    rs_decode_block(&b, bytes, sizeof bytes, RS_OP32 | RS_AS32);
    XCHECK(rs_x87_compile(&b) && b.plan.count == 8 && b.plan.size == sizeof bytes && !rs_region_node(&b));
    RSBlock suffix = {0};
    rs_decode_block(&suffix, bytes + 11, sizeof bytes - 11, RS_OP32 | RS_AS32);
    XCHECK(rs_x87_compile(&suffix) && suffix.plan.count == 3);
    extern const void * MEMCALL cpu_rs_user_map(void);
    unsigned coverage[9] = {0}, branches[2] = {0};
    for (unsigned i = 0; i < trials; ++i) {
        RSChain x = {.pc = 0x408020, .code = mem + P + 64, .issue = &b,
                     .ram = (i & 256) ? cpu_rs_user_map() : NULL};
        int start = (i & 128) ? 500 : 1 + (x87_sample() % 50);
        CPU_REMCLOCK = x.frame.budget = start;
        CPU_EAX = x.frame.r[RS_AX] = x87_sample();
        CPU_ESI = x.frame.r[RS_SI] = R;
        CPU_EDX = x.frame.r[RS_DX] = 1;
        CPU_ECX = x.frame.r[RS_CX] = R + ((i & 32) ? 4093 : 16);
        CPU_EDI = x.frame.r[RS_DI] = R + ((i & 64) ? 64 : 24);
        uint64_t data[2] = {x87_operand(), x87_operand()};
        memcpy(mem + P + 8, data, sizeof data);
        memcpy(mem + P + 64, bytes, sizeof bytes);
        memset(mem + P + 24, 0, 8);
        uint8_t before[80], expected[80];
        memcpy(before, mem + P, sizeof before);
        FPU_CTRLWORD = 0x7f | ((i & 15) << 8);
        if (i & 16) FPU_CTRLWORD &= ~1;
        if (i & 256) CPU_CR0 |= CPU_CR0_TS;
        else CPU_CR0 &= ~CPU_CR0_TS;
        FPU_STATUSWORD = x87_sample() & 0x473f;
        FPU_STAT_TOP = x87_sample() & 7;
        rs_x87_select();
        FPU_STAT_S initial = FPU_STAT;
        unsigned status = FPU_STATUSWORD;
        RSFloatRun run = {.next = x.pc};
        unsigned n = rs_x87_series(b.op, b.count, &run, x.code, b.size);
        RSFlags input = {x87_sample() & 0xff, x87_sample() & 1}, want = input;
        if (n == 5 && !run.stop) {
            while (n < b.plan.count && run.clocks < start) {
                const RSOp *o = b.op + n;
                if (n == 5) {
                    uint8_t *stored = NULL;
                    XCHECK(rs_x87(o, run.next, &stored) && !stored);
                } else if (n == 6) {
                    rs_alu(RS_TEST, 1, CPU_AH, 0x45, &want);
                } else {
                    ++branches[rs_take(o, want, 0)];
                }
                run.next += o->len;
                run.clocks += o->cycles;
                ++n;
            }
        }
        uint32_t eax = CPU_EAX;
        CPU_EAX = ~eax;
        FPU_STAT_S after = FPU_STAT;
        unsigned flags = FPU_STATUSWORD;
        memcpy(expected, mem + P, sizeof expected);

        FPU_STAT = initial;
        FPU_STATUSWORD = status;
        CPU_ESI = CPU_EDX = CPU_ECX = CPU_EDI = 0;
        CPU_REMCLOCK = 1;
        memcpy(mem + P, before, sizeof before);
        b.plan.native(&x);
        RSProgress stop = rs_unpack(x.frame.iterations);
        XCHECK(stop.count == n && stop.size == run.next - x.pc && n <= 8);
        XCHECK(CPU_EAX == ~eax && x.frame.r[RS_AX] == eax && stop.writer == (n >= 7 ? 7 : 0));
        RSFlags got = rs_exit_flags(&b, &x.frame, input, stop.writer);
        XCHECK(got.low == want.low && got.ov == want.ov);
        XCHECK(x.frame.budget == start - run.clocks && CPU_REMCLOCK == 1);
        XCHECK(!memcmp(mem + P, expected, sizeof expected));
        XCHECK(flags == FPU_STATUSWORD && FPU_STAT.top == after.top);
        XCHECK(!memcmp(after.tag, FPU_STAT.tag, sizeof after.tag));
        for (unsigned j = 0; j < 9; ++j) XCHECK(!memcmp(FPU_STAT.reg[j].b, after.reg[j].b, 10));
        ++coverage[n];
    }
    XCHECK(coverage[0] && coverage[1] && coverage[4] && coverage[5]);
    XCHECK(coverage[6] && coverage[7] && coverage[8] && branches[0] && branches[1]);
    // Also enter at FNSTSW with no arithmetic prefix and a pending TS fault.
    for (unsigned i = 0; i < 512; ++i) {
        RSChain x = {.pc = 0x40802b, .code = mem + P + 75, .issue = &suffix};
        x.frame.r[RS_AX] = 0xaabb1234;
        x.frame.budget = 128;
        FPU_STAT_TOP = i & 7;
        FPU_STATUSWORD = i << 7;
        if (i & 8) CPU_CR0 |= CPU_CR0_TS;
        else CPU_CR0 &= ~CPU_CR0_TS;
        suffix.plan.native(&x);
        RSProgress stop = rs_unpack(x.frame.iterations);
        XCHECK(stop.count == ((i & 8) ? 0 : 3));
        XCHECK(x.frame.r[RS_AX] == ((i & 8) ? 0xaabb1234u : (0xaabb0000u | FPU_STATUSWORD)));
    }
    // Spill and reload the control word in unaligned guest RAM. WAIT
    // remains a separate retirement. No operation here may update the
    // address or opcode of the last arithmetic instruction.
    static const uint8_t control[] = {0xd9,0x3f,0x9b,0xd9,0x2e,0xd9,0x39,0x9b};
    RSBlock state = {0};
    rs_decode_block(&state, control, sizeof control, RS_OP32 | RS_AS32);
    XCHECK(rs_x87_compile(&state) && state.plan.count == 5 && state.plan.size == sizeof control);
    XCHECK(state.op[1].opcode == 0x9b && state.op[1].len == 1 && state.op[1].cycles == 2);
    unsigned reached[6] = {0};
    for (unsigned i = 0; i < 4096; ++i) {
        RSChain x = {.pc = 0x408020, .code = mem + P + 64, .issue = &state,
                     .ram = (i & 256) ? cpu_rs_user_map() : NULL};
        x.frame.r[RS_SI] = R + ((i & 64) ? 4095 : 1);
        x.frame.r[RS_DI] = R + ((i & 128) ? 65 : 9);
        x.frame.r[RS_CX] = R + 17;
        x.frame.budget = (i & 32) ? 300 : 1 + (int)(x87_sample() % 22);
        FPU_INSTPTR_OFFSET = 0x10203040;
        FPU_DATAPTR_OFFSET = 0x708090a0;
        FPU_LASTINSTOP = 0x345;
        FPU_INSTPTR_SEG = 7;
        FPU_DATAPTR_SEG = 11;
        FPU_CTRLWORD = 0x037f;
        FPU_STAT.round = ROUND_Nearest;
        FPU_STATUSWORD = i & 1;
        rs_x87_select();
        CPU_CR0 &= ~(CPU_CR0_TS | CPU_CR0_EM);
        if (i & 256) CPU_CR0 |= CPU_CR0_TS;
        if (i & 512) CPU_CR0 |= CPU_CR0_EM;
        uint16_t source = (uint16_t)((i & 15) << 8) | 0x807f;
        if (i & 16) source &= ~1u;
        memcpy(mem + P + 1, &source, 2);
        memset(mem + P + 9, 0xac, 16);
        memcpy(mem + P + 64, control, sizeof control);
        int budget = x.frame.budget;
        unsigned bytes = 0, n = 0;
        if (!(i & 768)) while (n < 5 && budget > 0) {
            if (n == 2 && (i & 64)) break;
            bytes += state.op[n].len;
            budget -= state.op[n++].cycles;
            if ((n == 1 && (i & 128)) || (n == 3 && (i & 16))) break;
        }
        state.plan.native(&x);
        RSProgress stop = rs_unpack(x.frame.iterations);
        XCHECK(n == stop.count && stop.size == bytes && !stop.writer && x.frame.budget == budget);
        XCHECK(FPU_INSTPTR_OFFSET == 0x10203040 && FPU_DATAPTR_OFFSET == 0x708090a0 &&
               FPU_INSTPTR_SEG == 7 && FPU_DATAPTR_SEG == 11 && FPU_LASTINSTOP == 0x345);
        XCHECK(FPU_STATUSWORD == (i & 1) && FPU_CTRLWORD == (n >= 3 ? source & 0x7fff : 0x037f));
        XCHECK((unsigned)FPU_STAT.round == ((FPU_CTRLWORD >> 10) & 3));
        if (n) XCHECK(rs_read(mem + P + ((i & 128) ? 65 : 9), 2) == 0x037f);
        XCHECK(rs_read(mem + P + 17, 2) == (n >= 4 ? FPU_CTRLWORD : 0xacacu));
        ++reached[n];
    }
    for (unsigned i = 0; i <= 5; ++i) XCHECK(reached[i]);
    CPU_CR0 &= ~(CPU_CR0_TS | CPU_CR0_EM);
    puts("RS x87: 4096 control word and WAIT sequences, precise aliases, unmasking and faults OK");
    // A MOV into EAX must use the live source, even after an x87
    // memory operand or a failed guard. Only arithmetic updates FIP.
    static const uint8_t mixed[] = {
        0x8b,0x06,       // mov eax,[esi]
        0xd9,0x00,       // fld dword [eax]
        0x8b,0xd0,       // mov edx,eax
        0x89,0x17,       // mov [edi],edx
        0xd9,0x5a,0x04,  // fstp dword [edx+4]
        0x8b,0x42,0x04,  // mov eax,[edx+4]
        0xdf,0xe0        // fnstsw ax
    };
    RSBlock transfers = {0};
    rs_decode_block(&transfers, mixed, sizeof mixed, RS_OP32 | RS_AS32);
    XCHECK(rs_x87_compile(&transfers) && transfers.plan.count == 7);
    for (unsigned i = 0; i < 4096; ++i) {
        RSChain x = {.pc = 0x408020, .code = mem + P + 64, .issue = &transfers,
                     .ram = (i & 256) ? cpu_rs_user_map() : NULL};
        x.frame.r[RS_AX] = 0xdeadbeefu;
        x.frame.r[RS_SI] = R + ((i & 1) ? 4093 : 1);
        x.frame.r[RS_DI] = R + ((i & 2) ? 65 : 24);
        x.frame.budget = (i & 4) ? 300 : (int)(1 + x87_sample() % 34);
        FPU_STAT_TOP = i & 7;
        FPU_CTRLWORD = 0x037f;
        FPU_STAT.round = ROUND_Nearest;
        FPU_STATUSWORD = 0;
        FPU_INSTPTR_OFFSET = FPU_DATAPTR_OFFSET = 0;
        memset(FPU_STAT.tag, 0, sizeof FPU_STAT.tag);
        rs_x87_select();
        uint32_t address = R + 16, value = 0x3f000000 | (x87_sample() & 0x7fffff);
        memcpy(mem + P + 1, &address, 4);
        memcpy(mem + P + 16, &value, 4);
        memset(mem + P + 20, 0xaa, 8);
        memcpy(mem + P + 64, mixed, sizeof mixed);
        unsigned n = 0, bytes = 0;
        int budget = x.frame.budget;
        while (!(i & 1) && n < 7 && budget > 0) {
            bytes += transfers.op[n].len;
            budget -= transfers.op[n++].cycles;
            if (n == 4 && (i & 2)) break;
        }
        transfers.plan.native(&x);
        RSProgress stop = rs_unpack(x.frame.iterations);
        XCHECK(stop.count == n && stop.size == bytes && budget == x.frame.budget);
        XCHECK(x.frame.r[RS_DX] == (n >= 3 ? address : 0));
        XCHECK(x.frame.r[RS_AX] == (!n ? 0xdeadbeefu : n < 6 ? address :
                                   n == 6 ? value : ((value & ~65535u) | FPU_STATUSWORD)));
        XCHECK(rs_read(mem + P + 20, 4) == (n >= 5 ? value : 0xaaaaaaaau));
        if (n >= 4) XCHECK(rs_read(mem + P + ((i & 2) ? 65 : 24), 4) == address);
        XCHECK(FPU_INSTPTR_OFFSET == (n < 2 ? 0u : n < 5 ? x.pc + 2 : x.pc + 8));
        XCHECK(FPU_DATAPTR_OFFSET == (n < 2 ? 0u : n < 5 ? address : address + 4));
    }
    puts("RS x87: 4096 interleaved MOV sequences preserve addresses, stores and partial state");
    // A variable-cost unary operation between a load and a store must
    // still see the current control word. A timer can cut off any suffix.
    for (unsigned id = 0; id < 8192; ++id) {
        uint8_t code[] = {0xdd,0x06, 0xd9,(id & 1) ? 0xfa : 0xfc, 0xdd,0x1f};
        RSBlock b = {0};
        rs_decode_block(&b, code, sizeof code, RS_OP32 | RS_AS32);
        XCHECK(rs_x87_compile(&b) && b.plan.count == 3 && b.plan.size == sizeof code);
        uint64_t a = x87_operand();
        memcpy(mem + P + 8, &a, sizeof a);
        memset(mem + P + 24, 0xab, 8);
        RSChain x = {.pc = 0x408020, .code = code, .issue = &b,
                     .ram = (id & 128) ? cpu_rs_user_map() : NULL};
        x.frame.r[RS_SI] = CPU_ESI = R + 8;
        x.frame.r[RS_DI] = CPU_EDI = R + 24;
        int budget = x.frame.budget = id & 64 ? 256 : 1 + (int)(x87_sample() % 65);
        FPU_STAT_TOP = (id >> 8) & 7;
        FPU_CTRLWORD = 0x7f | (((id >> 1) & 15) << 8);
        FPU_STAT.round = (FP_RND)(FPU_CTRLWORD >> 10);
        FPU_STATUSWORD = x87_sample() & 0x473f;
        CPU_CR0 &= ~(CPU_CR0_TS | CPU_CR0_EM);
        if (id & 32) CPU_CR0 |= CPU_CR0_TS;
        rs_x87_select();
        FPU_STAT_S initial = FPU_STAT;
        __typeof__(FPU_REGS) start_regs = FPU_REGS;
        softfloat_exceptionFlags = 0;
        unsigned n = 0, bytes = 0;
        while (budget > 0 && n < 3) {
            uint8_t *out = NULL;
            if (!rs_x87(b.op + n, x.pc + bytes, &out)) break;
            budget -= b.op[n].cycles;
            bytes += b.op[n++].len;
        }
        FPU_STAT_S expected = FPU_STAT;
        __typeof__(FPU_REGS) expected_regs = FPU_REGS;
        unsigned flags = softfloat_exceptionFlags;
        uint8_t written[8];
        memcpy(written, mem + P + 24, 8);
        memset(mem + P + 24, 0xab, 8);
        FPU_STAT = initial;
        FPU_REGS = start_regs;
        softfloat_exceptionFlags = 0;
        b.plan.native(&x);
        RSProgress stop = rs_unpack(x.frame.iterations);
        XCHECK(n == stop.count && bytes == stop.size && x.frame.budget == budget);
        XCHECK(!memcmp(written, mem + P + 24, 8));
        XCHECK(!memcmp(&expected_regs, &FPU_REGS, sizeof expected_regs));
        XCHECK(flags == softfloat_exceptionFlags && !memcmp(&expected, &FPU_STAT, sizeof expected));
    }
    CPU_CR0 &= ~CPU_CR0_TS;
    puts("RS x87: 8192 linked FSQRT and FRNDINT sequences match individual instructions");
    XCHECK(x87_stack_check(R, P));
    XCHECK(x87_graph_check(R, P));
    XCHECK(x87_mixed_check(R, P));
    XCHECK(x87_predicate_check(R, P));
    XCHECK(cache_sets(R, P));
    XCHECK(cache_integer_exits(R, P));
    printf("RS x87: %d linked prefixes with live GPRs, budgets, TS, page edges and code alias OK\n", trials);
    return 1;
}

__attribute__((visibility("default"))) int rs_x87_loop_check(void)
{
    static const uint8_t groups[] = {0, 1, 4, 5, 6, 7};
    static const uint8_t width[] = {4, 4, 8, 2};
    enum { trials = 32768 };
    for (unsigned id = 0; id < trials; ++id) {
        RSOp ops[RS_MAX_OPS] = {0};
        int stride[RS_MAX_OPS] = {0};
        uint8_t bytes[256], before[256], expected[256], *p[RS_MAX_OPS] = {0};
        for (unsigned j = 0; j < sizeof(bytes); j += 8) {
            uint64_t q = x87_operand();
            memcpy(bytes + j, &q, 8);
        }
        memcpy(before, bytes, sizeof(bytes));
        bool ram = (id >> 4) & 1;
        unsigned runs = 2 + x87_sample() % 15;
        unsigned n = 1 + x87_sample() % 5;
        if (ram) {
            bool reduce = (id >> 5) & 1;
            n += 2;
            for (unsigned j = 0; j < n; ++j) {
                unsigned fmt = x87_sample() % 4;
                unsigned group = j ? groups[x87_sample() % 6] : 0;
                bool output = j + 1 == n;
                ops[j] = (RSOp){
                    .kind = RS_X87, .width = width[fmt], .dst = output ? RS_MEM : RS_NONE,
                    .src = output ? RS_NONE : RS_MEM, .opcode = 0xd8 + 2 * fmt + (!j || output),
                    .imm = (output ? 3 : group) << 3
                };
                p[j] = bytes + (j ? 128 + 16 * j : 64);
                if ((id & 0x180) == 0x180) stride[j] = (int)(x87_sample() % 5) - 2;
                if (output && reduce) {
                    ops[j] = (RSOp){.kind = RS_X87, .opcode = 0xde,
                                    .imm = 0xc1 + (group << 3) + x87_sample() % 7};
                    p[j] = NULL;
                } else if (output) {
                    // Initial, intermediate, partial or disjoint feedback.
                    p[j] = (id & 0x40) ? p[0] : p[1] + (id >> 7) % 12;
                }
            }
        } else {
            unsigned dst = (id & 0x20) ? 0 : x87_sample() % 8;
            for (unsigned j = 0; j < n; ++j) {
                unsigned op = dst ? 0xdc : 0xd8;
                unsigned i = dst ? dst : x87_sample() % 8;
                ops[j] = (RSOp){.kind = RS_X87, .opcode = op,
                                .imm = 0xc0 + (groups[x87_sample() % 6] << 3) + i};
            }
        }
        FPU_CTRLWORD = 0x7f | ((id & 15) << 8);
        FPU_STATUSWORD = x87_sample() & 0x473f;
        FPU_STAT_TOP = x87_sample() & 7;
        for (unsigned j = 0; j < 9; ++j) {
            FPU_STAT.tag[j] = x87_sample() % 4;
            FPU_STAT.reg[j].d = np2a_f80_from_f64(x87_operand());
        }
        FPU_STAT.mmxenable = id & 1;
        rs_x87_select();
        softfloat_exceptionFlags = softfloat_flag_inexact;
        FPU_STAT_S initial = FPU_STAT;
        unsigned status = FPU_STATUSWORD, rounding = softfloat_roundingMode;
        for (unsigned iteration = 0; iteration < runs; ++iteration) {
            for (unsigned j = 0; j < n; ++j) {
                if (p[j]) memory(ops + j, p[j] + stride[j] * (int)iteration);
                else compute(ops + j);
            }
        }
        FPU_STAT_S reference = FPU_STAT;
        unsigned fsw = FPU_STATUSWORD, flags = softfloat_exceptionFlags;
        XCHECK(extF80_roundingPrecision == 80 && softfloat_roundingMode == rounding);
        memcpy(expected, bytes, sizeof(bytes));
        FPU_STAT = initial;
        FPU_STATUSWORD = status;
        softfloat_exceptionFlags = softfloat_flag_inexact;
        memcpy(bytes, before, sizeof(bytes));
        XCHECK(ram ? temporary_loop(ops, n, p, stride, runs) : accumulator_loop(ops, n, runs));
        XCHECK(FPU_STATUSWORD == fsw && softfloat_exceptionFlags == flags);
        XCHECK(extF80_roundingPrecision == 80 && softfloat_roundingMode == rounding);
        XCHECK(FPU_STAT_TOP == reference.top && FPU_STAT.mmxenable == reference.mmxenable);
        for (unsigned j = 0; j < 9; ++j) {
            XCHECK(FPU_STAT.tag[j] == reference.tag[j]);
            XCHECK(!memcmp(FPU_STAT.reg[j].b, reference.reg[j].b, 10));
        }
        XCHECK(!memcmp(bytes, expected, sizeof(bytes)));
    }
    printf("RS x87: %d masked register and RAM loops match individual instructions\n", trials);
    return x87_link_check();
}
