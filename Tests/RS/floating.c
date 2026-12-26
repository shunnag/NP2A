// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Same inputs, two independent arithmetic implementations. Do not turn
// NaNs into host C floating-point values, even for comparisons or output.
#include "floating.h"
#include <i386c/ia32/instructions/fpu/softfloat3/softfloat.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t seed = 0x9801abcd;
static uint32_t draw(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

static uint64_t operand(unsigned i, unsigned w)
{
    if (i >= 24) return w == 4 ? draw() : ((uint64_t)draw() << 32) | draw();
    uint64_t one = w == 4 ? 0x3f800000 : UINT64_C(0x3ff0000000000000);
    uint64_t tiny = w == 4 ? 0x00800000 : UINT64_C(0x0010000000000000);
    uint64_t inf = one * 2 + tiny;
    uint64_t sign = inf + tiny;
    uint64_t bits[] = {0, sign, 1, sign+1, tiny-1, tiny, tiny+1, tiny+sign, one-1, one, one+1,
                       one-tiny, one+tiny, one+sign, inf-1, inf+sign-1, inf, inf+sign,
                       inf+1, inf+sign+2, inf+tiny/2, inf+tiny/2+4, inf+sign+tiny/2+3, sign+one-1};
    return bits[i];
}

#if defined(__x86_64__)
#include "floating-x86.inc"
static unsigned reference(RSFloat *dst, RSFloat *src, unsigned op, unsigned w, bool scalar, uint32_t csr)
{
    uint32_t saved, out;
#define ARITH(mnemonic) __asm__ volatile("stmxcsr %0\nldmxcsr %3\nmovdqu %2, %%xmm0\n" \
                         "movdqu %4, %%xmm1\n" mnemonic " %%xmm1, %%xmm0\n" \
                         "stmxcsr %1\nmovdqu %%xmm0, %2\nldmxcsr %0" \
                     : "=&m"(saved), "=&m"(out), "+m"(*dst) : "m"(csr), "m"(*src) \
                     : "xmm0", "xmm1", "memory")
#define FORM(inst) do { \
        if (w == 4 && scalar) ARITH(inst "ss"); \
        else if (w == 4) ARITH(inst "ps"); \
        else if (scalar) ARITH(inst "sd"); \
        else ARITH(inst "pd"); \
    } while (0)
    switch (op) {
    case RSF_ADD: FORM("add"); break;
    case RSF_SUB: FORM("sub"); break;
    case RSF_MUL: FORM("mul"); break;
    case RSF_DIV: FORM("div"); break;
    case RSF_SQRT: FORM("sqrt"); break;
    case RSF_MIN: FORM("min"); break;
    default: FORM("max"); break;
    }
#undef FORM
#undef ARITH
    return out & 63;
}
#else
#include "trace.h"
#include "chain.h"
#include <sys/mman.h>
#include <unistd.h>
static bool afp;
static unsigned retries;
static RSNative compile(unsigned op, unsigned w, bool scalar, bool alias, bool checked)
{
    unsigned skip = !scalar && w == 4;
    uint8_t code[] = {scalar ? (w == 4 ? 0xf3 : 0xf2) : 0x66,
                      0x0f, op, alias ? 0xc0 : 0xc1, 0xeb, (uint8_t)(skip - 6u)};
    RSBlock b = {0};
    RSCode out;
    rs_decode_block(&b, code + skip, 6 - skip, 3);
    assert(b.count == 2 && rs_lower_target(&b, &out, false, !checked, false));
    assert(b.plan.xmm && b.plan.floating && b.plan.checked == checked);
    assert(b.plan.bank == 16 && b.plan.loop && b.op[0].src == 1u - alias);
    RSNative run = rs_host_publish(out.words, out.bytes);
    assert(run);
    return run;
}

