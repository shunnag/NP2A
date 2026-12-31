// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// PC-9821 execution engine. All external state stays in the existing
// machine's architectural register file, including at fault boundaries.
#include "machine.h"
#include "trace.h"
#include "cache.h"
#include "runtime.h"
#include "simd.h"
#include "rs_mp.h"
#include "pixel_loop.h"
#include <stdatomic.h>

sigjmp_buf exec_1step_jmpbuf;

// Keep the instruction pointer, ALU flags and ordinary clock charges
// local until an instruction can actually leave the block. VRAM wait
// states still go straight to the bus clock. A rejected access always
// resumes at the start of the current instruction, with no charge for it.
typedef struct {
    uint32_t pc;
    int cycles;
    RSFlags f;
    uint32_t restore;
} RSRun;

typedef enum { MORE, END, ASSIST, PROTECTION, DIVIDE, RESTORE, ENABLE, NEW_SS, IRETURN } Result;

static inline Result stack(RSRun *s, const RSOp *o, uint32_t next,
                           const uint8_t *code, unsigned size)
{
    unsigned w = o->width, sw = CPU_STAT_SS32 ? 4 : 2;
    unsigned k = o->kind;
    bool load = k == RS_POP || k == RS_RET || k == RS_POPF;
    if (o->extra == RS_STACK_FLAGS) {
        if (!rs_direct_flags()) return ASSIST;
    } else if (o->extra) {
        if (load && CPU_STAT_PM && !CPU_STAT_VM86) return ASSIST;
        if (w == 4 && rs_checked()) return ASSIST; // rs_selector32
    }
    uint32_t sp = rs_get(RS_SP, sw);
    if (!load) sp = (sp - w) & rs_mask(sw);
    if (k == RS_CALL && ((next + o->imm) & rs_mask(w)) > CPU_STAT_CS_LIMIT)
        return ASSIST;
    if (k == RS_RET && CPU_STAT_CS_LIMIT < rs_mask(w) && !CPU_STAT_PM &&
        SS_BASE + sp > CPU_MEMWRITEMAX - w) return ASSIST;
    uint8_t *p = rs_operand(RS_SS, sp, w, !load, false);
    if (!p) return ASSIST;
    Result status = MORE;
    if (load) {
        uint32_t v = rs_read(p, w);
        if (k == RS_RET) {
            if (v > CPU_STAT_CS_LIMIT) return ASSIST;
            next = v;
            status = END;
        } else if (k == RS_POPF) {
            s->restore = v;
            status = RESTORE;
        } else if (o->extra) {
            LOAD_SEGREG(o->extra - 1, (uint16_t)v);
        } else if (o->dst == RS_SP) {
            rs_put(RS_SP, w, v);
            s->pc = next;
            return MORE;
        } else rs_put(o->dst, w, v);
        sp += w + (k == RS_RET ? o->imm : 0);
    } else {
        uint32_t v;
        if (k == RS_CALL) {
            v = next;
            next = (next + o->imm) & rs_mask(w);
            status = END;
        } else if (o->extra == RS_STACK_FLAGS) {
            v = (CPU_EFLAG & ~((uint32_t)O_FLAG | 255u)) | s->f.low | (s->f.ov ? O_FLAG : 0);
            v = (v & (w == 2 ? ALL_FLAG : (ALL_EFLAG & ~(RF_FLAG | VM_FLAG)))) | 2;
        } else if (o->extra) v = CPU_REGS_SREG(o->extra - 1);
        else v = o->src == RS_IMM ? o->imm : rs_get(o->src, w);
        rs_write(p, w, v);
        if (rs_aliases(p, w, code, size)) status = END;
    }
    if (k == RS_RET || k == RS_CALL || (load && o->extra)) {
        CPU_PREV_ESP = CPU_ESP;
        CPU_CLEAR_PREV_ESP();
    }
    rs_put(RS_SP, sw, sp);
    s->pc = next;
    return status;
}

