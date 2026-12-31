// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "machine.h"
#include "region_edge.h"
#include "runtime.h"
#include "cache.h"
#include "rs_mp.h"
#include "boost.h"
#include "simd.h"

_Static_assert(CPU_MEMWRITEMAX == RS_LOW_SIZE, "revisit the direct conventional RAM aperture");
_Static_assert(CPU_SEGREG_NUM == 6, "check the real-mode frame");

extern const void * MEMCALL cpu_rs_data_tlb(void);
extern const void * MEMCALL cpu_rs_user_map(void);
extern const unsigned int * MEMCALL memp_rs_banks(unsigned int *count);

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
    return cpu_rs_data_tlb();
}

// No linked fragment changes CPL, CR0, CR3 or SS. Choose a single
// permission regime for the entire chain, rechecking on every entry.
// A different address space, CPU or WP policy can reuse the generated
// code only if all these preconditions and the live page guards hold.
RSPath rs_path(void)
{
    if (!CPU_STAT_PM) return RS_REAL;
    if (CPU_STAT_VM86) return CPU_STAT_PAGING ? RS_V86 : RS_NO_CHAIN;
    if (!CPU_STAT_PAGING) return RS_FLAT;
    if (CPU_STAT_USER_MODE) return RS_USER;
    return CPU_STAT_WP ? RS_SUPER_WP : RS_SUPER;
}

static const void *flat_pages(RSPath path)
{
    if (path == RS_USER) return cpu_rs_user_map();
    if (path == RS_FLAT) return (CPU_ADRSMASK & 0xfffff) == 0xfffff ? mem : NULL;
    return cpu_rs_data_tlb();
}

// Only the unchecked legacy presets wrap the fetch between the last
// opcode byte and its operands. The code is not a contiguous window:
// validate both bytes against live RAM, even on a direct cache hit.
// This cache is local to the CPU dispatch thread, never a worker.
static const RSOp *wrapped_pair(RSChain *x, RSFlags *flags, uint32_t *pc)
{
    static struct { uint16_t bytes; RSOp op; } cache[128];
    const uint8_t *p = mem + CS_BASE;
    uint8_t bytes[] = {p[0xffff], p[0]};
    unsigned key = bytes[0] | (bytes[1] << 8);
    unsigned slot = (key ^ (key >> 7)) & 127;
    RSOp *o = &cache[slot].op;
    if (cache[slot].bytes != key || !o->len) {
        cache[slot].bytes = key;
        o->len = 0;
        rs_decode(o, bytes, 2, 0);
    }
    if (o->len != 2 || o->head != 1 || rs_memory(o)) return NULL;
    RSEdge state = {.pc = 0xffff, .flags = *flags};
    if (!rs_edge_op(o, x, &state, NULL)) return NULL;
    *flags = state.flags;
    *pc = (uint16_t)state.pc;
    return o;
}

