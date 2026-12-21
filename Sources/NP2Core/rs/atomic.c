// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Locked operations run on the sole owner of the PC-98 memory bus.
// Host workers have joined before we enter, so no CPU can observe a
// partial exchange. A guest LOCK is never part of a concurrent job.
#include "machine.h"
#include "trace.h"
#include "runtime.h"
#include "rs_mp.h"
#include <io/iocore.h>
#include <stdatomic.h>

// Recognize an idempotent acquire attempt in a contended test-and-set
// loop. Check the actual value, locked width, effective address and back
// edge. Count only whole iterations in this CPU's current time slice.
// The first successful acquire and the last partial iteration take the
// ordinary path. Portable execution remains the instruction-level oracle.
bool rs_spin(const RSBlock *b, uint32_t pc, const uint8_t *code)
{
    const RSOp *mov = b->op, *x = mov + 1, *test = mov + 2, *jump = mov + 3;
    unsigned r = mov->dst, w = mov->width;
    if (mov->kind != RS_MOV || mov->src != RS_IMM || r >= 8 || !mov->imm ||
        x->kind != RS_XCHG || x->src != r || x->width != w ||
        test->kind != RS_TEST || test->width != w || test->dst != r || test->src != r ||
        jump->kind != RS_JCC || jump->cc != 5 || jump->imm + b->size != 0 ||
        mov->rep || test->rep || jump->rep || ((jump->mode ^ b->mode) & RS_OP32) ||
        !CPU_STAT_PM || CPU_STAT_VM86 || CPU_TRAP || CPU_STAT_BP || CPU_STAT_BP_EVENT ||
        dmac.working) return false;
    unsigned reg = w == 1 ? r & 3 : r;
    if (reg == x->base || reg == x->index) return false;
    int cost = mov->cycles + x->cycles + test->cycles + rs_branch_cost(jump);
    if (CPU_REMCLOCK < cost * 2) return false;
    uint32_t offset = rs_offset(x);
    uint32_t addr = CPU_STAT_SREGBASE(x->seg) + offset, last;
    if ((addr & CPU_PAGE_MASK) > CPU_PAGE_SIZE - w || (addr & CPU_PAGE_MASK) == 0x457 ||
        !rs_segment_span(x->seg, true, offset, w, &last)) return false;
    uint8_t *p = cpu_rep_page(addr, true);
    if (!p || (uintptr_t)p - (uintptr_t)code < b->size ||
        (uintptr_t)code - (uintptr_t)p < w) return false;
    atomic_thread_fence(memory_order_seq_cst);
    if (rs_read(p, w) != mov->imm) return false;
    rs_write(p, w, mov->imm);
    atomic_thread_fence(memory_order_seq_cst);
    int count = CPU_REMCLOCK / cost;
    RSFlags f = {CPU_FLAGL, CPU_OV};
    rs_alu(RS_TEST, w, mov->imm, mov->imm, &f);
    rs_put(r, w, mov->imm);
    CPU_FLAGL = (uint8_t)f.low;
    CPU_OV = f.ov;
    CPU_PREV_EIP = pc + b->size - jump->len;
    rs_set_context(jump, true);
    CPU_WORKCLOCK(count * cost);
    rs_runtime.spins += count;
    return true;
}

// LOCK ADD/OR [scratch],0; MOV r,[flag]; TEST r,r; JZ/JNZ back.
// The owner of the memory bus is the only observer until the current
// slice ends. No device calls or cold translations are allowed. The
// barrier is a real write (including the page's dirty check). TEST
// overwrites all of its condition codes before the next observation.
static uint8_t *wait_page(const RSOp *o, bool write)
{
    uint32_t offset = rs_offset(o), last;
    uint32_t addr = CPU_STAT_SREGBASE(o->seg) + offset;
    if ((addr & 3) || !rs_segment_span(o->seg, write, offset, 4, &last)) return NULL;
    return cpu_rep_page(addr, write);
}