// Real-mode INT imm8. The IVT is live data, never a translation-time
// constant. Probe both spans before changing SP or touching the stack.
// The 386 and later presets have different latch orders for overlapping
// frames. Leave that case, debug delivery and all non-RAM paths to the
// machine, as well as every gate in protected mode (including V86).
static inline Result software_interrupt(RSRun *s, const RSOp *o, uint32_t next)
{
    if (!rs_runtime.jit || CPU_STAT_PM || CPU_STAT_SS32 ||
        !rs_direct_interrupts() || CPU_SP < 6) return ASSIST;
    uint32_t index = o->imm * 4, address = CPU_IDTR_BASE + index;
    uint32_t sp = CPU_SP - 6, frame = SS_BASE + sp;
    if (index + 3 > CPU_IDTR_LIMIT || address > CPU_MEMWRITEMAX - 4 ||
        frame > CPU_MEMWRITEMAX - 6 || !rs_real_span(RS_SS, sp, 6) ||
        rs_aliases(mem + frame, 6, mem + address, 4)) return ASSIST;
    uint32_t target = rs_read(mem + address, 4);
    CPU_SET_PREV_ESP();
    rs_save_interrupt(frame, (uint16_t)next, CPU_FLAG, s->f);
    CPU_SP = (uint16_t)sp;
    CPU_EFLAG &= ~(T_FLAG | I_FLAG | AC_FLAG | RF_FLAG);
    LOAD_SEGREG(RS_CS, (uint16_t)(target >> 16));
    CPU_CLEAR_PREV_ESP();
    s->pc = (uint16_t)target;
    return END;
}

// IRET in real mode or a normal V86 DOS interrupt handler. Read the
// complete frame from ordinary RAM before touching SP, CS or EFLAGS.
// Privilege transitions, VME, bad offsets, split mappings and 16-bit
// stack wraps need the full fault/descriptor path.
static inline Result iret(RSRun *s, unsigned w)
{
    bool vm = CPU_STAT_PM;
    if (vm && (!CPU_STAT_VM86 || CPU_STAT_IOPL != CPU_IOPL3 ||
               !SEG_IS_PRESENT(&CPU_SS_DESC) || SEG_IS_SYSTEM(&CPU_SS_DESC) ||
               SEG_IS_CODE(&CPU_SS_DESC) || !SEG_IS_WRITABLE_DATA(&CPU_SS_DESC))) return ASSIST;
    unsigned sw = CPU_STAT_SS32 ? 4 : 2;
    uint32_t sp = rs_get(RS_SP, sw);
    if (sp > rs_mask(sw) - (3 * w - 1) ||
        (!vm && SS_BASE + sp > CPU_MEMWRITEMAX - 3 * w)) return ASSIST;
    const uint8_t *p = rs_operand(RS_SS, sp, 3 * w, false, false);
    if (!p) return ASSIST;
    uint32_t ip = rs_read(p, w);
    if (ip > 0xffff) return ASSIST;
    uint16_t cs = rs_read(p + w, 2);
    s->restore = rs_read(p + 2 * w, w);
    s->pc = ip;
    if (!vm) {
        CPU_PREV_ESP = CPU_ESP;
        CPU_CLEAR_PREV_ESP();
    }
    rs_put(RS_SP, sw, sp + 3 * w);
    LOAD_SEGREG(RS_CS, cs);
    return IRETURN;
}

static inline Result branch(RSRun *s, const RSOp *o, uint32_t next)
{
    unsigned aw = o->mode & RS_AS32 ? 4 : 2;
    uint32_t cx = rs_get(RS_CX, aw);
    bool taken = rs_take(o, s->f, cx);
    s->pc = next;
    if (taken) {
        s->cycles += (int)rs_branch_cost(o) - o->cycles;
        uint32_t target = (next + o->imm) & rs_ip_mask(o->mode);
        if (target > CPU_STAT_CS_LIMIT) return PROTECTION;
        s->pc = target;
    }
    if (o->kind == RS_LOOP) rs_put(RS_CX, aw, cx - 1);
    // A short forward Jcc can be followed by a decoded fallthrough.
    // Its successor has already passed all block and alias guards.
    return taken ? END : MORE;
}

