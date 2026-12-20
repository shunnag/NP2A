// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Legacy SSE and SSE2 encodings in the RS profile. Exact-width transfers
// and staged writes preserve the old destination on an exception.
#include "machine.h"
#include "runtime.h"
#include "floating.h"

static void check_xmm(unsigned width)
{
    uint32_t feature = width == 8 ? CPU_FEATURE_SSE2 : CPU_FEATURE_SSE;
    if (!(i386cpuid.cpu_feature & feature) || (CPU_CR0 & CPU_CR0_EM) ||
        !(CPU_CR4 & CPU_CR4_OSFXSR)) { EXCEPTION(UD_EXCEPTION, 0); }
    if (CPU_CR0 & CPU_CR0_TS) { EXCEPTION(NM_EXCEPTION, 0); }
}

static void status(uint32_t flags)
{
    SSE_MXCSR |= flags;
    if (flags & ~(SSE_MXCSR >> 7)) {
        if (CPU_CR4 & CPU_CR4_OSXMMEXCPT) { EXCEPTION(XF_EXCEPTION, 0); }
        else { EXCEPTION(UD_EXCEPTION, 0); }
    }
}

bool rs_xmm(const RSOp *op, unsigned sub, bool prefix66)
{
    bool arithmetic = rs_fp_arithmetic(sub);
    bool move = (sub & ~1u) == 0x10 || (sub & ~1u) == 0x28 || sub == 0x2b;
    bool logic = sub >= 0x54 && sub <= 0x57;
    if (!arithmetic && !move && !logic) return false;
    bool scalar = op->rep != 0;
    if (scalar && (prefix66 || (!arithmetic && (sub & ~1u) != 0x10))) {
        EXCEPTION(UD_EXCEPTION, 0);
    }
    unsigned width = (prefix66 || op->rep == 0xf2) ? 8 : 4;
    unsigned m = rs_octet(), reg = (m >> 3) & 7;
    if (sub == 0x2b && m >= 0xc0) { EXCEPTION(UD_EXCEPTION, 0); }
    check_xmm(width);
    CPU_WORKCLOCK(2);
    unsigned size = scalar ? width : 16;
    bool store = move && (sub & 1);
    unsigned dst = store && m >= 0xc0 ? m & 7 : reg;
    RSFloat x, y = {0};
    memcpy(&x, &SSE_XMMREG(dst), 16);
    if (m >= 0xc0) memcpy(&y, &SSE_XMMREG(store ? reg : (m & 7)), 16);
    else {
        unsigned align = scalar || (sub & ~1u) == 0x10 ? 1 : 16;
        RSOperand mem = rs_prepare(rs_ea(m), size, align, store);
        if (store) {
            rs_transfer(mem, x.byte, 0, size, true);
            return true;
        }
        rs_transfer(mem, y.byte, 0, size, false);
    }
    if (move) {
        // Only scalar loads from memory clear the upper part.
        memcpy(x.byte, y.byte, m >= 0xc0 ? size : 16);
    } else if (logic) {
        for (unsigned i = 0; i < 2; i++) {
            if (sub == 0x54) x.q[i] &= y.q[i];
            else if (sub == 0x55) x.q[i] = ~x.q[i] & y.q[i];
            else if (sub == 0x56) x.q[i] |= y.q[i];
            else x.q[i] ^= y.q[i];
        }
    } else {
        uint32_t csr = SSE_MXCSR;
        bool native = rs_runtime.afp && (csr & RSF_MASKS) == RSF_MASKS;
        uint32_t flags = native ? rs_fp_arm(&x, &y, sub, width, scalar, csr)
                                : rs_fp_soft(&x, &y, sub, width, scalar, csr);
        rs_runtime.afp_runs += native;
        status(flags);
    }
    memcpy(&SSE_XMMREG(dst), &x, 16);
    return true;
}