// An aligned load that fails its guard must retain exactly the earlier
// arithmetic, including an old sticky flag from the preceding fragment.
// Test through the linked-fragment ABI, independently of the trace ABI.
static void linked(const RSFloat *input, const RSFloat *src, const RSFloat *expected,
                   unsigned flags, unsigned op, unsigned w, bool scalar, bool alias, uint32_t csr)
{
    static RSNative forms[16][2][2][2];
    RSNative *entry = &forms[op & 15][w == 8][scalar][alias];
    if (!*entry) {
        unsigned skip = !scalar && w == 4;
        uint8_t code[] = {scalar ? (w == 4 ? 0xf3 : 0xf2) : 0x66, 0x0f, op, alias ? 0xc0 : 0xc1,
                          0x43, 0x0f, 0x28, 0x1e, 0x41}; // INC EBX; MOVAPS XMM3,[ESI]; INC ECX
        RSBlock b = {.tag = 0x2000};
        RSCode out;
        rs_decode_block(&b, code + skip, sizeof code - skip, RS_OP32 | RS_AS32);
        assert(b.count == 4 && rs_lower_chain_target(&b, &out, RS_USER, RS_CHAIN_AFP));
        assert(b.plan.bank == 16 && b.plan.floating && b.plan.count == 4);
        *entry = rs_host_publish(out.words, out.bytes);
        assert(*entry);
    }
    RSChain x = {.pc = 0x2000};
    x.frame.guest_fpcr = rs_fp_jit_control(csr, false);
    x.frame.guest_fpsr = 4;
    x.frame.budget = 512;
    x.frame.r[RS_SI] = 0x1003; // no valid mapping, alignment guard comes first
    memcpy(&x.frame.vectors[0], input, 16);
    memcpy(&x.frame.vectors[1], src, 16);
    memcpy(&x.frame.vectors[3], input, 16);
    (*entry)(&x);
    RSProgress p = rs_unpack(x.frame.iterations);
    assert(p.count == 2 && p.writer == 2 && x.frame.r[RS_BX] == 1 && !x.frame.r[RS_CX]);
    assert(rs_fp_status(x.frame.guest_fpsr) == (flags | RSF_OE));
    assert(!memcmp(&x.frame.vectors[0], expected, 16));
    assert(!memcmp(&x.frame.vectors[1], src, 16));
    assert(!memcmp(&x.frame.vectors[3], input, 16));
}

static unsigned reference(RSFloat *dst, RSFloat *src, unsigned op, unsigned w, bool scalar, uint32_t csr)
{
    uint64_t a, b, c, d;
    __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(a), "=r"(b) :: "memory");
    static RSNative forms[2][16][2][2][2];
    bool alias = !memcmp(dst, src, 16);
    RSFloat x = *dst;
    unsigned f = afp ? rs_fp_arm(dst, src, op, w, scalar, csr)
                     : rs_fp_soft(dst, src, op, w, scalar, csr);
    if (afp) linked(&x, src, dst, f, op, w, scalar, alias, csr);
    for (unsigned checked = !afp; checked < 2; ++checked) {
        RSNative *run = &forms[checked][op & 15][w == 8][scalar][alias];
        if (!*run) *run = compile(op, w, scalar, alias, checked);
        RSFrame state = { .budget = 9, .guest_fpcr = rs_fp_jit_control(csr, checked) };
        memcpy(&state.vectors[0], &x, 16);
        memcpy(&state.vectors[1], src, 16);
        (*run)(&state);
        assert(!memcmp(&state.vectors[1], src, 16));
        if (checked && (state.guest_fpsr & RSF_RETRY)) {
            ++retries;
            assert(!state.iterations);
            continue;
        }
        assert(state.taken && state.iterations == 1 && !state.budget);
        if (memcmp(&state.vectors[0], dst, 16) || f != rs_fp_status(state.guest_fpsr)) {
            fprintf(stderr, "JIT mismatch, checked=%u op=%x w=%u scalar=%u csr=%x "
                    "a=%016llx b=%016llx flags=%x FPSR=%x\n", checked, op, w, scalar, csr,
                    (unsigned long long)x.q[0], (unsigned long long)src->q[0], f, state.guest_fpsr);
            abort();
        }
    }
    __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(c), "=r"(d) :: "memory");
    assert(a == c && b == d);
    return f;
}

