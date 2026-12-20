// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// PC-9821 execution engine. All external state stays in the existing
// machine's architectural register file, including at fault boundaries.
#include "machine.h"
#include "trace.h"
#include "runtime.h"

sigjmp_buf exec_1step_jmpbuf;

// Even two different mappings of the same physical page must see each
// other's writes. Compare host addresses, not segment or linear numbers.
static inline bool aliases(const uint8_t *p, unsigned w, const uint8_t *code, unsigned n)
{
    return (uintptr_t)p - (uintptr_t)code < n || (uintptr_t)code - (uintptr_t)p < w;
}

static bool stack(const RSOp *op, uint32_t next, const uint8_t *code, unsigned size, bool step)
{
    unsigned w = op->width, sw = CPU_STAT_SS32 ? 4 : 2;
    bool load = op->kind == RS_POP || op->kind == RS_RET;
    if (op->extra && CPU_STAT_PM) { rs_assist(op, step); return false; }
    bool call = op->kind == RS_CALL, ret = op->kind == RS_RET;
    uint32_t sp = rs_get(RS_SP, sw);
    if (!load) sp = (sp - w) & rs_mask(sw);
    uint8_t *p = rs_operand(RS_SS, sp, w, !load, false);
    if (!p || (op->kind == RS_POP && op->dst == RS_SP)) {
        rs_assist(op, step);
        return false;
    }
    if (load) {
        uint32_t v = rs_read(p, w);
        if (ret) {
            if (v > CPU_STAT_CS_LIMIT) { rs_assist(op, step); return false; }
            next = v;
        } else if (op->extra) {
            CPU_PREV_ESP = CPU_ESP;
            CPU_CLEAR_PREV_ESP();
            LOAD_SEGREG(op->extra - 1, (uint16_t)v);
        } else rs_put(op->dst, w, v);
        sp += w + (ret ? op->imm : 0);
    } else {
        uint32_t v;
        if (call) {
            v = next;
            next = (v + op->imm) & rs_mask(w);
            if (next > CPU_STAT_CS_LIMIT) { rs_assist(op, step); return false; }
        } else if (op->extra == RS_STACK_FLAGS) {
            v = w == 2 ? ((REAL_FLAGREG & ALL_FLAG) | 2) :
                         ((REAL_EFLAGREG & ~(RF_FLAG | VM_FLAG) & ALL_EFLAG) | 2);
        } else if (op->extra) v = CPU_REGS_SREG(op->extra - 1);
        else v = op->src == RS_IMM ? op->imm : rs_get(op->src, w);
        rs_write(p, w, v);
    }
    if (ret || call) {
        CPU_PREV_ESP = CPU_ESP;
        CPU_CLEAR_PREV_ESP();
    }
    rs_put(RS_SP, sw, sp);
    CPU_WORKCLOCK(op->cycles);
    CPU_EIP = next;
    return !(call || ret || (!load && aliases(p, w, code, size)));
}

static void branch(const RSOp *op, uint32_t next, RSFlags f)
{
    unsigned aw = op->mode & RS_AS32 ? 4 : 2;
    uint32_t cx = rs_get(RS_CX, aw);
    bool taken = true;
    if (op->kind == RS_JCC) taken = rs_condition(op->cc, f);
    if (op->kind == RS_JCXZ) taken = cx == 0;
    if (op->kind == RS_LOOP)
        taken = cx != 1 && (op->cc == 2 || !!(f.low & RS_ZF) == op->cc);
    CPU_EIP = next;
    CPU_WORKCLOCK((int)(taken ? rs_branch_cost(op) : op->cycles));
    if (taken) {
        uint32_t target = (next + op->imm) & rs_ip_mask(op->mode);
        if (target > CPU_STAT_CS_LIMIT) EXCEPTION(GP_EXCEPTION, 0);
        CPU_EIP = target;
    }
    if (op->kind == RS_LOOP) rs_put(RS_CX, aw, cx - 1);
}

static bool control(const RSOp *op, uint32_t next, const uint8_t *code, unsigned size, bool step)
{
    unsigned w = op->width, seg = op->extra;
    bool store = false;
    uint8_t *p = NULL;
    if (op->kind == RS_FLAG) {
        switch (op->opcode) {
        case 0xf5: CPU_FLAGL ^= RS_CF; break;
        case 0xf8: CPU_FLAGL &= ~RS_CF; break;
        case 0xf9: CPU_FLAGL |= RS_CF; break;
        case 0xfc: CPU_FLAG &= ~D_FLAG; break;
        case 0xfd: CPU_FLAG |= D_FLAG; break;
        case 0x9e: CPU_FLAGL = (CPU_AH & SZAPC_FLAG) | 2; break;
        case 0x9f: CPU_AH = (CPU_FLAGL & SZAPC_FLAG) | 2; break;
        }
    } else if (op->kind == RS_LFAR) {
        uint32_t linear = CPU_STAT_SREGBASE(op->seg) + rs_offset(op);
        if (CPU_STAT_PM || linear > CPU_MEMWRITEMAX - w - 2) goto slow;
        uint32_t value = rs_read(mem + linear, w);
        uint16_t selector = rs_read(mem + linear + w, 2);
        LOAD_SEGREG(seg, selector);
        rs_put(op->dst, w, value);
    } else {
        if (op->kind == RS_LSEG && CPU_STAT_PM) goto slow;
        store = op->dst == RS_MEM;
        if (rs_memory(op)) {
            p = rs_operand(op->seg, rs_offset(op), w, store, false);
            if (!p) goto slow;
        }
        if (op->kind == RS_SSEG) {
            uint16_t value = CPU_REGS_SREG(seg);
            if (store) rs_write(p, w, value);
            else rs_put(op->dst, w, value);
        } else {
            uint32_t v = p ? rs_read(p, w) : rs_get(op->src, w);
            if (op->kind == RS_INDIRECT) {
                CPU_WORKCLOCK(op->cycles);
                CPU_EIP = next;
                if (v > CPU_STAT_CS_LIMIT) EXCEPTION(GP_EXCEPTION, 0);
                CPU_EIP = v;
                return false;
            }
            LOAD_SEGREG(seg, (uint16_t)v);
        }
    }
    CPU_WORKCLOCK(op->cycles);
    CPU_EIP = next;
    return !(store && aliases(p, w, code, size));
slow:
    rs_assist(op, step);
    return false;
}