static unsigned barrier_wait(const RSOp *o, const uint8_t *code, unsigned size, int count, RSFlags *f)
{
    const RSOp *load = o + 1, *test = o + 2, *jump = o + 3;
    unsigned r = load->dst;
    if ((o->kind != RS_ADD && o->kind != RS_OR) || o->width != 4 ||
        o->src != RS_IMM || o->imm ||
        load->kind != RS_MOV || load->src != RS_MEM || load->width != 4 || r >= 8 ||
        r == o->base || r == o->index || r == load->base || r == load->index ||
        test->kind != RS_TEST || test->width != 4 || test->dst != r || test->src != r ||
        (jump->cc >> 1) != 2) return 0;
    uint8_t *p = wait_page(o, true), *q = wait_page(load, false);
    if (!p || !q || p == q || (uintptr_t)p - (uintptr_t)code < size ||
        (uintptr_t)code - (uintptr_t)p < 4) return 0;
    atomic_thread_fence(memory_order_seq_cst);
    uint32_t flag = rs_read(q, 4);
    rs_alu(RS_TEST, 4, flag, flag, f);
    if (!rs_condition(jump->cc, *f)) return 0;
    rs_write(p, 4, rs_read(p, 4));
    atomic_thread_fence(memory_order_seq_cst);
    rs_put(r, 4, flag);
    rs_runtime.barriers += count;
    return (unsigned)count;
}

// RDTSC; SUB EAX,start; CMP EAX,duration; JB back. Use the same board
// clock and per-CPU bias as the instruction path. The subtraction is
// modulo 2^32. Bound the batch before the first comparison that could
// terminate the loop or wrap the difference. Reconstruct EDX as well.
static unsigned timestamp_wait(const RSOp *o, unsigned cost, unsigned count, RSFlags *f)
{
    const RSOp *sub = o + 1, *cmp = o + 2, *jump = o + 3;
    if (CPU_REMCLOCK > CPU_BASECLOCK ||
        ((CPU_CR4 & CPU_CR4_TSD) && CPU_STAT_CPL) ||
        sub->kind != RS_SUB || cmp->kind != RS_CMP || jump->cc != 2 ||
        sub->dst != RS_AX || cmp->dst != RS_AX || sub->width != 4 || cmp->width != 4 ||
        sub->src >= 8 || sub->src == RS_AX || sub->src == RS_DX ||
        cmp->src >= 8 || cmp->src == RS_AX || cmp->src == RS_DX) return 0;
    uint64_t t = rs_mp_tsc();
    uint32_t delta = (uint32_t)t - rs_get(sub->src, 4), limit = rs_get(cmp->src, 4);
    if (delta >= limit) return 0;
    unsigned taken = 1 + (limit - 1 - delta) / cost;
    if (count > taken) count = taken;
    unsigned offset = (count - 1) * cost;
    CPU_EAX = delta + offset;
    CPU_EDX = (uint32_t)((t + offset) >> 32);
    rs_alu(RS_CMP, 4, CPU_EAX, limit, f);
    rs_runtime.delays += count;
    return count;
}

bool rs_wait(const RSBlock *b, uint32_t pc, const uint8_t *code)
{
    const RSOp *o = b->op, *jump = o + 3;
    if (jump->kind != RS_JCC || jump->imm + b->size || !(jump->mode & RS_OP32) ||
        o->rep || o[1].rep || o[2].rep || jump->rep ||
        !rs_modern() || b->mode != (RS_OP32 | RS_AS32) ||
        !CPU_STAT_PM || CPU_STAT_VM86 || CPU_TRAP || CPU_STAT_BP || CPU_STAT_BP_EVENT ||
        dmac.working) return false;
    int cost = o->cycles + o[1].cycles + o[2].cycles + rs_branch_cost(jump);
    if (CPU_REMCLOCK < cost * 2) return false;
    RSFlags flags = {CPU_FLAGL, CPU_OV};
    unsigned n = CPU_REMCLOCK / cost;
    n = o->kind == RS_COUNTER ? timestamp_wait(o, cost, n, &flags)
                             : barrier_wait(o, code, b->size, n, &flags);
    if (!n) return false;
    CPU_FLAGL = (uint8_t)flags.low;
    CPU_OV = flags.ov;
    CPU_PREV_EIP = pc + b->size - jump->len;
    rs_set_context(jump, true);
    CPU_WORKCLOCK((int)n * cost);
    return true;
}