// Check the actual Arm instructions next to a protected page, including
// an unaligned path and a rejected window. A scalar register move is not
// the reference for MOVSS/MOVSD from memory: the latter zero the top.
static void xmm_memory(void)
{
    long page = sysconf(_SC_PAGESIZE);
    assert(page > 32);
    size_t bytes = (size_t)page * 2;
    uint8_t *mapped = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    assert(mapped != MAP_FAILED && !mprotect(mapped + page, page, PROT_NONE));
    unsigned cases = 0;
    const uint8_t sub[] = {0x12, 0x13, 0x16, 0x17, 0x10, 0x11, 0x51, 0x58, 0x59, 0x5c, 0x5d, 0x5e, 0x5f};
    for (unsigned i = 0; i < sizeof sub; ++i) for (unsigned pd = 0; pd < 2; ++pd) {
        bool half = i < 4, arithmetic = i >= 6, store = !arithmetic && (sub[i] & 1);
        unsigned offset = half && (sub[i] & 4) ? 8 : 0;
        unsigned w = half || pd ? 8 : 4;
        uint8_t body[] = {half ? 0x66 : pd ? 0xf2 : 0xf3, 0x0f, sub[i], 0x3b, 0xeb, 0}; // xmm7, [ebx]
        unsigned skip = half && !pd;
        body[5] = (uint8_t)(skip - sizeof body);
        RSBlock b = {0};
        RSCode out;
        rs_decode_block(&b, body + skip, sizeof body - skip, 3);
        assert(b.count == 2 && b.op[0].width == w && rs_stores(b.op) == store);
        assert(rs_lower_target(&b, &out, false, afp, false));
        assert(b.plan.bank == 16 && b.plan.xmm && !b.plan.promoted && b.plan.nmem == 1);
        RSNative run = rs_host_publish(out.words, out.bytes);
        assert(run);
        for (unsigned pad = 0; pad < 16; ++pad) for (unsigned reject = 0; reject < 2; ++reject) {
            uint8_t *ptr = mapped + page - w - pad, expected[32];
            RSFloat x = {.q = {0x400000003f800000ull, 0x7ff0000000000001ull}};
            RSFloat y = {.q = {pd ? 0x4010000000000000ull : 0x40800000u}};
            RSFrame f = {.budget = 9, .guest_fpcr = rs_fp_jit_control(0x1f80, !afp)};
            f.r[RS_BX] = reject;
            f.window[0] = rs_window((uintptr_t)ptr, 0, 0);
            memset(mapped + page - sizeof expected, 0x9d, sizeof expected);
            memcpy(ptr, y.byte, w);
            memcpy(expected, mapped + page - sizeof expected, sizeof expected);
            memcpy(&f.vectors[7], &x, 16);
            unsigned flags = 0;
            if (!reject) {
                if (arithmetic) flags = rs_fp_soft(&x, &y, sub[i], w, true, 0x1f80);
                else if (store) memcpy(expected + sizeof expected - w - pad, x.byte + offset, w);
                else {
                    if (!half) memset(&x, 0, 16);
                    memcpy(x.byte + offset, y.byte, w);
                }
            }
            run(&f);
            assert(f.iterations == 1 - reject && f.budget == (int)(9 * reject));
            assert(!memcmp(expected, mapped + page - sizeof expected, sizeof expected));
            assert(!memcmp(&f.vectors[7], &x, 16) && rs_fp_status(f.guest_fpsr) == flags);
            ++cases;
        }
    }
    assert(!munmap(mapped, bytes));
    printf("%u short XMM memory comparisons OK\n", cases);
}

static void retry_memory(void)
{
    // The first four iterations produce normal values. The fifth
    // underflows exactly. Even the earlier stores must be discarded.
    uint8_t bytes[] = {0x0f,0x10,0x03, 0x0f,0x59,0xc1, 0x0f,0x11,0x03, 0x49,0x75,0};
    bytes[sizeof(bytes)-1] = (uint8_t)(0u-sizeof(bytes));
    RSBlock b = {0};
    RSCode out;
    rs_decode_block(&b, bytes, sizeof(bytes), 3);
    assert(rs_lower(&b, &out) && b.plan.checked && b.plan.promoted && b.plan.nmem == 2);
    RSNative run = rs_host_publish(out.words, out.bytes);
    assert(run);
    for (unsigned i = 1; i <= 9; ++i) {
        RSFloat mem = {.d={0x02800000}}, mult = {.d={0x3f000000}};
        RSFrame frame = {.budget = 512, .guest_fpcr = rs_fp_jit_control(0x1f80, true)};
        frame.r[RS_CX] = i;
        frame.window[0] = frame.window[1] = rs_window((uintptr_t)&mem, 0, 0);
        memcpy(&frame.vectors[1], &mult, 16);
        run(&frame);
        if (i < 5) {
            assert(frame.iterations == i && !frame.guest_fpsr);
            assert(mem.d[0] == 0x02800000u - i*0x800000u);
        } else {
            assert(!frame.iterations && (frame.guest_fpsr & RSF_RETRY));
            assert(mem.d[0] == 0x02800000u);
        }
        assert(!(mem.d[1] | mem.d[2] | mem.d[3]));
    }
    // A varying cursor would store to RAM before knowing the outcome.
    // A shorter generated prefix is OK, a direct store is not.
    uint8_t moving[] = {0x0f,0x59,0xc1,0x0f,0x11,0x03,0x83,0xc3,0x10,0x49,0x75,0xf4};
    rs_decode_block(&b, moving, sizeof(moving), 3);
    assert(!rs_lower(&b, &out) || b.plan.count < 2);
}
#endif

#include "floating-horizontal.inc"