#if defined(__clang__)
__attribute__((no_sanitize("function")))
#endif
static inline __attribute__((always_inline)) bool run_path(RSBlock *b, uint32_t pc, const uint8_t *code, RSPath path)
{
    unsigned mode = b->mode;
    bool flat = path >= RS_FLAT;
    uint32_t mask = flat ? UINT32_MAX : UINT16_MAX;
    uint32_t advance = path == RS_REAL && rs_checked() ? UINT32_MAX : mask;
    if (rs_path() != path || (b->plan.requires_if && !rs_can_set_if()) ||
        (!flat && (CPU_STAT_SS32 || CPU_STAT_CS_LIMIT < 0xffff)))
        return false;
    RSChain x;
    RSFrame *s = &x.frame;
    memcpy(s->r, CPU_STATSAVE.cpu_regs.reg, sizeof(s->r));
    bool scalable = rs_boost_scalable(rs_paged_path(path), path == RS_USER);
    bool boost = rs_boost.shift && scalable;
    int32_t budget = boost ? rs_boost_budget(rs_mp_id, CPU_REMCLOCK) : CPU_REMCLOCK;
    s->budget = budget;
    RSFlags f = {CPU_FLAGL, CPU_OV};
    // DS and SS warm independently after interrupt return. Recheck
    // every link and region against the exact access rights needed.
    if (flat && (CS_BASE || CPU_STAT_CS_LIMIT != UINT32_MAX ||
        CPU_STAT_USER_MODE != (CPU_STAT_CPL == 3 ? CPU_PAGE_USER_MODE : 0))) return false;
    x.ram = flat ? flat_pages(path) : path == RS_V86 ? v86_pages() : mem;
    if (!flat && !x.ram) return false;
    x.blocked = !x.ram ? RS_ALL_DATA : flat ? rs_flat_blocked(&CPU_STATSAVE.cpu_stat) : 0;
    if (flat) {
        if (CPU_STAT_CPL) x.blocked |= RS_PRIVILEGED;
        x.control[0] = CPU_CR0;
        x.control[1] = CPU_CR1;
        x.control[2] = CPU_CR2;
        x.control[3] = CPU_CR3;
        // A segment load or CPU switch ends a chain. Check the current
        // FS descriptor once, then guard each linked access with its mask.
        if (path >= RS_USER) {
            unsigned fs = x.ram ? rs_fs_permissions(&CPU_STATSAVE.cpu_stat) : 0;
            x.blocked |= RS_PAGED_FS & ~(fs << RS_FS_SHIFT);
            x.fs_base = CPU_STAT_SREGBASE(RS_FS);
        }
    }
    if (path == RS_REAL) {
        if (!rs_call_stack(2, UINT16_MAX)) x.blocked |= RS_FAR_STACK;
        if (!rs_direct_interrupts() || CPU_IDTR_BASE || CPU_IDTR_LIMIT < 1023) x.blocked |= RS_LOW_IVT;
    }
    if (x.blocked & b->plan.chain_ram) return false;
    if (path == RS_FLAT) {
        // Never retain a mapping across a device instruction or an A20
        // change. One live probe per 32 KiB slot covers the whole chain.
        _Static_assert(USE_HIMEM == 0x110000, "review the HMA size");
        x.hma = x.banks = 0;
#if defined(__aarch64__) && defined(__clang__) && !defined(NP2_MEMORY_ASM)
        if ((CPU_ADRSMASK & 0x1fffff) == 0x1fffff &&
            memp_live_operand(0x100000, 1, 0, 0) == mem + 0x100000 &&
            memp_live_operand(0x108000, 1, 0, 0) == mem + 0x108000)
            x.hma = 0x100000;
        x.devices = memp_rs_banks(&x.banks);
        x.extended = CPU_EXTMEMBASE;
#endif
    }
    if (path >= RS_SUPER) {
        // No board event, APIC write or CPU switch can occur during a
        // linked path. Only sample the side-effect-free ID register.
        const uint32_t a = RS_LAPIC_BASE + 0x20;
        x.local_address = 0;
        if (rs_apic_active && (a & CPU_ADRSMASK) == a) {
            x.local_address = a;
            x.local_value = rs_mp_read(a);
        }
    }
    if (!flat) {
        memcpy(x.selector, CPU_STATSAVE.cpu_regs.sreg, sizeof(x.selector));
        for (unsigned i = 0; i < 6; ++i) {
            if (path == RS_REAL && CPU_STAT_SREG(i).u.seg.limit < 0xffff && rs_checked())
                return false;
            x.base[i] = CPU_STAT_SREGBASE(i);
        }
    }

    // Keep registers, real-mode segment bases and SP bookkeeping live
    // across near branches. Only previously compiled, byte-identical
    // entries from this arena generation can follow. Never compile,
    // invoke a device or cross a protected-mode gate while a frame is live.
    const uint32_t generation = b->plan.generation;
    const RSOp *o = NULL;
    uint32_t prev = pc, flags = CPU_EFLAG & ~(O_FLAG | 255u);
    uint32_t push_mask = flat ? ALL_EFLAG & ~(RF_FLAG | VM_FLAG) : ALL_FLAG;
    unsigned segments = 0, runs = 0;
    x.vectors = x.arithmetic = 0;
    s->fp_scope = path == RS_USER;
    x.recorded = 0;
    x.fp_request = NULL;
    RSBlock *request = NULL;
    for (;;) {
#if defined(__aarch64__) && defined(__clang__)
        _Static_assert(RS_ENTRIES == 65536, "all hint values must select a slot");
        if (path == RS_USER || path == RS_SUPER_WP) {
            const RSBlock *hint = &rs_blocks[b->next_slot];
            __builtin_prefetch(&hint->tag, 0, 3);
            __builtin_prefetch(&hint->plan.generation, 0, 3);
        }
#endif
        s->carry = f.low & RS_CF;
        s->zero_value = !(f.low & RS_ZF);
        if (b->plan.visits != RS_DECLINED) {
            if (b->plan.visits == RS_LINKED) {
                const RSOp *last = rs_region_run(b, &x, code, &pc, &prev, &f);
                if (last) {
                    o = last;
                    runs += x.visits;
                    goto follow;
                }
            } else if (b->plan.visits < RS_HOT) b->plan.visits++;
            else if (b->plan.visits == RS_HOT && !request) request = b;
        }
        // MMX aliases x87. Never overwrite an XMM bank that still
        // belongs to a previous fragment. Commit touched MMX values
        // before any later instruction can observe x87 or run EMMS.
        if (path == RS_USER && b->plan.emms && (!rs_xmm_context() || !rs_simd_ready(8))) break;
        if (b->plan.bank == 8) {
            if (x.vectors || path != RS_USER || !rs_xmm_context() || !rs_simd_ready(8)) break;
            rs_release_xmm(&x);
            rs_simd_load(s->vectors, 8);
        } else if (b->plan.bank && !rs_chain_xmm(&x, b->plan.floating)) {
            break;
        }
        x.pc = pc;
        x.code = code;
        if (path != RS_USER || b->plan.reads_flags)
            x.push_flags = ((flags | f.low | (f.ov ? O_FLAG : 0)) & push_mask) | 2;
        x.issue = b;
        b->plan.native(&x);
        RSProgress stop = rs_unpack(s->iterations);
        if (!stop.count) {
            rs_runtime.rejected++;
            break;
        }
        runs++;
        // A guard before the first instruction retires nothing. On a
        // partial exit only account for the prefix that actually ran.
        if (b->plan.bank) {
            bool touched = true, math = b->plan.floating;
            if (stop.count != b->plan.count) {
                touched = math = false;
                for (unsigned i = 0; i < stop.count; ++i) {
                    const RSOp *op = b->op + i;
                    touched |= op->kind == RS_PACK || op->kind == RS_XMM_DIRECT;
                    math |= rs_chain_math(op);
                }
            }
            if (b->plan.bank == 8) {
                if (touched) {
                    rs_simd_save(s->vectors, 8);
                    rs_runtime.simd_runs++;
                }
            } else {
                x.vectors += touched;
                x.arithmetic += math;
            }
        }
        if (!flat) segments |= stop.segments;
        if (stop.prev) x.recorded = 1;
        if (stop.cli) flags &= ~I_FLAG;
        if (stop.direction == RS_DF_SET) flags |= D_FLAG;
        if (stop.direction == RS_DF_CLEAR) flags &= ~D_FLAG;
        f = rs_exit_flags(b, s, f, stop.writer);
        o = b->op + stop.count - 1;
        prev = pc + stop.size - o->len;
        pc = (pc + stop.size) & advance;
        if (o->kind == RS_CALL) pc = (pc + o->imm) & mask;
        if (rs_dynamic_target(o)) {
            pc = s->taken;
            b->return_hint = CS_BASE + pc;
        } else if (!flat && (rs_far_link(o) || o->kind == RS_INT || o->kind == RS_IRET)) {
            if (o->kind == RS_INT) {
                rs_save_interrupt(x.interrupt, (uint16_t)pc, flags, f);
                flags &= ~(T_FLAG | I_FLAG | AC_FLAG | RF_FLAG);
                CPU_EFLAG &= ~(T_FLAG | I_FLAG | AC_FLAG | RF_FLAG);
            }
            uint16_t cs = (uint16_t)(s->taken >> 16);
            LOAD_SEGREG(RS_CS, cs);
            x.selector[RS_CS] = cs;
            x.base[RS_CS] = CS_BASE;
            pc = (uint16_t)s->taken;
            request = NULL; // any pending region was relative to the old CS
            if (o->kind == RS_IRET) break; // restore FLAGS and reschedule below
        } else if (path != RS_USER && o->kind == RS_WRITE_CR) {
            if (o->extra == 3) set_cr3(s->taken);
            else CPU_CR2 = s->taken;
            rs_runtime.control++;
            break; // the snapshot and address space may both be stale
        } else if (path != RS_USER && o->kind == RS_INVLPG) {
            // This block has ended. Even the very next byte may have
            // changed mapping. The link below probes the live ITLB.
            tlb_flush_page(s->taken);
            rs_runtime.invalidated++;
        } else if (o->kind >= RS_JMP && o->kind <= RS_JCXZ) {
            uint32_t cmask = o->mode & RS_AS32 ? UINT32_MAX : UINT16_MAX;
            uint32_t cx = s->r[RS_CX] & cmask;
            bool take = rs_take(o, f, cx);
            if (o->kind == RS_LOOP) {
                s->r[RS_CX] = (s->r[RS_CX] & ~cmask) | ((cx - 1) & cmask);
            }
            if (take) {
                s->budget -= (int)rs_branch_cost(o) - o->cycles;
                pc = (pc + o->imm) & mask;
            }
        }
        if (stop.count != b->plan.count) break;
        if (path == RS_USER && o->kind == RS_EMMS) rs_empty_mmx();
follow:
        if (s->budget <= 0 || o->kind == RS_POPF || pc > mask) break;
        if (pc == UINT16_MAX && path == RS_REAL && advance == UINT16_MAX &&
            CS_BASE <= RS_LOW_SIZE - 0x10000) {
            const RSOp *split = wrapped_pair(&x, &f, &pc);
            if (!split) break;
            o = split;
            prev = UINT16_MAX;
            rs_runtime.scalar++;
            rs_runtime.wrapped++;
            if (s->budget <= 0 || pc == UINT16_MAX) break;
        }
        uint32_t key = flat ? pc : CS_BASE + pc;
        uint32_t prior = b->tag;
        RSBlock *next = rs_slot(key);
#if defined(__aarch64__) && defined(__clang__)
        // Only warm the decoder's metadata, never guest memory. The
        // actual target and every permission/byte guard remain live.
        if (path == RS_USER || path == RS_SUPER_WP) b->next_slot = (uint16_t)(next - rs_blocks);
#endif
        b = next;
        if (b->mode != mode || b->plan.path != path || b->tag != key || b->plan.generation != generation ||
            (x.blocked & b->plan.chain_ram) ||
            (b->plan.requires_if && !rs_can_set_if()) || !b->plan.native ||
            s->budget < b->plan.minimum || (path < RS_USER && b->size - 1u > mask - pc)) break;
        // For flat paged code the remaining mapping also bounds the IP
        // at the top of the 32-bit address space. Check the size once.
        unsigned available;
        if (path == RS_REAL && key < RS_LOW_SIZE && b->size <= RS_LOW_SIZE - key) {
            code = mem + key;
            available = RS_LOW_SIZE - key;
        } else if (path >= RS_USER && (key ^ prior) < CPU_PAGE_SIZE &&
                   (path == RS_USER || o->kind != RS_INVLPG)) {
            available = CPU_PAGE_SIZE - (key & CPU_PAGE_MASK);
            // Flat paged code shares the live 4 KiB mapping with the
            // current block. No table walk, device callback, change of
            // CPL or CR write is possible between these two probes.
            // Still compare every byte after stores by the guest.
            code = code - (prior & CPU_PAGE_MASK) + (key & CPU_PAGE_MASK);
        } else {
            code = rs_fetch_window(pc, &available);
            if (!code) break;
        }
        bool same = (path == RS_USER || path == RS_SUPER_WP) ?
                    rs_same_window(b, code, available) : b->size <= available && rs_same(b, code);
        if (!same || (b->padding && !rs_padding_safe(pc, b->size))) break;
    }

    if (path == RS_USER) rs_release_xmm(&x);
    if (!runs) return false;
    if (x.vectors) {
        rs_simd_save(s->vectors, 16);
        rs_runtime.simd_runs += x.vectors;
        if (x.arithmetic) {
            SSE_MXCSR |= rs_fp_status(s->guest_fpsr);
            rs_runtime.afp_runs += x.arithmetic;
            rs_runtime.afp_jit += x.arithmetic;
        }
    }
    memcpy(CPU_STATSAVE.cpu_regs.reg, s->r, sizeof(s->r));
    for (; segments; segments &= segments - 1) {
        unsigned i = (unsigned)__builtin_ctz(segments);
        LOAD_SEGREG(i, x.selector[i]);
    }
    if (x.recorded) { CPU_PREV_ESP = x.prev_sp; CPU_CLEAR_PREV_ESP(); }
    CPU_FLAG = (CPU_FLAG & ~(I_FLAG | D_FLAG)) | (flags & (I_FLAG | D_FLAG));
    CPU_FLAGL = (uint8_t)f.low;
    CPU_OV = f.ov;
    if (rs_boost.sliced && scalable) rs_boost.eligible += budget - s->budget;
    if (boost) {
        CPU_REMCLOCK -= rs_boost_debit(rs_mp_id, budget - s->budget);
        rs_boost_check();
    } else CPU_REMCLOCK = s->budget;
    CPU_PREV_EIP = prev;
    CPU_EIP = pc;
    rs_set_context(o, true);
    if (o->kind == RS_POPF) rs_finish_popf(o->width, s->taken);
    if (!flat && o->kind == RS_IRET) {
        set_eflags(x.interrupt, I_FLAG | IOPL_FLAG);
        IRQCHECKTERM();
    }
    rs_runtime.runs += runs;
    rs_runtime.iterations += runs;
    rs_runtime.links += runs - 1;
    if (request) rs_region_build(request);
    if (path == RS_USER && x.fp_request) {
        RSBlock *block = rs_slot(x.fp_request->tag);
        if (block == x.fp_request) rs_x87_alternate(block);
    }
    return true;
}

// Specialize the hot flat user and write-protected supervisor loops.
// Both retain the same mapping, instruction, timer and exit guards.
bool rs_chain_execute(RSBlock *b, uint32_t pc, const uint8_t *code)
{
    if (b->plan.path == RS_USER) return run_path(b, pc, code, RS_USER);
    if (b->plan.path == RS_SUPER_WP) return run_path(b, pc, code, RS_SUPER_WP);
    return run_path(b, pc, code, b->plan.path);
}