static inline Result control(RSRun *s, const RSOp *o, uint32_t next,
                             const uint8_t *code, unsigned size)
{
    unsigned w = o->width, seg = o->extra;
    bool store = false;
    uint8_t *p = NULL;
    if (o->kind == RS_FLAG) {
        switch (o->opcode) {
        case 0xf5: s->f.low ^= RS_CF; break;
        case 0xf8: s->f.low &= ~RS_CF; break;
        case 0xf9: s->f.low |= RS_CF; break;
        case 0xfa: case 0xfb:
            if (!rs_can_set_if()) return ASSIST;
            rs_set_if(o->opcode == 0xfb);
            if (o->opcode == 0xfb) {
                s->pc = next;
                return ENABLE;
            }
            break;
        case 0xfc: CPU_FLAG &= ~D_FLAG; break;
        case 0xfd: CPU_FLAG |= D_FLAG; break;
        case 0x9e: s->f.low = (CPU_AH & SZAPC_FLAG) | 2; break;
        case 0x9f: CPU_AH = (s->f.low & SZAPC_FLAG) | 2; break;
        }
    } else if (o->kind == RS_LFAR) {
        if (CPU_STAT_PM && !CPU_STAT_VM86) return ASSIST;
        uint32_t offset = rs_offset(o);
        if (!CPU_STAT_PM && CPU_STAT_SREGBASE(o->seg) + offset > CPU_MEMWRITEMAX - w - 2)
            return ASSIST;
        if ((o->mode & (RS_386 | RS_AS32)) == RS_386 && offset + w > UINT16_MAX)
            return ASSIST;
        p = rs_operand(o->seg, offset, w + 2, false, false);
        if (!p) return ASSIST;
        uint32_t value = rs_read(p, w);
        uint16_t selector = rs_read(p + w, 2);
        LOAD_SEGREG(seg, selector);
        rs_put(o->dst, w, value);
    } else {
        if (o->kind == RS_LSEG && CPU_STAT_PM && !CPU_STAT_VM86) return ASSIST;
        store = o->dst == RS_MEM;
        if (rs_memory(o)) {
            p = rs_operand(o->seg, rs_offset(o), w, store, false);
            if (!p) return ASSIST;
        }
        if (o->kind == RS_SSEG) {
            uint16_t value = CPU_REGS_SREG(seg);
            if (store) rs_write(p, w, value);
            else rs_put(o->dst, w, value);
        } else {
            uint32_t v = p ? rs_read(p, w) : rs_get(o->src, w);
            if (o->kind == RS_INDIRECT) {
                s->pc = next;
                if (v > CPU_STAT_CS_LIMIT) return PROTECTION;
                s->pc = v;
                return END;
            }
            LOAD_SEGREG(seg, (uint16_t)v);
            if (seg == RS_SS) {
                s->pc = next;
                return NEW_SS;
            }
        }
    }
    s->pc = next;
    return store && rs_aliases(p, w, code, size) ? END : MORE;
}

static inline Result wide_alu(const RSOp *o, uint32_t src, RSFlags *f)
{
    unsigned w = o->width;
    uint32_t lo = rs_get(RS_AX, w), hi = w == 1 ? CPU_AH : rs_get(RS_DX, w);
    if (o->mode & RS_386) {
        if (!rs_386_wide(w, o->extra, src, f)) return DIVIDE;
        return MORE;
    }
    if (o->extra < 6) {
        uint64_t product = rs_product(w, o->extra & 1, lo, src, f);
        lo = (uint32_t)product;
        hi = (uint32_t)(product >> (w * 8));
    } else {
        if (!rs_divide(w, o->extra & 1, hi, lo, src, &lo, &hi)) return DIVIDE;
        if (i386cpuid.cpu_family == 4) f->low ^= RS_AF;
    }
    rs_put(RS_AX, w, lo);
    if (w == 1) CPU_AH = (uint8_t)hi;
    else rs_put(RS_DX, w, hi);
    return MORE;
}

// A plain MOV takes a single source, never reads its destination and
// leaves the arithmetic flags untouched. Keep access checks before
// retirement and stop after a write to any byte in the decoded block.
static inline Result move_value(RSRun *s, const RSOp *o, uint32_t next,
                                const uint8_t *code, unsigned size, unsigned w)
{
    bool store = o->dst == RS_MEM;
    uint8_t *addr = NULL;
    if (rs_memory(o)) {
        addr = rs_operand(o->seg, rs_offset(o), w, store, false);
        if (!addr) return ASSIST;
    }
    uint32_t value = o->src < 8 ? rs_get(o->src, w) :
                     o->src == RS_MEM ? rs_read(addr, w) : o->imm;
    s->pc = next;
    if (store) {
        rs_write(addr, w, value);
        return rs_aliases(addr, w, code, size) ? END : MORE;
    }
    rs_put(o->dst, w, value);
    return MORE;
}

