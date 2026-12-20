// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "machine.h"
#include "real.h"
#include "runtime.h"

_Static_assert(CPU_MEMWRITEMAX == RS_LOW_SIZE, "revisit the direct conventional RAM aperture");
_Static_assert(CPU_SEGREG_NUM == 6, "check the real-mode frame");

#if defined(__clang__)
__attribute__((no_sanitize("function")))
#endif
bool rs_real_execute(const RSBlock *b, uint32_t pc)
{
    if (CPU_STAT_PM || CPU_STAT_SS32 || CPU_STAT_CS_LIMIT < 0xffff) return false;
    RSReal x;
    RSFrame *s = &x.frame;
    memcpy(s->r, CPU_STATSAVE.cpu_regs.reg, sizeof(s->r));
    s->budget = CPU_REMCLOCK;
    RSFlags f = {CPU_FLAGL, CPU_OV};
    s->carry = f.low & RS_CF;
    s->zero_value = !(f.low & RS_ZF);
    x.ram = mem;
    x.pc = pc;
    x.push_flags = ((CPU_FLAG & ~O_FLAG) | (f.ov ? O_FLAG : 0)) & ALL_FLAG;
    x.push_flags |= 2;
    memcpy(x.selector, CPU_STATSAVE.cpu_regs.sreg, sizeof(x.selector));
    for (unsigned i = 0; i < 6; ++i) x.base[i] = CPU_STAT_SREGBASE(i);
    b->plan.native(&x);
    RSProgress stop = rs_unpack(s->iterations);
    if (!stop.count) { rs_runtime.rejected++; return false; }
    const RSOp *o = b->op + stop.count - 1;
    uint32_t next = (uint16_t)(pc + stop.size);
    f = rs_exit_flags(b, s, f, stop.writer);
    memcpy(CPU_STATSAVE.cpu_regs.reg, s->r, sizeof(s->r));
    for (unsigned mask = stop.segments; mask; mask &= mask - 1) {
        unsigned i = (unsigned)__builtin_ctz(mask);
        LOAD_SEGREG(i, x.selector[i]);
    }
    if (stop.prev) { CPU_PREV_ESP = x.prev_sp; CPU_CLEAR_PREV_ESP(); }
    if (stop.direction == RS_DF_SET) CPU_FLAG |= D_FLAG;
    if (stop.direction == RS_DF_CLEAR) CPU_FLAG &= ~D_FLAG;
    CPU_FLAGL = (uint8_t)f.low;
    CPU_OV = f.ov;
    CPU_REMCLOCK = s->budget;
    CPU_PREV_EIP = pc + stop.size - o->len;
    if (o->kind == RS_CALL) next = (uint16_t)(next + o->imm);
    if (o->kind == RS_RET) next = s->taken;
    if (o->kind >= RS_JMP) {
        unsigned aw = o->mode & RS_AS32 ? 4 : 2;
        uint32_t cx = rs_get(RS_CX, aw);
        bool take = o->kind == RS_JMP || (o->kind == RS_JCC && rs_condition(o->cc, f))
                    || (o->kind == RS_JCXZ && !cx);
        if (o->kind == RS_LOOP) {
            take = cx != 1 && (o->cc == 2 || !!(f.low & RS_ZF) == o->cc);
            rs_put(RS_CX, aw, cx - 1);
        }
        if (take) {
            CPU_WORKCLOCK((int)rs_branch_cost(o) - o->cycles);
            next = (uint16_t)(next + o->imm);
        }
    }
    CPU_EIP = next;
    rs_set_context(o, true);
    if (o->kind == RS_POPF) rs_finish_popf(o->width, s->taken);
    rs_runtime.runs++;
    rs_runtime.iterations++;
    return true;
}