static void range_faults(void)
{
    // With the range exception unmasked, PE reflects rounding of the
    // significand, independent of exponent clamping (Intel SDM 11.5).
    for (unsigned w = 4; w <= 8; w += 4) {
        uint64_t one = w == 4 ? 0x3f800000u : UINT64_C(0x3ff0000000000000);
        uint64_t tiny = w == 4 ? 0x00800000u : UINT64_C(0x0010000000000000);
        uint64_t high = one * 2, two = one + tiny;
        RSFloat x = {.q={high}}, y = {.q={two}};
        assert(rs_fp_soft(&x, &y, RSF_MUL, w, true, 0x1b80) == RSF_OE);
        x.q[0] = high+1;
        y.q[0] = two+1;
        assert(rs_fp_soft(&x, &y, RSF_MUL, w, true, 0x1b80) == (RSF_OE | RSF_PE));
        x.q[0] = y.q[0] = high;
        assert(rs_fp_soft(&x, &y, RSF_ADD, w, true, 0x1b80) == RSF_OE);
        x.q[0] = y.q[0] = tiny;
        assert(rs_fp_soft(&x, &y, RSF_MUL, w, true, 0x1780) == RSF_UE);
        x.q[0] = 1;
        y.q[0] = two;
        assert(rs_fp_soft(&x, &y, RSF_DIV, w, true, 0x1780) == (RSF_DE | RSF_UE));
        x.q[0] = 1;
        y.q[0] = two + tiny/2;
        assert(rs_fp_soft(&x, &y, RSF_DIV, w, true, 0x1780) == (RSF_DE | RSF_UE | RSF_PE));
    }
}

static void known(void)
{
    RSFloat x = {.d = {0x3f800000,0x3f800000,0x00000001,0x7fc00000}};
    RSFloat y = {.d = {0,0x40400000,0x00800000,0x7f800001}};
    RSFloat z = x;
    assert(rs_fp_soft(&z, &y, RSF_DIV, 4, false, 0x1d80) == 7);
    z = x;
    assert(rs_fp_soft(&z, &y, RSF_DIV, 4, false, 0x1f80) == 0x27);
    assert(z.d[0] == 0x7f800000 && z.d[1] == 0x3eaaaaab && z.d[3] == x.d[3]);
    x.d[0] = 0x00800000;
    y.d[0] = 0x3f000000;
    z = x;
    assert(rs_fp_soft(&z, &y, RSF_MUL, 4, true, 0x1780) == RSF_UE);
    z = x;
    assert(rs_fp_soft(&z, &y, RSF_MUL, 4, true, 0x1f80) == 0 && z.d[0] == 0x00400000);
    assert(rs_fp_soft(&x, &y, RSF_MUL, 4, true, 0x9f80) == 0x30 && !x.d[0]);
}

static void comparison_status(void)
{
    for (unsigned w = 4; w <= 8; w += 4)
    for (unsigned reverse = 0; reverse < 2; ++reverse)
    for (unsigned p = 0; p < 10; ++p)
    for (unsigned i = 0; i < 3; ++i) {
        RSFloat a = {0}, b = {0};
        uint64_t x = operand(i == 0 ? 20 : i == 1 ? 18 : 9, w);
        a.q[0] = reverse ? x : 1;
        b.q[0] = reverse ? 1 : x;
        unsigned expected = i == 2 ? RSF_DE :
            i == 1 || p == 1 || p == 2 || p == 5 || p == 6 || p == 9 ? RSF_IE : 0;
        assert(rs_fp_compare(&a, &b, w, true, p, RSF_MASKS) == expected);
        if (i < 2 && p >= 8) assert(a.d[0] == 0x45);
    }
    RSFloat a = {.d = {0x7fc00000, 1}}, b = {.d = {1, 0x3f800000}};
    assert(rs_fp_compare(&a, &b, 4, false, 3, RSF_MASKS) == RSF_DE);
    assert(a.d[0] == UINT32_MAX && a.d[1] == 0);
}