static inline Result scalar(RSRun *s, const RSOp *o, uint32_t next,
                            const uint8_t *code, unsigned size)
{
    unsigned k = o->kind, w = o->width;
    if (rs_locked(o)) {
        // Also execute the successful or partial iteration of a wait.
        // Only the bus owner reaches this point. The portable engine
        // keeps the full ModR/M + permission + RMW path as an oracle.
        if (!rs_runtime.jit || !CPU_STAT_PM || CPU_STAT_VM86 ||
            CPU_STAT_BP || CPU_STAT_BP_EVENT || CPU_TRAP) return ASSIST;
        uint32_t offset = rs_offset(o), last;
        uint32_t addr = CPU_STAT_SREGBASE(o->seg) + offset;
        if (!rs_segment_span(o->seg, true, offset, w, &last) ||
            (addr & CPU_PAGE_MASK) > CPU_PAGE_SIZE - w ||
            (w == 1 && (addr & CPU_PAGE_MASK) == 0x457)) return ASSIST;
        uint8_t *p = cpu_rep_page(addr, true);
        if (!p) return ASSIST;
        atomic_thread_fence(memory_order_seq_cst);
        uint32_t old = rs_read(p, w);
        if (k == RS_XCHG) {
            rs_write(p, w, rs_get(o->src, w));
            rs_put(o->src, w, old);
        } else {
            uint32_t v = o->src < 8 ? rs_get(o->src, w) : o->imm;
            rs_write(p, w, rs_alu(k, w, old, v, &s->f));
        }
        atomic_thread_fence(memory_order_seq_cst);
        s->pc = next;
        return rs_aliases(p, w, code, size) ? END : MORE;
    }
    if (k == RS_MOV) return move_value(s, o, next, code, size, w);
    if (k == RS_COUNTER) {
        if (!rs_runtime.jit || !rs_modern() || CPU_REMCLOCK > CPU_BASECLOCK ||
            ((CPU_CR4 & CPU_CR4_TSD) && CPU_STAT_PM && (CPU_STAT_VM86 || CPU_STAT_CPL)))
            return ASSIST;
        // rs_mp_tsc() includes retired blocks, but not the clocks held
        // locally by this scalar block. Read before charging RDTSC.
        uint64_t t = rs_mp_tsc() + s->cycles;
        CPU_EAX = (uint32_t)t;
        CPU_EDX = (uint32_t)(t >> 32);
        s->pc = next;
        return MORE;
    }
    if (k == RS_EMMS) {
        // Leave feature checks and the #UD / #NM order to the native
        // library whenever the guest cannot execute the instruction.
        if (!rs_runtime.jit || !rs_xmm_context() || !rs_simd_ready(8)) return ASSIST;
        rs_empty_mmx();
        s->pc = next;
        return END;
    }
    if (k == RS_NOP) {
        if (o->opcode == 0x90 && !rs_padding_safe(s->pc, 1)) return ASSIST;
        s->pc = next;
        return MORE;
    }
    if (k == RS_INT) return software_interrupt(s, o, next);
    if (k == RS_IRET) {
        if (CPU_STAT_PM && !CPU_STAT_VM86)
            return rs_kernel_transfer(o, &s->pc, &s->restore) ? IRETURN : ASSIST;
        return iret(s, w);
    }
    if (k == RS_READ_CR || k == RS_WRITE_CR) {
        if (CPU_STAT_PM && (CPU_STAT_VM86 || CPU_STAT_CPL)) return ASSIST;
        s->pc = next;
        if (k == RS_READ_CR) {
            CPU_REGS_DWORD(o->dst) = !o->extra ? CPU_CR0 : o->extra == 2 ? CPU_CR2 : CPU_CR3;
            return MORE;
        }
        // Changing CR3 may change the mapping of the next byte of code.
        if (o->extra == 3) set_cr3(CPU_REGS_DWORD(o->src));
        else CPU_CR2 = CPU_REGS_DWORD(o->src);
        return END;
    }
    if (k == RS_INVLPG) {
        // Only compute a linear address. Do not walk, read the operand
        // or set accessed/dirty bits. For a fault, let the full handler
        // apply the original priority and flags at the original EIP.
        if (!CPU_STAT_PM || CPU_STAT_VM86 || CPU_STAT_CPL) return ASSIST;
        const descriptor_t *seg = &CPU_STAT_SREG(o->seg);
        uint32_t offset = rs_offset(o);
        if (!SEG_IS_VALID(seg) || SEG_IS_EXPANDDOWN_DATA(seg) ||
            offset > seg->u.seg.limit) return ASSIST;
        tlb_flush_page(seg->u.seg.segbase + offset);
        s->pc = next;
        return END;
    }
    if (k == RS_FRAME) {
        RSFrameStore store = {0};
        if (!rs_frame(o, &next, &store)) return ASSIST;
        s->pc = next;
        // Calls and far transfers always end the decode. For an ordinary
        // stack operation, the next instruction can already have changed.
        return store.size && rs_aliases(store.address, store.size, code, size) ? END : MORE;
    }
    if (k == RS_XMM_DIRECT || (k == RS_PACK && rs_xmm_encoding(o->cc))) {
        uint8_t *stored = NULL;
        if (!rs_xmm_decoded(o, &stored)) return ASSIST;
        s->pc = next;
        return stored && rs_aliases(stored, w, code, size) ? END : MORE;
    }
    if (k == RS_PACK) {
        if (!rs_simd_ready(w) || !rs_extensions(rs_vector_extension(o->cc))) return ASSIST;
        uint8_t *addr = NULL;
        if (rs_memory(o)) {
            uint32_t offset = rs_offset(o);
            if (rs_modern() && rs_xmm_aligned(o) &&
                ((CPU_STAT_SREGBASE(o->seg) + offset) & 15)) return ASSIST;
            if (!CPU_STAT_PM && CPU_STAT_SREGBASE(o->seg) + offset > CPU_MEMWRITEMAX - w)
                return ASSIST;
            addr = rs_operand(o->seg, offset, w, rs_stores(o), false);
            if (!addr) return ASSIST;
        }
        rs_simd_step(o, addr);
        s->pc = next;
        return rs_stores(o) && rs_aliases(addr, w, code, size) ? END : MORE;
    }
    if (k == RS_X87) {
        uint8_t *stored = NULL;
        if (!rs_x87(o, s->pc, &stored)) return ASSIST;
        s->pc = next;
        return stored && rs_aliases(stored, w, code, size) ? END : MORE;
    }
    if (k >= RS_PUSH) {
        if ((k >= RS_LSEG && k <= RS_FLAG) || k == RS_INDIRECT)
            return control(s, o, next, code, size);
        if (k >= RS_JMP) return branch(s, o, next);
        return stack(s, o, next, code, size);
    }
    unsigned sw = rs_src_width(o);
    bool write = rs_stores(o);
    uint8_t *p = NULL;
    if (rs_memory(o)) {
        unsigned width = o->src == RS_MEM ? sw : w;
        p = rs_operand(o->seg, rs_offset(o), width, write, write && k != RS_SET);
        if (!p) return ASSIST;
    }
    s->pc = next;
    uint32_t a = 0, b = 0, r;
    if (k == RS_IMUL && o->opcode != 0x0f) a = o->imm;
    else if (k != RS_SET && k != RS_MOVSX && k != RS_MOVZX && k != RS_LEA
             && k != RS_WIDE && k != RS_SIGN)
        a = o->dst == RS_MEM ? rs_read(p, w) : rs_get(o->dst, w);
    if (o->src < 8) b = rs_get(o->src, sw);
    else if (o->src == RS_MEM) b = rs_read(p, sw);
    else if (o->src == RS_IMM) b = o->imm;
    if (k == RS_WIDE) return wide_alu(o, b, &s->f);
    if (k == RS_SIGN) r = 0u - !!(b & rs_sign(w));
    else if (rs_is_shift(k)) {
        if (o->src == RS_CX) s->cycles += b & 31;
        r = rs_shift(o, a, b, &s->f);
    } else if (k == RS_LEA) r = rs_offset(o);
    else if (k == RS_XCHG) {
        rs_put(o->src, w, a);
        r = b;
    } else if (k == RS_MOVSX) r = rs_sext(b, sw);
    else if (k == RS_CMOV) r = rs_condition(o->cc, s->f) ? b : a;
    else if (k == RS_SET) r = rs_condition(o->cc, s->f);
    else if (k == RS_IMUL && (o->mode & RS_386)) r = rs_imul_386(o->opcode, w, a, b, &s->f);
    else r = rs_alu(k, w, a, b, &s->f);
    if (k == RS_CMP || k == RS_TEST) return MORE;
    if (write) {
        rs_write(p, w, r);
        return rs_aliases(p, w, code, size) ? END : MORE;
    }
    rs_put(o->dst, w, r);
    return MORE;
}