// The old profiles retain their existing single-instruction helpers.
// On RS this path covers every legal LOCK, XADD, CMPXCHG[8B] and BT
// including page crossings and devices. On handoff the first ModR/M
// is still live.
enum { SWAP = 0x100, ADD_SWAP, COMPARE_SWAP, BIT_TEST, BIT_SET, BIT_RESET, BIT_CHANGE };
typedef struct {
    unsigned kind, width;
    uint32_t input, compare;
    RSFlags flags;
} Modify;

extern void MEMCALL cpu_rs_prepare_q(int, uint32_t);

// The bus checks write permission on every path, including comparison
// failure and a bit which already had the requested value. The callback
// holds all pending flags locally until both translations have succeeded.
static uint32_t CPUCALL modified(uint32_t old, void *opaque)
{
    Modify *m = opaque;
    uint32_t v = m->input;
    switch (m->kind) {
    case SWAP: return v;
    case ADD_SWAP: return rs_alu(RS_ADD, m->width, old, v, &m->flags);
    case COMPARE_SWAP:
        rs_alu(RS_CMP, m->width, m->compare, old, &m->flags);
        return old == m->compare ? v : old;
    case BIT_TEST: case BIT_SET: case BIT_RESET: case BIT_CHANGE:
        if (rs_386()) {
            // OF from the last step of a rotate through the selected
            // bit. Both adjacent bit positions wrap at operand width.
            unsigned bit = __builtin_ctz(v), mask = m->width * 8 - 1;
            m->flags.ov = ((old >> ((bit - 1) & mask)) ^ (old >> ((bit - 2) & mask))) & 1;
        }
        m->flags.low = (m->flags.low & ~RS_CF) | !!(old & v);
        return m->kind == BIT_SET ? old | v : m->kind == BIT_RESET ? old & ~v :
               m->kind == BIT_CHANGE ? old ^ v : old;
    default: return rs_alu(m->kind, m->width, old, v, &m->flags);
    }
}

static void compare_pair(uint32_t addr)
{
    int seg = CPU_INST_SEGREG_INDEX;
    uint64_t expected = ((uint64_t)CPU_EDX << 32) | CPU_EAX;
    uint64_t value = ((uint64_t)CPU_ECX << 32) | CPU_EBX;
    CPU_WORKCLOCK(2);
    cpu_rs_prepare_q(seg, addr);
    uint64_t old = cpu_vmemoryread_q(seg, addr);
    cpu_vmemorywrite_q(seg, addr, old == expected ? value : old);
    if (old == expected) CPU_FLAGL |= RS_ZF;
    else {
        CPU_FLAGL &= ~RS_ZF;
        CPU_EDX = (uint32_t)(old >> 32);
        CPU_EAX = (uint32_t)old;
    }
}

static uint32_t memory_modify(Modify *m, uint32_t addr)
{
    unsigned seg = CPU_INST_SEGREG_INDEX;
    if (m->kind == BIT_TEST) {
        uint32_t old = m->width == 4 ? cpu_vmemoryread_d(seg, addr) : cpu_vmemoryread_w(seg, addr);
        return modified(old, m);
    }
    if (m->width == 4) return cpu_vmemory_RMW_d(seg, addr, modified, m);
    if (m->width == 2) return cpu_vmemory_RMW_w(seg, addr, modified, m);
    return cpu_vmemory_RMW_b(seg, addr, modified, m);
}

