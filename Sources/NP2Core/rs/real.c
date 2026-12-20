// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "machine.h"
#include "real.h"
#include "runtime.h"
#include "cache.h"

_Static_assert(CPU_MEMWRITEMAX == RS_LOW_SIZE, "revisit the direct conventional RAM aperture");
_Static_assert(CPU_SEGREG_NUM == 6, "check the real-mode frame");

extern const void * MEMCALL cpu_rs_v86_tlb(void);

static const void *v86_pages(void)
{
    if (!CPU_STAT_PM || !CPU_STAT_VM86 || !CPU_STAT_PAGING || CPU_STAT_CPL != 3 ||
        CPU_STAT_USER_MODE != CPU_PAGE_USER_MODE || CPU_STAT_CS_LIMIT != 0xffff) return NULL;
    // Reject any nonstandard cached descriptor. All subsequent segment
    // loads in this backend are the V86 form, selector << 4, limit FFFF.
    for (unsigned i = 0; i < 6; ++i) {
        const descriptor_t *d = &CPU_STAT_SREG(i);
        if (!SEG_IS_VALID(d) || SEG_IS_SYSTEM(d) || SEG_IS_32BIT(d) ||
            SEG_IS_EXPANDDOWN_DATA(d) || d->u.seg.limit != 0xffff ||
            !(d->flag & CPU_DESC_FLAG_READABLE) || !(d->flag & CPU_DESC_FLAG_WRITABLE) ||
            d->u.seg.segbase != ((uint32_t)CPU_REGS_SREG(i) << 4)) return NULL;
    }
    return cpu_rs_v86_tlb();
}

#if defined(__clang__)
__attribute__((no_sanitize("function")))
#endif
bool rs_real_execute(const RSBlock *b, uint32_t pc, const uint8_t *code)
{
    bool vm86 = b->plan.vm86;
    if ((CPU_STAT_PM && !vm86) || CPU_STAT_SS32 || CPU_STAT_CS_LIMIT < 0xffff) return false;
    RSReal x;
    RSFrame *s = &x.frame;
    memcpy(s->r, CPU_STATSAVE.cpu_regs.reg, sizeof(s->r));
    s->budget = CPU_REMCLOCK;
    RSFlags f = {CPU_FLAGL, CPU_OV};
    x.ram = vm86 ? v86_pages() : mem;
    if (!x.ram) return false;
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
        x.code = code;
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
        if (!b->plan.real || b->plan.vm86 != vm86 || b->tag != key || b->plan.generation != generation ||
            !b->plan.native || s->budget < b->plan.minimum || b->size > 65536 - pc) break;
        if (!vm86 && key < RS_LOW_SIZE && b->size <= RS_LOW_SIZE - key) code = mem + key;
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