#if defined(__APPLE__) && defined(__aarch64__)
static void linked_conversions(void)
{
    static const uint32_t edge[] = {
        0x4effffff,0x4f000000,0x4f000001,0xceffffff,0xcf000000,0xcf000001,
        0x7fffffff,0x80000000,0x01000001,0xfeffffff,0x3fc00000,0xbfc00000
    };
    unsigned saved = seed, runs = 0, exits = 0;
    RSUserPage pages[3] = {0};
    _Alignas(16) uint8_t data[4096];
    rs_user_grant(pages, 0x1000 | rs_user_bits(), data);
    for (unsigned form = 0; form < 3; ++form)
    for (unsigned src = 0; src < 3; ++src) {
        uint8_t code[] = {form == 1 ? 0x66 : 0xf3,0x0f,0x5b,src == 2 ? 0x06 : 0xc0 + src,0x43,0x41};
        RSBlock b = {.tag = 0x2000};
        RSCode out;
        rs_decode_block(&b, code + !form, sizeof code - !form, RS_OP32 | RS_AS32);
        assert(b.count == 3 && !rs_lower_chain_target(&b, &out, RS_USER, RS_CHAIN_XMM));
        assert(!rs_lower_chain_target(&b, &out, RS_SUPER, RS_CHAIN_AFP));
        assert(rs_lower_chain_target(&b, &out, RS_USER, RS_CHAIN_AFP));
        assert(b.plan.bank == 16 && b.plan.floating && b.plan.count == 3);
        RSNative fn = rs_host_publish(out.words, out.bytes);
        assert(fn);
        RSConversion cvt = {form ? RSF_F32 : RSF_I32, form ? RSF_I32 : RSF_F32,
                            4, form == 2 ? 3 : RSF_CURRENT};
        for (unsigned mode = 0; mode < 16; ++mode)
        for (unsigned t = 0; t < 2048; ++t) {
            RSFloat v, a = {0}, expected;
            for (unsigned j = 0; j < 4; ++j)
                v.d[j] = t < 12 ? edge[(t + j) % 12] : (uint32_t)operand(t - 12 + j, 4);
            if (!src) a = v;
            bool miss = src == 2 && (t & 32);
            uint32_t csr = RSF_MASKS | ((mode & 3) << 13) |
                           (mode & 4 ? RSF_DAZ : 0) | (mode & 8 ? RSF_FTZ : 0);
            RSChain x = {.pc = b.tag, .ram = pages};
            x.frame.budget = 512;
            x.frame.guest_fpsr = 4;
            x.frame.guest_fpcr = rs_fp_control(csr);
            x.frame.r[RS_SI] = !miss ? 0x1ff0 : (t & 64 ? 0x1001 : 0x2000);
            memcpy(data + 4080, &v, 16);
            memcpy(&x.frame.vectors[0], &a, 16);
            memcpy(&x.frame.vectors[1], &v, 16);
            expected = a;
            unsigned flags = miss ? 0 : rs_fp_convert(&expected, &v, cvt, csr);
            fn(&x);
            assert(rs_unpack(x.frame.iterations).count == (miss ? 0 : 3));
            assert(!memcmp(&x.frame.vectors[1], &v, 16));
            assert(!memcmp(&x.frame.vectors[0], &expected, 16));
            assert(rs_fp_status(x.frame.guest_fpsr) == (flags | RSF_OE));
            exits += miss;
            ++runs;
        }
    }
    seed = saved;
    printf("SSE packed conversions: %u AFP checks including %u guarded exits\n", runs, exits);
}

static void linked_masks(void)
{
    unsigned saved = seed, runs = 0;
    for (unsigned w = 4; w <= 8; w += 4)
    for (unsigned scalar = 0; scalar < 2; ++scalar)
    for (unsigned pred = 0; pred < 8; ++pred)
    for (unsigned alias = 0; alias < 2; ++alias) {
        unsigned skip = !scalar && w == 4;
        uint8_t code[] = {scalar ? (w == 4 ? 0xf3 : 0xf2) : 0x66,
            0x0f,0xc2,alias ? 0xc0 : 0xc1,0xf8 | pred,0x43,0x41};
        RSBlock b = {.tag = 0x2000};
        RSCode out;
        rs_decode_block(&b, code + skip, sizeof code - skip, RS_OP32 | RS_AS32);
        assert(b.count == 3 && !rs_lower_chain_target(&b, &out, RS_USER, RS_CHAIN_XMM));
        assert(rs_lower_chain_target(&b, &out, RS_USER, RS_CHAIN_AFP));
        assert(b.plan.bank == 16 && b.plan.floating && b.plan.count == 3);
        RSNative fn = rs_host_publish(out.words, out.bytes);
        assert(fn);
        for (unsigned mode = 0; mode < 4; ++mode)
        for (unsigned t = 0; t < 1536; ++t) {
            RSFloat a, src;
            for (unsigned lane = 0; lane < 16/w; ++lane) {
                unsigned i = t < 576 ? (t / 24 + lane) % 24 : 24;
                unsigned j = t < 576 ? (t % 24 + lane) % 24 : 24;
                if (w == 4) {
                    a.d[lane] = (uint32_t)operand(i, w);
                    src.d[lane] = (uint32_t)operand(j, w);
                } else {
                    a.q[lane] = operand(i, w);
                    src.q[lane] = operand(j, w);
                }
            }
            unsigned csr = RSF_MASKS | (mode & 1 ? RSF_DAZ : 0) | (mode & 2 ? RSF_FTZ : 0);
            RSFloat expected = a;
            unsigned flags = rs_fp_compare(&expected, alias ? &a : &src, w, scalar, pred, csr);
            RSChain x = {.pc = 0x2000};
            x.frame.budget = 512;
            x.frame.guest_fpsr = 4;
            x.frame.guest_fpcr = rs_fp_control(csr);
            memcpy(&x.frame.vectors[0], &a, 16);
            memcpy(&x.frame.vectors[1], &src, 16);
            fn(&x);
            assert(!memcmp(&x.frame.vectors[1], &src, 16));
            if (memcmp(&x.frame.vectors[0], &expected, 16) ||
                rs_fp_status(x.frame.guest_fpsr) != (flags | RSF_OE)) {
                fprintf(stderr, "compare width %u scalar %u test %u alias %u mode %u pass %u flags %x vs %x\n",
                        w, scalar, pred, alias, mode, t, rs_fp_status(x.frame.guest_fpsr), flags | RSF_OE);
                abort();
            }
            ++runs;
        }
    }
    seed = saved;
    printf("SSE compare masks: %u results and exception states matched\n", runs);
}