void rs_rmw(const RSOp *op, unsigned b)
{
    unsigned wide = CPU_INST_OP32 ? 4 : 2;
    bool two = op->opcode == 0x0f;
    unsigned kind, w = (b & 1) ? wide : 1;
    unsigned clocks = 7;
    if (two) {
        switch (b) {
        case 0xc0: case 0xc1: kind = ADD_SWAP; break;
        case 0xb0: case 0xb1: kind = COMPARE_SWAP; break;
        case 0xc7: kind = COMPARE_SWAP; w = 8; break;
        case 0xba: kind = BIT_TEST; w = wide; clocks = 6; break;
        case 0xa3: case 0xab: case 0xb3: case 0xbb:
            kind = BIT_TEST + ((b >> 3) & 3);
            break;
        default: goto invalid;
        }
    } else {
        if (b <= 0x31 && (b & 7) <= 1) kind = b >> 3;
        else if (b >= 0x80 && b <= 0x83) kind = RS_ADD; // group 1
        else if (b == 0xf6 || b == 0xf7) kind = RS_NOT; // group 3
        else if (b == 0xfe || b == 0xff) kind = RS_INC; // groups 4 and 5
        else if (b == 0x86 || b == 0x87) { kind = SWAP; clocks = 5; }
        else goto invalid;
    }

    unsigned modrm = rs_octet(), reg = (modrm >> 3) & 7;
    bool memory = modrm < 0xc0;
    if (two && b == 0xba) {
        if (reg < 4) goto invalid;
        kind += reg - 4;
    } else if (!two && b >= 0x80 && b <= 0x83) {
        if (reg == 7) goto invalid;
        kind = reg;
    } else if (!two && (b == 0xfe || b == 0xff)) {
        if (reg > 1) goto invalid;
        kind = reg ? RS_DEC : RS_INC;
        clocks = 5;
    } else if (!two && (b == 0xf6 || b == 0xf7)) {
        if (reg != 2 && reg != 3) goto invalid;
        kind = reg == 2 ? RS_NOT : RS_NEG;
        if (kind == RS_NOT) clocks = 5;
    }
    if ((op->mode & RS_LOCK) && (!memory || kind == BIT_TEST)) goto invalid;
    if (w == 8) {
        if (!memory || reg != 1 || !(i386cpuid.cpu_feature & CPU_FEATURE_CX8)) goto invalid;
        compare_pair(rs_ea(modrm));
        return;
    }
    uint32_t addr = memory ? rs_ea(modrm) : 0;
    uint32_t v = rs_get(reg, w);
    if (kind >= BIT_TEST) {
        if (b == 0xba) v = rs_octet();
        else if (memory) {
            // Signed register indices address an array of words or
            // dwords. Divide only after clearing the low bits so that
            // negative indices round toward the preceding element.
            uint32_t bits = rs_sext(v, w) & ~(w * 8u - 1u);
            addr += (int32_t)bits / 8;
            if (!CPU_INST_AS32) addr &= 0xffff;
        }
        v = 1u << (v & (w * 8 - 1));
    } else if (!two && b >= 0x80 && b <= 0x83) {
        v = rs_octet();
        for (unsigned i = 1; i < w && b == 0x81; ++i) v |= (uint32_t)rs_octet() << (i * 8);
        if (b == 0x83) v = rs_sext(v, 1) & rs_mask(w);
    }
    CPU_WORKCLOCK((memory ? clocks : 2));
    Modify m = {kind, w, v, rs_get(RS_AX, w), {CPU_FLAGL, CPU_OV}};
    uint32_t old, next = 0;
    if (memory) old = memory_modify(&m, addr);
    else {
        old = rs_get(modrm & 7, w);
        next = modified(old, &m);
    }
    if (kind == ADD_SWAP || kind == SWAP) rs_put(reg, w, old);
    if (kind == COMPARE_SWAP && old != m.compare) rs_put(RS_AX, w, old);
    else if (!memory && kind != BIT_TEST) rs_put(modrm & 7, w, next);
    CPU_FLAGL = (uint8_t)m.flags.low;
    CPU_OV = m.flags.ov;
    return;
invalid:
    EXCEPTION(UD_EXCEPTION, 0);
}
