// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// A wider-than-guest mathematical oracle. 128 bits are enough even for
// INT64_MIN / -1 and a full unsigned doubleword by doubleword product.
#define _DARWIN_C_SOURCE
#include "arith386.h"
#include <assert.h>
#include <stdio.h>

static uint32_t seed = 0x9821fed5;
static uint32_t random_word(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    return seed ^= seed << 5;
}

static __int128 operand(uint64_t value, unsigned bits, bool sign)
{
    __int128 scale = (__int128)1 << bits;
    return sign && value >= scale / 2 ? (__int128)value - scale : value;
}

static bool fits(__int128 v, unsigned bits, bool sign)
{
    __int128 limit = (__int128)1 << (bits - sign);
    return v >= (sign ? -limit : 0) && v < limit;
}

static void product(unsigned w, uint32_t a, uint32_t b, bool sign)
{
    unsigned bits = w * 8;
    __int128 expected = operand(a, bits, sign) * operand(b, bits, sign);
    RSFlags flags = {0xff, 983};
    uint64_t got = rs_product(w, sign, a, b, &flags);
    assert(got == (uint64_t)expected);
    bool overflow = !fits(expected, bits, sign);
    assert(!!flags.ov == overflow && flags.low == (0xd4 | (unsigned)overflow));

    // Derive the early-out position one bit at a time. Compute a
    // signed partial product directly, without reusing the high half.
    __int128 x = operand(a, bits, sign), y = operand(b, bits, sign);
    __int128 mag = x < 0 ? -x : x;
    unsigned d = 2;
    if (x < 0) {
        d = 3;
        while (!(mag & 1) && d < bits - 1) { mag /= 2; ++d; }
        mag = -x;
    }
    while (mag >> (d + 1)) ++d;
    __int128 partial = (x % ((__int128)1 << d)) * y;
    __int128 before = partial >> d;
    __int128 result = x < 0 ? before - y : before + y;
    unsigned low = (uint32_t)result & rs_mask(w);
    unsigned aux = x < 0 ? (before & 15) < (y & 15) : (before & 15) + (y & 15) > 15;
    unsigned szap = (low ? 0 : RS_ZF) | ((low >> (bits - 1)) * RS_SF) |
                    (aux * RS_AF) | (!__builtin_parity(low & 255) * RS_PF);
    assert(rs_product_386(w, sign, a, b, &flags) == got);
    assert(!!flags.ov == overflow && flags.low == (szap | (unsigned)overflow));
    if (sign && w > 1) {
        RSFlags check = {0};
        assert(rs_imul_386(0x0f, w, b, a, &check) == (got & rs_mask(w)));
        assert(flags.ov == check.ov && flags.low == check.low);
        assert(rs_imul_386(0x69, w, a, b, &check) == (got & rs_mask(w)));
        assert(flags.ov == check.ov && flags.low == check.low);
    }
}

static void decimal_scan(void)
{
    for (unsigned a = 0; a < 65536; ++a) {
        for (unsigned cf = 0; cf <= 1; ++cf)
        for (unsigned af = 0; af <= 1; ++af)
        for (unsigned op = 0x27; op <= 0x3f; op += 8) {
            RSFlags f = {af * RS_AF + cf, 1};
            uint16_t result = rs_adjust_386(op, a, &f);
            int sign = (op & 8) ? -1 : 1;
            int v = a & 255;
            bool correct = (a & 15) >= 10 || af;
            bool upper = cf || v >= 0x9a;
            int delta = correct ? sign * 6 : 0;
            if (op < 0x30 && upper) delta += sign * 96;
            int sum = (int8_t)v + delta;
            assert(!!f.ov == (sum < -128 || sum > 127));
            assert((f.low & 0xc4) == rs_szp((uint8_t)(v + delta), 1));
            assert(!!(f.low & RS_AF) == correct);
            if (op < 0x30) {
                assert(result == ((a & 0xff00) | (uint8_t)(v + delta)));
                assert((f.low & RS_CF) == (upper || v + delta < 0));
            } else {
                uint16_t adj = correct ? (uint16_t)(a + sign * 262) : (uint16_t)a;
                assert(result == (adj & 0xff0f) && (f.low & RS_CF) == correct);
            }
        }
        for (unsigned rev = 0; rev <= 1; ++rev) {
            RSFlags f;
            unsigned index = rs_scan_386(2, rev, a, &f);
            assert(!!(f.low & RS_ZF) == !a);
            if (a) {
                unsigned b = rev ? 15 : 0;
                while (!(a & (1u << b))) b = rev ? b - 1 : b + 1;
                assert(index == b);
            }
        }
    }
    puts("80386 decimal adjustments (1,048,576) and word scans (131,072) OK");
}