RSBlock rs_blocks[RS_ENTRIES];
RSBlock rs_victims[RS_VICTIMS];
bool rs_issue;

void rs_issue_select(bool enable)
{
    enable = enable && rs_modern();
    if (enable == rs_issue) return;
    rs_issue = enable;
    // No persisted guest pointers or CPU state. Instructions, links,
    // idle tails and graph edges must all use the new cost together.
    memset(rs_blocks, 0, sizeof(rs_blocks));
    memset(rs_victims, 0, sizeof(rs_victims));
    rs_clear_suffixes();
    rs_clear_regions();
}

static RSBlock *translate(RSBlock *block, const uint8_t *code, unsigned size, uint32_t key, unsigned mode)
{
    RSBlock *hit = rs_recover(block, code, size, key, mode);
    if (hit) return hit;
    block->tag = key;
    rs_decode_profile(block, code, size, mode, rs_issue);
    rs_runtime.decoded++;
    return block;
}

// A paged OS visits many one-time startup paths on both processors.
// Wait longer before paying for an executable fragment in this case.
// A loop back to the first byte amortizes compilation on its next lap.
// Keep the original latency for those loops and for all other backends.
static inline bool warming_up(const RSBlock *b)
{
    if (b->heat < 8) return true;
    if (b->heat >= 12 || b->plan.native || rs_mp_count < 2 ||
        !CPU_STAT_PAGING || rs_runtime.mode != RS_AUTO ||
        b->mode != (RS_OP32 | RS_AS32)) return false;
    const RSOp *last = &b->op[b->count - 1];
    return last->kind < RS_JMP || last->kind > RS_JCXZ || last->imm + b->size != 0;
}

