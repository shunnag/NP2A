// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Compile on the x86 side to obtain results and flags directly from
// instructions. Keep untouched bytes to catch accidental high writes.
#define CHECK_OP(inst) __asm__ volatile("stmxcsr %0\nldmxcsr %3\n" \
    "movdqu %2, %%xmm0\nmovdqu %4, %%xmm1\n" inst "\nstmxcsr %1\n" \
    "movdqu %%xmm0, %2\nldmxcsr %0" : "=&m"(save), "=&m"(flags), "+m"(dst) \
    : "m"(csr), "m"(in) : "xmm0","xmm1","eax","memory","cc")

#define COMI(op) CHECK_OP(op " %%xmm1, %%xmm0\nlahf\nshrl $8, %%eax\nandl $0x45, %%eax\nmovd %%eax, %%xmm0")
#define CMP_PRED(k) case k: \
    if (w == 4 && scalar) CHECK_OP("cmpss $" #k ", %%xmm1, %%xmm0"); \
    else if (w == 4) CHECK_OP("cmpps $" #k ", %%xmm1, %%xmm0"); \
    else if (scalar) CHECK_OP("cmpsd $" #k ", %%xmm1, %%xmm0"); \
    else CHECK_OP("cmppd $" #k ", %%xmm1, %%xmm0"); \
    break

static unsigned comparison(RSFloat *result, RSFloat in, unsigned w, bool scalar,
                           unsigned predicate, uint32_t csr)
{
    uint32_t save, flags;
    RSFloat dst = *result;
    switch (predicate) {
    CMP_PRED(0); CMP_PRED(1); CMP_PRED(2); CMP_PRED(3);
    CMP_PRED(4); CMP_PRED(5); CMP_PRED(6); CMP_PRED(7);
    case 8:
        if (w == 4) COMI("ucomiss");
        else COMI("ucomisd");
        break;
    default:
        if (w == 4) COMI("comiss");
        else COMI("comisd");
        break;
    }
    *result = dst;
    return flags & 63;
}

#define ROUND_CASE(k) case k: \
    if (op.to == 4 && op.lanes == 1) CHECK_OP("roundss $" #k ", %%xmm1, %%xmm0"); \
    else if (op.to == 4) CHECK_OP("roundps $" #k ", %%xmm1, %%xmm0"); \
    else if (op.lanes == 1) CHECK_OP("roundsd $" #k ", %%xmm1, %%xmm0"); \
    else CHECK_OP("roundpd $" #k ", %%xmm1, %%xmm0"); \
    break
#define CONVERT(inst) CHECK_OP(inst " %%xmm1, %%xmm0")
#define REG_IN(inst) CHECK_OP("movd %%xmm1, %%eax\n" inst " %%eax, %%xmm0")
#define REG_OUT(inst) CHECK_OP(inst " %%xmm1, %%eax\nmovd %%eax, %%xmm0")

static unsigned conversion(RSFloat *result, RSFloat in, RSConversion op, uint32_t csr)
{
    uint32_t save, flags;
    RSFloat dst = *result;
    if (op.from == op.to) {
        switch (op.rc) {
        ROUND_CASE(0); ROUND_CASE(1); ROUND_CASE(2); ROUND_CASE(3); ROUND_CASE(4);
        ROUND_CASE(8); ROUND_CASE(9); ROUND_CASE(10); ROUND_CASE(11); ROUND_CASE(12);
        default: abort();
        }
    } else if (op.from == RSF_I32) {
        if (op.to == 4 && op.lanes == 1) REG_IN("cvtsi2ss");
        else if (op.to == 4) CONVERT("cvtdq2ps");
        else if (op.lanes == 1) REG_IN("cvtsi2sd");
        else CONVERT("cvtdq2pd");
    } else if (op.to == RSF_I32) {
        if (op.from == 4 && op.lanes == 1) {
            if (op.rc == 3) REG_OUT("cvttss2si");
            else REG_OUT("cvtss2si");
        } else if (op.from == 4) {
            if (op.rc == 3) CONVERT("cvttps2dq");
            else CONVERT("cvtps2dq");
        } else if (op.lanes == 1) {
            if (op.rc == 3) REG_OUT("cvttsd2si");
            else REG_OUT("cvtsd2si");
        } else {
            if (op.rc == 3) CONVERT("cvttpd2dq");
            else CONVERT("cvtpd2dq");
        }
    } else if (op.to == 4 && op.lanes == 1) CONVERT("cvtsd2ss");
    else if (op.to == 4) CONVERT("cvtpd2ps");
    else if (op.lanes == 1) CONVERT("cvtss2sd");
    else CONVERT("cvtps2pd");
    *result = dst;
    return flags & 63;
}

#ifdef __APPLE__
#include <sys/sysctl.h>
#endif
static bool translated(void)
{
#ifdef __APPLE__
    int value = 0;
    size_t len = sizeof(value);
    if (!sysctlbyname("sysctl.proc_translated", &value, &len, NULL, 0))
        return value == 1;
#endif
    return false;
}

// Intel FP::Compare line 30 and a TCG probe both suppress DE if the
// opposite operand is NaN. Rosetta can raise an extra DE on the two
// orderedness tests. Match only that discrepancy and independently
// recheck status with the equally quiet EQ predicate.
static bool nan_denormal(RSFloat a, RSFloat b, unsigned w, unsigned n, unsigned csr,
                         unsigned flags)
{
    const uint64_t t = w == 4 ? 0x800000 : UINT64_C(1) << 52;
    const uint64_t inf = w == 4 ? 0x7f800000 : UINT64_C(0x7ff0000000000000);
    const uint64_t mask = inf + t - 1;
    for (unsigned i = 0; i < n; ++i) {
        uint64_t x = (w == 4 ? a.d[i] : a.q[i]) & mask;
        uint64_t y = (w == 4 ? b.d[i] : b.q[i]) & mask;
        if ((x > inf && y && y < t) || (y > inf && x && x < t))
            return flags == comparison(&a, b, w, n == 1, 0, csr);
    }
    return false;
}

static int more(unsigned extra)
{
    unsigned count = 0, errors = 0, issue[24] = {0}, extra_de = 0;
    bool rosetta = translated();
    for (unsigned w = 4; w <= 8; w += 4)
    for (unsigned scalar = 0; scalar < 2; ++scalar)
    for (unsigned mode = 0; mode < 16; ++mode)
    for (unsigned k = 0; k < 24*24 + extra; k++) {
        RSFloat a, b;
        for (unsigned j = 0; j < 16/w; j++) {
            unsigned p = k < 24*24 ? (k/24+j)%24 : 24;
            unsigned q = k < 24*24 ? (k%24+j)%24 : 24;
            if (w == 4) {
                a.d[j] = (uint32_t)operand(p, w);
                b.d[j] = (uint32_t)operand(q, w);
            } else {
                a.q[j] = operand(p, w);
                b.q[j] = operand(q, w);
            }
        }
        unsigned csr = 0x1f80 | ((mode & 7) << 13) | ((mode & 8) << 3);
        unsigned n = scalar ? 1 : 16/w;
        const RSConversion forms[] = {
            {w, RSF_I32, n, 3}, {w, RSF_I32, n, 4}, {RSF_I32, w, n, 4},
            {w, 12-w, scalar ? 1 : 2, 4},
            {w,w,n,0}, {w,w,n,1}, {w,w,n,2}, {w,w,n,3}, {w,w,n,4},
            {w,w,n,8}, {w,w,n,9}, {w,w,n,10}, {w,w,n,11}, {w,w,n,12}
        };
        for (unsigned i = 0; i < 10 + sizeof(forms)/sizeof(forms[0]); i++) {
            if (!scalar && i >= 8 && i < 10) continue;
            RSFloat x = a, y = a;
            unsigned f, g, size = 16;
            if (i < 10) {
                f = rs_fp_compare(&x, &b, w, scalar, i, csr);
                g = comparison(&y, b, w, scalar, i, csr);
                if (i >= 8) size = 4;
            } else {
                RSConversion op = forms[i-10];
                f = rs_fp_convert(&x, &b, op, csr);
                g = conversion(&y, b, op, csr);
                if (scalar && !op.to) size = 4;
            }
            ++count;
            bool equal = !memcmp(&x, &y, size);
            if (f != g && equal && rosetta && (i == 3 || i == 7) && !(csr & RSF_DAZ) &&
                g == (f | RSF_DE) && nan_denormal(a, b, w, n, csr, f)) {
                ++extra_de;
                continue;
            }
            if (f != g || !equal) {
                errors++;
                if (++issue[i] <= 2)
                    fprintf(stderr, "test %u, w%u n%u MXCSR=%04x i=%u input %016llx:%016llx "
                            "soft %016llx:%02x x86 %016llx:%02x\n", i, w, n, csr, k,
                            (unsigned long long)b.q[1],(unsigned long long)b.q[0],
                            (unsigned long long)x.q[0],f,(unsigned long long)y.q[0],g);
            }
        }
    }
    for (unsigned i = 0; i < 24; ++i) if (issue[i]) fprintf(stderr, "form %u differs %u times\n",i,issue[i]);
    printf("%u SSE comparison, rounding and conversion tests, %u unexpected differences, "
           "%u extra DE flags for Rosetta CMPORD/CMPUNORD with NaN and subnormal\n",
           count, errors, extra_de);
    return errors || (extra_de && getenv("REQUIRE_IDENTICAL"));
}