static void linked_recip(RSFloat dst, RSFloat src, RSFloat expected, bool root, bool scalar, bool alias)
{
    static RSNative leaf[2][2][2];
    RSNative *fn = &leaf[root][scalar][alias];
    if (!*fn) {
        const uint8_t program[] = {0xf3,0x0f,root ? 0x52 : 0x53,alias ? 0xc0 : 0xc1,0x43,0x41};
        RSBlock b = {.tag = 0x2000};
        RSCode out;
        rs_decode_block(&b, program + !scalar, sizeof program - !scalar, RS_OP32 | RS_AS32);
        assert(b.count == 3 && rs_lower_chain_target(&b, &out, RS_USER, RS_CHAIN_XMM));
        assert(b.plan.bank == 16 && !b.plan.floating && b.plan.count == 3);
        *fn = rs_host_publish(out.words, out.bytes);
        assert(*fn);
    }
    RSChain x = {.pc = 0x2000};
    x.frame.budget = 512;
    x.frame.guest_fpsr = 0x81;
    memcpy(&x.frame.vectors[0], &dst, 16);
    memcpy(&x.frame.vectors[1], &src, 16);
    (*fn)(&x);
    assert(rs_unpack(x.frame.iterations).count == 3);
    assert(x.frame.guest_fpsr == 0x81 && x.frame.r[RS_BX] == 1 && x.frame.r[RS_CX] == 1);
    assert(!memcmp(&x.frame.vectors[1], &src, 16));
    assert(!memcmp(&x.frame.vectors[0], &expected, 16));
}

static void reciprocals(void)
{
    static const uint32_t edge[][3] = {
        {0, 0x7f800000, 0x7f800000}, {0x80000000, 0xff800000, 0xff800000},
        {1, 0x7f800000, 0x7f800000}, {0x807fffff, 0xff800000, 0xff800000},
        {0x00800000, 0x7e800000, 0x5f000000}, {0x7e800000, 0x00800000, 0x20000000},
        {0x7e800001, 0, 0x1fffffff}, {0x7f800000, 0, 0},
        {0xff800000, 0x80000000, 0xffc00000}, {0xbf800000, 0xbf800000, 0xffc00000},
        {0x40800000, 0x3e800000, 0x3f000000}, {0xff800123, 0xffc00123, 0xffc00123},
        {0x7fc00011, 0x7fc00011, 0x7fc00011}, {0x7f800001, 0x7fc00001, 0x7fc00001}
    };
    unsigned saved = seed;
    for (unsigned k = 0; k < 131072; ++k) {
        RSFloat src;
        for (unsigned j = 0; j < 4; ++j)
            src.d[j] = k < sizeof edge / sizeof *edge ? edge[k][0] : draw();
        for (unsigned kind = 0; kind < 4; ++kind) {
            bool root = kind & 1, scalar = kind & 2;
            RSFloat a = src, b = src;
            if (scalar && (k & 1)) a.d[3] = b.d[3] = ~src.d[3];
            const RSFloat *input = (scalar && (k & 1)) ? &src : &a;
            uint_fast8_t rc = softfloat_roundingMode, flags = softfloat_exceptionFlags;
            rs_recip_soft(&a, input, root, scalar);
            assert(rc == softfloat_roundingMode && flags == softfloat_exceptionFlags);
            uint64_t before, old, after, current;
            __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(before), "=r"(old) :: "memory");
            linked_recip(b, src, a, root, scalar, input == &a);
            rs_recip_arm(&b, input == &a ? &b : &src, root, scalar);
            __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr" : "=r"(after), "=r"(current) :: "memory");
            assert(before == after && current == old);
            if (k < sizeof edge / sizeof *edge) assert(a.d[0] == edge[k][1 + root]);
            for (unsigned j = 0; j < 4; ++j) {
                if (scalar && j) assert(a.d[j] == (j == 3 && (k & 1) ? ~src.d[j] : src.d[j]));
                if (a.d[j] != b.d[j]) {
                    fprintf(stderr, "estimate %u source %x soft %x native %x\n",
                            kind, src.d[j], a.d[j], b.d[j]);
                    abort();
                }
            }
        }
    }
    // A reciprocal is invariant under powers of two. Exercise both
    // exponent parities and all 23 mantissa bits, including each carry
    // and exact halfway comparison in the integer estimate.
    if (getenv("RS_TEST_ALL_RECIP")) {
        for (unsigned u = 0x3f800000; u < 0x40800000; u += 4) {
            RSFloat src = {.d = {u, u + 1, u + 2, u + 3}}, a, b;
            for (unsigned root = 0; root < 2; ++root) {
                rs_recip_soft(&a, &src, root, false);
                linked_recip(src, src, a, root, false, false);
                rs_recip_arm(&b, &src, root, false);
                // Match the low lane of every packed result using a
                // scalar instruction. Alternate in-place and distinct
                // registers, including exceptional ignored inputs.
                for (unsigned j = 0; j < 4; ++j) {
                    RSFloat x = {.d = {u+j, 0xff800123u, 1, 0x80000000u}};
                    RSFloat d = x;
                    if (j & 1) {
                        d.d[0] ^= UINT32_MAX;
                        d.d[2] = 0x7f800000u;
                    }
                    RSFloat expected = d;
                    expected.d[0] = a.d[j];
                    linked_recip(d, x, expected, root, true, !(j & 1));
                    if (a.d[j] != b.d[j]) {
                        fprintf(stderr, "mantissa %x root %u soft %x native %x\n",
                                u + j, root, a.d[j], b.d[j]);
                        abort();
                    }
                }
            }
        }
        puts("RCP and RSQRT: all mantissas, both exponent parities, packed and scalar OK");
    }
    seed = saved;
}