// Return true only if it is safe to continue in the same decoded block.
// A rejected data operand is retried by its original bus operation with
// no speculative access, no register writes and no double cycle charge.
static inline bool scalar(const RSOp *op, const uint8_t *code, unsigned size, bool step)
{
    unsigned k = op->kind, w = op->width;
    uint32_t next = (CPU_PREV_EIP + op->len) & rs_ip_mask(rs_defaults());
    rs_set_context(op, true);
    RSFlags f = { CPU_FLAGL, CPU_OV };
    if ((k >= RS_LSEG && k <= RS_FLAG) || k == RS_INDIRECT)
        return control(op, next, code, size, step);
    if (k >= RS_JMP) {
        branch(op, next, f);
        return false;
    }
    if (k >= RS_PUSH) return stack(op, next, code, size, step);

    unsigned src_width = rs_src_width(op);
    bool write = rs_stores(op);
    uint8_t *p = NULL;
    if (rs_memory(op)) {
        unsigned width = op->src == RS_MEM ? src_width : w;
        p = rs_operand(op->seg, rs_offset(op), width, write, write && k != RS_MOV && k != RS_SET);
        if (!p) {
            rs_assist(op, step);
            return false;
        }
    }
    CPU_WORKCLOCK(op->cycles);
    CPU_EIP = next;
    uint32_t a = 0, b = 0, r;
    if (k != RS_MOV && k != RS_SET && k != RS_MOVSX && k != RS_MOVZX && k != RS_LEA)
        a = op->dst == RS_MEM ? rs_read(p, w) : rs_get(op->dst, w);
    if (op->src < 8) b = rs_get(op->src, src_width);
    else if (op->src == RS_MEM) b = rs_read(p, src_width);
    else if (op->src == RS_IMM) b = op->imm;
    if (rs_is_shift(k)) {
        if (op->src == RS_CX) CPU_WORKCLOCK((int)(b & 31));
        r = rs_shift(op, a, b, &f);
    } else if (k == RS_LEA) r = rs_offset(op);
    else if (k == RS_XCHG) {
        rs_put(op->src, w, a);
        r = b;
    } else if (k == RS_MOVSX) r = rs_sext(b, src_width);
    else if (k == RS_CMOV) r = rs_condition(op->cc, f) ? b : a;
    else if (k == RS_SET) r = rs_condition(op->cc, f);
    else r = rs_alu(k, w, a, b, &f);
    CPU_FLAGL = (uint8_t)f.low;
    CPU_OV = f.ov;
    if (k == RS_CMP || k == RS_TEST) return true;
    if (write) {
        rs_write(p, w, r);
        return !aliases(p, w, code, size);
    }
    rs_put(op->dst, w, r);
    return true;
}

static RSBlock cache[4096];

static void translate(RSBlock *block, const uint8_t *code, unsigned size, uint32_t key, unsigned mode)
{
    block->tag = key;
    rs_decode_block(block, code, size, mode);
    rs_runtime.decoded++;
}

static void execute(bool step)
{
    const uint32_t pc = CPU_EIP;
    CPU_PREV_EIP = pc;
    unsigned available = 0;
    const uint8_t *code = rs_fetch_window(pc, &available);
    if (!code) { rs_runtime.boundary++; rs_boundary(step); return; }
    const uint32_t key = CS_BASE + pc;
    unsigned mode = rs_defaults();
    RSBlock *block = &cache[(key ^ (key >> 12)) & 4095];
    if (!block->count || key != block->tag || mode != block->mode ||
        block->size > available || memcmp(block->original, code, block->size)) {
        translate(block, code, available, key, mode);
        if (!block->count) { rs_boundary(step); return; }
    }
    if (!step && rs_runtime.jit && block->heat != UINT8_MAX) {
        if (block->heat < 8) block->heat++;
        else if (rs_native(block, code, pc)) return;
    }
    unsigned n = step ? 1 : block->count;
    for (unsigned i = 0; i < n; ++i) {
        CPU_PREV_EIP = CPU_EIP;
        const RSOp *op = &block->op[i];
        if (op->kind == RS_SERVICE) {
            unsigned delta = (CPU_EIP - pc) & rs_ip_mask(mode);
            if (!step && op->head == 1) {
                rs_set_context(op, false);
                rs_poll(code + delta, available - delta, delta);
            }
            rs_runtime.assists++;
            rs_assist(op, step);
            return;
        }
        rs_runtime.scalar++;
        if (!scalar(op, code, block->size, step) || CPU_REMCLOCK <= 0) return;
    }
}

// NP2kai's external interrupt, DMA, single-step and instruction-shadow
// interfaces use these entry names. No copy of its cpu.c is linked.
void exec_1step(void) { execute(true); }

void exec_allstep(void)
{
    do {
        execute(false);
    } while (CPU_REMCLOCK > 0);
}