static uint32_t exceptional;
static void divide(unsigned w, uint32_t h, uint32_t l, uint32_t divisor, bool sign)
{
    unsigned bits = w * 8;
    __int128 n = operand(((uint64_t)h << bits) | l, bits * 2, sign);
    __int128 d = operand(divisor, bits, sign);
    bool valid = d && fits(n / d, bits, sign);
    uint32_t q = 0x5aa586d0, r = 0x45fe1093;
    assert(rs_divide(w, sign, h, l, divisor, &q, &r) == valid);
    if (valid) {
        assert(operand(q, bits, sign) == n / d);
        assert(operand(r, bits, sign) == n - (n / d) * d);
    } else assert(q == 0x5aa586d0 && r == 0x45fe1093);

    // Compare the 386 recurrence with a whole-number condition.
    // Truncation after the first signed bit can turn an overflow
    // into -128. A negative dividend enters the recurrence with
    // magnitude |n|-1, so delta==0 is excluded for that sign.
    int delta = 0;
    if (sign && w == 1)
        delta = (n < 0 ? -(int)n : (int)n) - 128 * (128 + (d < 0 ? -(int)d : (int)d));
    bool alias = sign && w == 1 && (n < 0) != (d < 0) &&
                 delta >= (n < 0) && delta < (d < 0 ? -d : d);
    q = 0x5aa586d0;
    r = 0x45fe1093;
    RSFlags f = {0, 0};
    assert(rs_divide_386(w, sign, h, l, divisor, &q, &r, &f) == (valid || alias));
    if (alias) {
        assert(!valid && q == 128 && operand(r, bits, true) == (n < 0 ? -delta : delta));
        ++exceptional;
    } else if (valid) {
        assert(operand(q, bits, sign) == n / d);
        assert(operand(r, bits, sign) == n % d);
    } else assert(q == 0x5aa586d0 && r == 0x45fe1093);
}

#if defined(__x86_64__)
#include <signal.h>
#include <setjmp.h>

static sigjmp_buf restart;
static void divide_fault(int sig)
{
    siglongjmp(restart, sig);
}

// These three 386EX recordings return AL=80h for an out-of-range
// quotient. A later IA-32 CPU should take #DE. Exercise the same bytes
// on native x86 or (optionally) the Mac's x86 translation layer.
static void check_host(uint16_t dividend, uint8_t divisor, bool fault, uint16_t answer)
{
    int reason = sigsetjmp(restart, 1);
    if (reason) {
        assert(fault && reason == SIGFPE);
        return;
    }
    uint16_t ax = dividend;
    __asm__ volatile("idivb %%cl" : "+a"(ax) : "c"(divisor) : "cc");
    assert(!fault && ax == answer);
}

static void host_cases(void)
{
    signal(SIGFPE, divide_fault);
    check_host(0xff80, 1, false, 0x0080);
    check_host(0x007f, 1, false, 0x007f);
    check_host(0x007f, 0, true, 0);
    check_host(0x8947, 0x6d, true, 0);
    check_host(0x7dbd, 0x85, true, 0);
    check_host(0x741e, 0x98, true, 0);
    signal(SIGFPE, SIG_DFL);
    puts("x86 IDIV byte boundaries, zero and three recorded overflow cases OK");
}
#endif

int main(void)
{
#if defined(__x86_64__)
    host_cases();
#endif
    decimal_scan();
    for (unsigned sign = 0; sign < 2; ++sign) {
        for (unsigned b = 0; b < 256; ++b) {
            for (unsigned a = 0; a < 256; ++a) {
                product(1, a, b, sign);
                for (unsigned h = 0; h < 256; ++h) divide(1, h, a, b, sign);
            }
        }
        for (unsigned w = 2; w <= 4; w *= 2) {
            uint32_t mask = rs_mask(w), top = rs_sign(w);
            uint32_t edges[] = {0,1,2,top-1,top,top+1,mask-1,mask};
            for (unsigned i = 0; i < 262144; ++i) {
                uint32_t a = i < 512 ? edges[i & 7] : random_word() & mask;
                uint32_t b = i < 512 ? edges[(i >> 3) & 7] : random_word() & mask;
                uint32_t h = i < 512 ? edges[(i >> 6) & 7] : random_word() & mask;
                product(w, a, b, sign);
                divide(w, h, a, b, sign);
            }
        }
    }
    assert(exceptional == 16129);
    puts("80386 byte IDIV: 16,777,216 input pairs, 16,129 modelled erratum results OK");
    puts("RS wide arithmetic: 1,179,648 products, 34,603,008 divisions including faults OK");
}