static void packed_conversions(void)
{
    static const RSConversion ops[] = {
        {RSF_I32, RSF_F32, 4, RSF_CURRENT},
        {RSF_F32, RSF_I32, 4, RSF_CURRENT},
        {RSF_F32, RSF_I32, 4, 3}
    };
    static const uint32_t boundary[] = {
        0, 0x80000000, 1, 0x80000001, 0x7fffff, 0x807fffff, 0x800000, 0x80800000,
        0x3effffff, 0x3f000000, 0x3f000001, 0x3fc00000, 0xbfc00000, 0x01000001,
        0x4effffff, 0x4f000000, 0x4f000001, 0xceffffff, 0xcf000000, 0xcf000001,
        0x7f800000, 0xff800000, 0x7fc00001, 0x7f800001, 0xffffffff, 0x7fffffff
    };
    unsigned saved = seed;
    for (unsigned mode = 0; mode < 16; ++mode) {
        unsigned csr = RSF_MASKS | ((mode & 7) << 13) | ((mode & 8) << 3);
        for (unsigned k = 0; k < 32768; ++k) {
            RSFloat input;
            for (unsigned j = 0; j < 4; ++j) {
                unsigned i = k + j;
                input.d[j] = i < sizeof boundary / sizeof *boundary ? boundary[i] : draw();
                if (k >= 16384) input.d[j] = (draw() & 0x807fffff) | ((120 + draw() % 38) << 23);
            }
            for (unsigned n = 0; n < 3; ++n) {
                RSFloat actual = input, expected = input;
                unsigned flags = rs_fp_convert(&expected, &input, ops[n], csr);
                uint64_t before, old, after, current;
                __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr"
                                 : "=r"(before), "=r"(old) :: "memory");
                unsigned got = rs_fp_packed32(&actual, k & 1 ? &input : &actual, ops[n], csr);
                __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr"
                                 : "=r"(after), "=r"(current) :: "memory");
                assert(before == after && current == old);
                if (got != flags || memcmp(&actual, &expected, sizeof actual)) {
                    fprintf(stderr, "convert %u csr=%x flags %x/%x sample %u in=%x,%x,%x,%x\n",
                            n, csr, got, flags, k, input.d[0], input.d[1], input.d[2], input.d[3]);
                    abort();
                }
            }
        }
    }
    seed = saved;
}

