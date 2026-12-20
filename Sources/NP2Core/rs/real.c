// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "machine.h"
#include "real.h"
#include "runtime.h"
#include "cache.h"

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
    x.ram = mem;
    memcpy(x.selector, CPU_STATSAVE.cpu_regs.sreg, sizeof(x.selector));
    for (unsigned i = 0; i < 6; ++i) x.base[i] = CPU_STAT_SREGBASE(i);

    // Keep registers, real-mode segment bases and SP bookkeeping live
    // across near branches. Only previously compiled, byte-identical
    // entries from this arena generation can follow. Never compile,
    // invoke a device or change CS while a frame is live.
    const uint32_t generation = b->plan.generation;
    const RSOp *o = NULL;
    uint32_t prev = pc, flags = CPU_FLAG & ~(O_FLAG | 255u);
    unsigned segments = 0, runs = 0;
    bool saved_sp = false;
    for (;;) {
        s->carry = f.low & RS_CF;
        s->zero_value = !(f.low & RS_ZF);
        x.pc = pc;
        x.push_flags = ((flags | f.low | (f.ov ? O_FLAG : 0)) & ALL_FLAG) | 2;
        b->plan.native(&x);
        RSProgress stop = rs_unpack(s->iterations);
        if (!stop.count) {
            rs_runtime.rejected++;
            if (!runs) return false;
            break;
        }
        runs++;
        segments |= stop.segments;
        saved_sp |= stop.prev;
        if (stop.direction == RS_DF_SET) flags |= D_FLAG;
        if (stop.direction == RS_DF_CLEAR) flags &= ~D_FLAG;
        f = rs_exit_flags(b, s, f, stop.writer);
        o = b->op + stop.count - 1;
        prev = pc + stop.size - o->len;
        pc = (uint16_t)(pc + stop.size);
        if (o->kind == RS_CALL) pc = (uint16_t)(pc + o->imm);
        if (o->kind == RS_RET || o->kind == RS_INDIRECT) pc = s->taken;
        else if (o->kind >= RS_JMP) {
            uint32_t cmask = o->mode & RS_AS32 ? UINT32_MAX : UINT16_MAX;
            uint32_t cx = s->r[RS_CX] & cmask;
            bool take = o->kind == RS_JMP || (o->kind == RS_JCC && rs_condition(o->cc, f))
                        || (o->kind == RS_JCXZ && !cx);
            if (o->kind == RS_LOOP) {
                take = cx != 1 && (o->cc == 2 || !!(f.low & RS_ZF) == o->cc);
                s->r[RS_CX] = (s->r[RS_CX] & ~cmask) | ((cx - 1) & cmask);
            }
            if (take) {
                s->budget -= (int)rs_branch_cost(o) - o->cycles;
                pc = (uint16_t)(pc + o->imm);
            }
        }
        if (s->budget <= 0 || o->kind == RS_POPF || stop.count != b->plan.count)
            break;
        uint32_t key = CS_BASE + pc;
        b = rs_slot(key);
        if (!b->plan.real || b->tag != key || b->plan.generation != generation ||
            !b->plan.native || s->budget < b->plan.minimum || b->size > 65536 - pc) break;
        const uint8_t *code;
        if (key < RS_LOW_SIZE && b->size <= RS_LOW_SIZE - key) code = mem + key;
        else {
            unsigned available = 0;
            code = rs_fetch_window(pc, &available);
            if (!code || available < b->size) break;
        }
        if (!rs_same(b, code)) break;
    }

    memcpy(CPU_STATSAVE.cpu_regs.reg, s->r, sizeof(s->r));
    for (; segments; segments &= segments - 1) {
        unsigned i = (unsigned)__builtin_ctz(segments);
        LOAD_SEGREG(i, x.selector[i]);
    }
    if (saved_sp) { CPU_PREV_ESP = x.prev_sp; CPU_CLEAR_PREV_ESP(); }
    CPU_FLAG = (CPU_FLAG & ~D_FLAG) | (flags & D_FLAG);
    CPU_FLAGL = (uint8_t)f.low;
    CPU_OV = f.ov;
    CPU_REMCLOCK = s->budget;
    CPU_PREV_EIP = prev;
    CPU_EIP = pc;
    rs_set_context(o, true);
    if (o->kind == RS_POPF) rs_finish_popf(o->width, s->taken);
    rs_runtime.runs += runs;
    rs_runtime.iterations += runs;
    rs_runtime.links += runs - 1;
    return true;
}
