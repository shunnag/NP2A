// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The optional 80386 preset. These observations come from Intel
// 80386EX real-mode recordings. Do not project them onto the RS CPU.
#include "machine.h"

// A 16-bit stack wraps between slots, not within one word/dword.
// On the 386, PUSHAD starts with DI at the lowest reserved offset.
// POPA restores the completed registers even when the next slot
// faults. Keep the architectural SP restartable in either direction.
void rs_386_registers(bool pop)
{
    unsigned w = CPU_INST_OP32 ? 4 : 2, sw = CPU_STAT_SS32 ? 4 : 2;
    uint32_t sp = rs_get(RS_SP, sw), bytes = w * 8;
    uint32_t first = pop ? sp : sp - bytes;
    uint32_t saved[8];
    CPU_WORKCLOCK((pop ? 19 : 17));
    CPU_SET_PREV_ESP();
    for (unsigned i = 0; i < 8; i++) {
        unsigned r = 7 - i;
        uint32_t offset = (first + i * w) & rs_mask(sw);
        if (pop) {
            uint32_t value = w == 4 ? cpu_vmemoryread_d(RS_SS, offset)
                                    : cpu_vmemoryread_w(RS_SS, offset);
            saved[r] = value;
            if (!CPU_STAT_PM && r != RS_SP) rs_put(r, w, value);
        } else if (w == 4) {
            cpu_vmemorywrite_d(RS_SS, offset, rs_get(r, w));
        } else {
            cpu_vmemorywrite_w(RS_SS, offset, (uint16_t)rs_get(r, w));
        }
    }
    if (pop) {
        // Stage protected-mode loads until all translations succeed.
        if (CPU_STAT_PM) {
            for (unsigned i = 0; i < 8; i++)
                if (i != RS_SP) rs_put(i, w, saved[i]);
        }
        if (w > sw) CPU_ESP = saved[RS_SP]; // only SP is replaced below
    }
    rs_put(RS_SP, sw, pop ? sp + bytes : first);
    CPU_CLEAR_PREV_ESP();
}

typedef struct {
    uint32_t src;
    unsigned count, width;
    bool right;
} Shift;

static uint32_t CPUCALL double_shift(uint32_t dst, void *arg)
{
    const Shift *s = arg;
    unsigned n = s->count, bits = 8 * s->width;
    if (!n) return dst;
    // For word counts 17..31 the 386 reuses the source for the
    // second half. Later CPUs feed back the original destination.
    if (n > bits) {
        dst = s->src;
        n -= bits;
    }
    uint32_t r, cf;
    if (s->right) {
        r = (dst >> n) | (s->src << (bits - n));
        cf = (dst >> (n - 1)) & 1;
    } else {
        r = (dst << n) | (s->src >> (bits - n));
        cf = (dst >> (bits - n)) & 1;
    }
    r &= rs_mask(s->width);
    CPU_FLAGL = (uint8_t)(rs_szp(r, s->width) | RS_AF | cf);
    // The recorded OF describes the last single shift. Only a
    // one-bit count gives a defined result across generations.
    CPU_OV = ((r >> (bits - 1)) ^ (s->right ? r >> (bits - 2) : cf)) & 1;
    return r;
}

void rs_386_extended(unsigned sub)
{
    if ((sub & 0xf6) == 0xa4) {
        unsigned m = rs_octet(), w = CPU_INST_OP32 ? 4 : 2;
        uint32_t addr = m < 0xc0 ? rs_ea(m) : 0;
        unsigned count = sub & 1 ? CPU_CL : rs_octet();
        Shift shift = {rs_get((m >> 3) & 7, w), count & 31, w, (sub & 8) != 0};
        CPU_WORKCLOCK((m < 0xc0 ? 7 : 3));
        if (m >= 0xc0) rs_put(m & 7, w, double_shift(rs_get(m & 7, w), &shift));
        else if (w == 4) cpu_vmemory_RMW_d(CPU_INST_SEGREG_INDEX, addr, double_shift, &shift);
        else cpu_vmemory_RMW_w(CPU_INST_SEGREG_INDEX, addr, double_shift, &shift);
    } else if (sub == 0x01) {
        unsigned m = rs_octet(), group = (m >> 3) & 7;
        // No INVLPG or RDTSCP. Only SMSW and LMSW accept GPRs.
        if (group == 5 || group == 7 || (m >= 0xc0 && group != 4 && group != 6)) {
            EXCEPTION(UD_EXCEPTION, 0);
        }
        insttable_G7[group](m);
    } else {
        void (*fn)(void) = insttable_2byte[CPU_INST_OP32][sub];
        if (!fn) { EXCEPTION(UD_EXCEPTION, 0); return; }
        fn();
    }
}
