// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Check the full 128-bit result, all six status bits, all 256 input
// and output masks, aliasing, memory loads and the four rounding modes.
#if defined(__x86_64__)
#define DOT(k) case k: if (w == 4) CHECK_OP("dpps $(" #k "), %%xmm1, %%xmm0"); \
                   else CHECK_OP("dppd $(" #k "), %%xmm1, %%xmm0"); break
#define DOT4(k) DOT(k); DOT(k+1); DOT(k+2); DOT(k+3)
#define DOT16(k) DOT4(k); DOT4(k+4); DOT4(k+8); DOT4(k+12)
static unsigned x86_horizontal(RSFloat *result, RSFloat in, unsigned op, unsigned w,
                               unsigned mask, unsigned csr)
{
    uint32_t save, flags;
    RSFloat dst = *result;
    switch (op) {
    case RSF_HADD:
        if (w == 4) CONVERT("haddps");
        else CONVERT("haddpd");
        break;
    case RSF_HSUB:
        if (w == 4) CONVERT("hsubps");
        else CONVERT("hsubpd");
        break;
    case RSF_ADDSUB:
        if (w == 4) CONVERT("addsubps");
        else CONVERT("addsubpd");
        break;
    default:
        switch (mask) {
            DOT16(0); DOT16(16); DOT16(32); DOT16(48);
            DOT16(64); DOT16(80); DOT16(96); DOT16(112);
            DOT16(128); DOT16(144); DOT16(160); DOT16(176);
            DOT16(192); DOT16(208); DOT16(224); DOT16(240);
            default: abort();
        }
    }
    *result = dst;
    return flags & 63;
}
#undef DOT16
#undef DOT4
#undef DOT

// Horizontal NaN selection in DPPS/DPPD is implementation dependent.
// Never ignore a different class, a signaling NaN or a masked-off lane.
static bool compatible_nan(RSFloat x, RSFloat y, unsigned w)
{
    uint64_t quiet = w == 4 ? 0x7fc00000 : UINT64_C(0x7ff8000000000000);
    for (unsigned j = 0; j < 16/w; ++j) {
        uint64_t a = w == 4 ? x.d[j] : x.q[j], b = w == 4 ? y.d[j] : y.q[j];
        if (a != b && (a & b & quiet) != quiet) return false;
    }
    return true;
}
#else
static RSNative horizontal_trace(unsigned op, unsigned w, unsigned mask, unsigned src, bool checked)
{
    static RSNative cache[2][2][3][259];
    RSNative *entry = &cache[checked][w == 8][src][op == RSF_DOT ? mask : 256 + op - RSF_HADD];
    if (*entry) return *entry;
    uint8_t m = src == 2 ? 3 : 0xc0 + src;
    uint8_t code[8] = {w == 4 ? 0xf2 : 0x66, 0x0f,
                       op == RSF_HADD ? 0x7c : op == RSF_HSUB ? 0x7d : 0xd0, m, 0xeb, 0xfa};
    bool dot = op == RSF_DOT;
    if (dot) memcpy(code, (uint8_t[]){0x66,0x0f,0x3a, w == 4 ? 0x40 : 0x41,m,mask,0xeb,0xf8}, 8);
    RSBlock b = {0};
    RSCode out;
    rs_decode_block(&b, code, dot ? 8 : 6, 3);
    assert(b.count == 2 && rs_lower_target(&b, &out, false, !checked, false));
    assert(b.plan.loop && b.plan.bank == 16 && b.plan.xmm && b.plan.floating && b.plan.checked == checked);
    assert(b.plan.extensions == (dot ? 2 : 8) && b.op[0].cc == op && rs_xmm_aligned(&b.op[0]));
    assert(b.op[0].src == (src == 2 ? RS_MEM : src) && b.op[0].imm == mask);
    *entry = rs_host_publish(out.words, out.bytes);
    assert(*entry);
    return *entry;
}
#endif

static int horizontal(unsigned extra)
{
    unsigned count = 0, errors = 0, variant = 0;
    for (unsigned op = RSF_HADD; op <= RSF_DOT; ++op)
    for (unsigned w = 4; w <= 8; w += 4)
    for (unsigned mode = 0; mode < 16; ++mode)
    for (unsigned k = 0; k < 1536 + extra; ++k) {
        unsigned mask = op == RSF_DOT ? k & 255 : 0;
        unsigned csr = 0x1f80 | ((mode & 7) << 13) | ((mode & 8) << 3);
        _Alignas(16) RSFloat a, b;
        for (unsigned j = 0; j < 16/w; ++j) {
            uint64_t x = operand(k < 768 ? (k/24 + j + mode) % 24 : 24, w);
            uint64_t y = operand(k < 768 ? (k + 3*j) % 24 : 24, w);
            if (w == 4) { a.d[j] = (uint32_t)x; b.d[j] = (uint32_t)y; }
            else { a.q[j] = x; b.q[j] = y; }
        }
        unsigned src = k < 768 ? 1 : k % 3;
        if (!src) b = a;
        RSFloat x = a, y;
        unsigned flags = rs_fp_horizontal(&x, src ? &b : &x, op, w, mask, csr), status;
#if defined(__x86_64__)
        y = a;
        status = x86_horizontal(&y, b, op, w, mask, csr);
        if (flags == status && op == RSF_DOT && memcmp(&x, &y, 16) && compatible_nan(x, y, w)) {
            ++variant;
            ++count;
            continue;
        }
#else
        for (unsigned checked = !afp; checked < 2; ++checked) {
            RSNative run = horizontal_trace(op, w, mask, src, checked);
            RSFrame s = {.budget = 9, .guest_fpcr = rs_fp_jit_control(csr, checked)};
            memcpy(&s.vectors[0], &a, 16);
            memcpy(&s.vectors[1], &b, 16);
            s.window[0] = rs_window((uintptr_t)&b, 0, 0);
            run(&s);
            assert(!memcmp(&s.vectors[1], &b, 16));
            if (checked && (s.guest_fpsr & RSF_RETRY)) {
                assert(!s.iterations);
                ++variant;
                continue;
            }
            assert(s.taken && s.iterations == 1 && !s.budget);
            status = rs_fp_status(s.guest_fpsr);
            memcpy(&y, &s.vectors[0], 16);
#endif
            ++count;
            if ((flags != status || memcmp(&x, &y, 16)) && ++errors <= 5)
                fprintf(stderr, "horizontal %x w=%u mask=%x csr=%x input=%u src=%u "
                        "soft=%016llx:%016llx/%02x observed=%016llx:%016llx/%02x\n",
                        op, w, mask, csr, k, src, (unsigned long long)x.q[1], (unsigned long long)x.q[0],
                        flags, (unsigned long long)y.q[1], (unsigned long long)y.q[0], status);
#if !defined(__x86_64__)
        }
#endif
    }
#if defined(__x86_64__)
    printf("%u x86 horizontal comparisons, %u horizontal NaN variants, %u differences\n", count, variant, errors);
#else
    printf("%u JIT horizontal comparisons, %u clean retries, %u differences\n", count, variant, errors);
#endif
    return !!errors;
}