static RSShadow execute_block(bool step)
{
    const uint32_t pc = CPU_EIP;
    CPU_PREV_EIP = pc;
    // Consume the RF restored by IRETD or a pending REP restart.
    if (CPU_EFLAG & RF_FLAG) CPU_EFLAG &= ~RF_FLAG;
    unsigned available = 0;
    const uint8_t *code = rs_fetch_window(pc, &available);
    // A single byte may be a complete 32-bit-mode instruction, such
    // as POP ESI after a linked x87 prefix. Charge the same issue cost
    // whether the previous block retired it or stopped just before it.
    // A lone prefix still goes through rs_boundary after decode below.
    const bool bus_tail = available == 1 && (!rs_issue || rs_defaults() != (RS_OP32 | RS_AS32));
    if (!code && available && !bus_tail && CPU_STAT_PM && CPU_STAT_PAGING) {
        // This is the next architectural byte, after the segment check,
        // never a speculative link. A page walk can deliver a precise
        // fault or touch the guest page tables. Reuse the translation
        // only for ordinary memory. Device reads must happen once.
        CPU_EIPMASK = rs_sequential_mask(rs_defaults());
        CPU_STATSAVE.cpu_inst = CPU_STATSAVE.cpu_inst_default;
        uint32_t phys = laddr2paddr(CS_BASE + pc, CPU_PAGE_READ_CODE | CPU_STAT_USER_MODE);
        RS_INLINE_CODE_PAGE code = cpu_rs_page(CS_BASE + pc, CPU_PAGE_READ_CODE);
        if (!code) {
            rs_runtime.boundary++;
            return rs_boundary(step, cpu_memoryread_codefetch(phys));
        }
    }
    if (!code || bus_tail) {
        rs_runtime.boundary++;
        return rs_boundary(step, code ? *code : -1);
    }
    const uint32_t key = CS_BASE + pc;
    unsigned mode = rs_defaults() | (rs_386() ? RS_386 : 0);
    RSBlock *block = rs_slot(key);
    if (!block->count || key != block->tag || mode != block->mode ||
        block->size > available || !rs_same(block, code)) {
        block = translate(block, code, available, key, mode);
        if (!block->count) return rs_boundary(step, *code);
    }
    if (!step && block->count == 6 && block->op[0].opcode == 0x8b &&
        rs_runtime.jit && pixel_loop(block, pc)) return RS_NO_SHADOW;
    if (!step && block->count == 4 && rs_runtime.jit) {
        if (rs_locked(&block->op[1]) && rs_spin(block, pc, code)) return RS_NO_SHADOW;
        if ((rs_locked(&block->op[0]) || block->op[0].kind == RS_COUNTER) &&
            rs_wait(block, pc, code)) return RS_NO_SHADOW;
    }
    if (!step && (block->op[0].kind == RS_X87 ||
                  (block->op[0].kind == RS_MOV && block->count > 2 && block->op[1].kind == RS_X87)) &&
        rs_x87_loop(block->op, block->count, pc, code, block->size)) return RS_NO_SHADOW;
    if (!step && rs_runtime.jit && block->heat != UINT8_MAX) {
        if (warming_up(block)) block->heat++;
        else if ((!block->padding || rs_padding_safe(pc, block->size)) &&
                 rs_native(block, code, pc)) return RS_NO_SHADOW;
    }
    unsigned n = step ? 1 : block->count;
    RSRun run = {pc, 0, { CPU_FLAGL, CPU_OV }, 0};
    unsigned mask = rs_sequential_mask(mode);
    bool enabled = false;
    for (unsigned i = 0; i < n; ++i) {
        uint32_t prev = run.pc;
        const RSOp *op = &block->op[i];
        bool implicit = op->kind == RS_CURSOR;
        Result status;
        // Keep plain DWORD moves in program order. The shared scalar
        // operation still checks each mapping and stops on code writes.
        if (op->kind == RS_MOV && op->width == 4 && !rs_locked(op) && rs_runtime.jit) {
            for (;;) {
                status = move_value(&run, op, (prev + op->len) & mask, code, block->size, 4);
                if (status == ASSIST) goto retire;
                run.cycles += op->cycles;
                if (status != MORE || run.cycles >= CPU_REMCLOCK || i + 1 == n) goto retire;
                if (op[1].kind != RS_MOV || op[1].width != 4 || rs_locked(op + 1)) break;
                ++i;
                ++op;
                prev = run.pc;
            }
            continue;
        }
        if ((op->kind == RS_X87 || (op->kind == RS_PACK && rs_runtime.afp &&
             rs_fp_arithmetic(op->cc))) && i + 1 < n && op[1].kind == op->kind && rs_runtime.jit) {
            RSFloatRun batch = {.next = prev, .clocks = run.cycles};
            unsigned done = op->kind == RS_X87 ?
                rs_x87_series(op, n - i, &batch, code, block->size) :
                rs_xmm_series(op, n - i, &batch, mask);
            if (done) {
                i += done - 1;
                op = &block->op[i];
                run.pc = batch.next;
                run.cycles = batch.clocks;
                if (!batch.stop && run.cycles < CPU_REMCLOCK && i + 1 < n) continue;
                prev = batch.previous;
                status = batch.stop ? END : MORE;
                goto retire;
            }
        }
        status = op->kind >= RS_STRING || implicit ? ASSIST :
                 scalar(&run, op, (prev + op->len) & mask, code, block->size);
        if (status != ASSIST) run.cycles += op->cycles;
        if (status == MORE && run.cycles < CPU_REMCLOCK && i + 1 < n) continue;
        // Retire a previously decoded register save or MOV SP in the
        // interrupt shadow. The shortened block can take exactly one
        // more step. A rejected access restarts at that successor.
        if ((status == ENABLE || status == NEW_SS) && i + 1 < n && !CPU_TRAP) {
            const RSOp *tail = op + 1;
            if (tail->kind == RS_PUSH || (tail->kind == RS_POP && !tail->extra) ||
                (tail->kind == RS_MOV && !rs_memory(tail)) ||
                (tail->kind == RS_FLAG && tail->opcode >= 0xfc)) {
                enabled = status == ENABLE;
                n = i + 2;
                continue;
            }
        }
retire:
        rs_runtime.scalar += i + (status != ASSIST);
        CPU_PREV_EIP = prev;
        CPU_EIP = run.pc;
        CPU_WORKCLOCK(run.cycles);
        CPU_FLAGL = (uint8_t)run.f.low;
        CPU_OV = run.f.ov;
        if (status == ASSIST) {
            if (!step && (op->kind >= RS_STRING || implicit) && op->head == 1) {
                unsigned delta = (prev - pc) & mask;
                rs_set_context(op, false);
                rs_poll(code + delta, available - delta, delta);
            }
            if (op->kind == RS_IO) {
                unsigned delta = (prev - pc) & mask;
                rs_runtime.scalar++;
                CPU_EIP = (prev + op->len) & mask;
                rs_set_context(op, false);
                rs_port(op, code + delta, step ? 0 : available - delta);
                if (enabled) IRQCHECKTERM();
            } else if (op->kind == RS_STRING || implicit) {
                rs_runtime.scalar++;
                CPU_EIP = (prev + op->len) & mask;
                rs_set_context(op, false);
                rs_string(op->opcode, step);
            } else {
                rs_runtime.assists++;
                RSShadow after = rs_assist(op, step);
                if (enabled) IRQCHECKTERM();
                return after;
            }
        } else {
            rs_set_context(op, true);
            if (enabled) IRQCHECKTERM();
            if (status == NEW_SS) return RS_AFTER_SS;
            if (status == ENABLE) return RS_AFTER_STI;
            const bool restore = step && CPU_TRAP && (status == IRETURN || status == RESTORE);
            if (status == IRETURN) {
                uint32_t bits = CPU_STAT_PM ? RF_FLAG : IOPL_FLAG | (op->width == 4 ? RF_FLAG : 0);
                if (CPU_STAT_PM && !CPU_STAT_VM86)
                    bits |= IOPL_FLAG | VM_FLAG | VIF_FLAG | VIP_FLAG;
                set_eflags(run.restore, I_FLAG | bits);
                IRQCHECKTERM();
            }
            if (status == RESTORE) rs_finish_popf(op->width, run.restore);
            if (restore && !CPU_TRAP) CPU_STAT_BP_EVENT |= CPU_STAT_BP_EVENT_STEP;
            if (status == DIVIDE) { EXCEPTION(DE_EXCEPTION, 0); }
            if (status == PROTECTION) { EXCEPTION(GP_EXCEPTION, 0); }
        }
        break;
    }
    return RS_NO_SHADOW;
}