static void arithmetic_runs(void)
{
    static const unsigned ops[] = {RSF_MUL, RSF_ADD, RSF_SUB, 0, RSF_MIN, RSF_MAX};
    unsigned saved = seed;
    for (unsigned mode = 0; mode < 16; ++mode) {
        unsigned csr = RSF_MASKS | ((mode & 7) << 13) | ((mode & 8) << 3);
        for (unsigned k = 0; k < 2048; ++k) {
            RSFloat machine[8], expected[8];
            RSFStep work[24];
            for (unsigned r = 0; r < 8; ++r)
                for (unsigned j = 0; j < 4; ++j)
                    machine[r].d[j] = (uint32_t)operand(k < 512 ? draw() % 24 : 24, 4);
            memcpy(expected, machine, sizeof machine);
            unsigned n = k % 25, flags = 0;
            for (unsigned i = 0; i < n; ++i) {
                unsigned d = draw() % 8, s = i % 3 ? draw() % 8 : d;
                unsigned tag = draw() % (sizeof ops / sizeof *ops);
                work[i] = (RSFStep){&machine[d], &machine[s], tag};
                if (tag == RSF_STEP_MOVE) expected[d] = expected[s];
                else flags |= rs_fp_soft(&expected[d], &expected[s], ops[tag], 4, false, csr);
            }
            uint64_t before, old, after, current;
            __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr"
                             : "=r"(before), "=r"(old) :: "memory");
            unsigned got = rs_fp_arm_series(work, n, csr);
            __asm__ volatile("mrs %0, fpcr\nmrs %1, fpsr"
                             : "=r"(after), "=r"(current) :: "memory");
            assert(before == after && current == old);
            assert(got == flags && !memcmp(machine, expected, sizeof machine));
        }
    }
    seed = saved;
}
#endif

int main(int argc, char **argv)
{
    const unsigned ops[] = {RSF_ADD, RSF_SUB, RSF_MUL, RSF_DIV, RSF_SQRT, RSF_MIN, RSF_MAX};
    unsigned extra = argc > 1 ? (unsigned)strtoul(argv[1], NULL, 10) : 4096;
    assert(extra <= 1000000);
    softfloat_exceptionFlags = 0x11;
    softfloat_roundingMode = softfloat_round_max;
    known();
    range_faults();
    comparison_status();
#if !defined(__x86_64__)
    afp = rs_fp_available();
    if (!afp && getenv("REQUIRE_AFP")) { fputs("FEAT_AFP unavailable\n", stderr); return 1; }
#if defined(__APPLE__) && defined(__aarch64__)
    if (afp) arithmetic_runs();
    if (afp) linked_masks();
    if (afp) linked_conversions();
    reciprocals();
    packed_conversions();
#endif
    xmm_memory();
    retry_memory();
#endif
    unsigned count = 0, errors = 0;
    for (unsigned i = 0; i < sizeof(ops)/sizeof(ops[0]); ++i)
    for (unsigned width = 4; width <= 8; width += 4)
    for (unsigned scalar = 0; scalar < 2; ++scalar)
    for (unsigned mode = 0; mode < 16; ++mode)
    for (unsigned k = 0; k < 24*24 + extra; ++k) {
        RSFloat a, b;
        for (unsigned j = 0; j < 16/width; j++) {
            unsigned p = k < 24*24 ? (k/24+j)%24 : 24;
            unsigned q = k < 24*24 ? (k%24+j)%24 : 24;
            if (width == 4) {
                a.d[j] = (uint32_t)operand(p, width);
                b.d[j] = (uint32_t)operand(q, width);
            } else {
                a.q[j] = operand(p, width);
                b.q[j] = operand(q, width);
            }
        }
        unsigned csr = 0x1f80 | ((mode & 7) << 13) | ((mode & 8) << 3);
        RSFloat x = a, y = a;
        unsigned f = rs_fp_soft(&x, &b, ops[i], width, scalar, csr);
        unsigned g = reference(&y, &b, ops[i], width, scalar, csr);
        ++count;
        if (f != g || memcmp(&x, &y, 16)) {
            if (++errors <= 8)
                fprintf(stderr, "%02x %u %s csr=%04x test=%u %016llx,%016llx "
                        "soft=%016llx:%02x reference=%016llx:%02x\n", ops[i], width,
                        scalar ? "scalar" : "packed", csr, k, (unsigned long long)a.q[0],
                        (unsigned long long)b.q[0], (unsigned long long)x.q[0], f,
                        (unsigned long long)y.q[0], g);
        }
    }
    assert(softfloat_exceptionFlags == 0x11 && softfloat_roundingMode == softfloat_round_max);
    printf("%u SSE numerical and status comparisons, %u differences\n", count, errors);
#if !defined(__x86_64__)
    assert(retries && retries < count);
    printf("AFP=%u, base Arm JIT accepted %u, clean retries %u\n", afp, count - retries, retries);
#else
    if (more(extra)) return 1;
#endif
    if (horizontal(extra)) return 1;
    assert(softfloat_exceptionFlags == 0x11 && softfloat_roundingMode == softfloat_round_max);
    return errors != 0;
}