static void follow_shadow(RSShadow after)
{
    // No recursion, including when SS is loaded on a page boundary.
    // Intel guarantees only the first delay of a sequence. Keep short
    // chains compatible with the traditional CPU presets, but always
    // let the board regain control of an endless stream.
    unsigned left = rs_modern() ? 1 : 32;
    bool enabled = false;
    do {
        if (after == RS_AFTER_STI && CPU_STAT_BP) {
            extern void np2a_check_code_breakpoint(void);
            np2a_check_code_breakpoint();
        }
        enabled |= after == RS_AFTER_STI;
        after = execute_block(true);
    } while (after != RS_NO_SHADOW && --left);
    // A successor setting TF does not itself earn a debug trap.
    if (enabled || after == RS_AFTER_STI) IRQCHECKTERM();
}

// NP2kai's external interrupt, DMA, single-step and instruction-shadow
// interfaces use these entry names. No copy of its cpu.c is linked.
void exec_1step(void)
{
    bool armed = CPU_TRAP;
    RSShadow after = execute_block(true);
    if (after == RS_NO_SHADOW) return;
    // STI only blocks external maskable interrupts. Loading SS defers
    // a debug trap as well. The board reports it after the successor.
    if (armed) {
        if (after == RS_AFTER_SS) (void)execute_block(true);
        return;
    }
    follow_shadow(after);
}

void exec_allstep(void)
{
    do {
        RSShadow after = execute_block(false);
        if (after != RS_NO_SHADOW) follow_shadow(after);
    } while (CPU_REMCLOCK > 0);
}
