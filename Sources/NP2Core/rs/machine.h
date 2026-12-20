// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The only part of the engine that knows NP2kai's register and MMU ABI.
#ifndef NP2A_RS_MACHINE_H
#define NP2A_RS_MACHINE_H
#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include <i386c/ia32/cpu.h>
#include <i386c/ia32/ia32.mcr>
#include <i386c/ia32/inst_table.h>
#include <cpumem.h>
#include "integer.h"
#include "model.h"
#include <string.h>

_Static_assert((int)RS_AX == CPU_EAX_INDEX && (int)RS_DI == CPU_EDI_INDEX &&
               (int)RS_SS == CPU_SS_INDEX && (int)RS_GS == CPU_GS_INDEX,
               "RS requires the Intel register order");
_Static_assert(sizeof(CPU_STATSAVE.cpu_regs.reg) == 8 * sizeof(uint32_t), "unexpected GPR ABI");
_Static_assert(RS_CF == C_FLAG && RS_AF == A_FLAG && RS_SF == S_FLAG &&
               RS_ZF == Z_FLAG && RS_PF == P_FLAG, "unexpected flags ABI");

extern uint8_t * MEMCALL cpu_rep_page(uint32_t linear, int write);
extern uint8_t * MEMCALL cpu_rs_page(uint32_t linear, int access);
extern uint8_t * MEMCALL memp_live_operand(uint32_t, unsigned, int, int);

static inline unsigned rs_defaults(void)
{
    return (CPU_STATSAVE.cpu_inst_default.op_32 ? RS_OP32 : 0)
         | (CPU_STATSAVE.cpu_inst_default.as_32 ? RS_AS32 : 0);
}

static inline void rs_set_context(const RSOp *op, bool resolved)
{
    CPU_INST_OP32 = (op->mode & RS_OP32) != 0;
    CPU_INST_AS32 = (op->mode & RS_AS32) != 0;
    CPU_INST_REPUSE = op->rep;
    CPU_INST_SEGUSE = (op->mode & RS_OVERRIDE) != 0;
    CPU_INST_SEGREG_INDEX = (resolved || CPU_INST_SEGUSE) && op->seg != RS_NO_SEG
                             ? op->seg : CPU_STATSAVE.cpu_inst_default.seg_base;
}

static inline uint32_t rs_get(unsigned r, unsigned w)
{
    if (w == 1) return r < 4 ? CPU_REGS_BYTEL(r) : CPU_REGS_BYTEH(r - 4);
    return w == 2 ? CPU_REGS_WORD(r) : CPU_REGS_DWORD(r);
}

static inline void rs_put(unsigned r, unsigned w, uint32_t value)
{
    if (w == 4) CPU_REGS_DWORD(r) = value;
    else if (w == 2) CPU_REGS_WORD(r) = (uint16_t)value;
    else if (r < 4) CPU_REGS_BYTEL(r) = (uint8_t)value;
    else CPU_REGS_BYTEH(r - 4) = (uint8_t)value;
}

static inline uint32_t rs_offset(const RSOp *op)
{
    uint32_t a = op->disp;
    if (op->base != RS_NONE) a += CPU_REGS_DWORD(op->base);
    if (op->index != RS_NONE) a += CPU_REGS_DWORD(op->index) << op->scale;
    return op->mode & RS_AS32 ? a : (uint16_t)a;
}

static inline uint32_t rs_read(const uint8_t *p, unsigned width)
{
    uint32_t d;
    uint16_t w;
    if (width == 4) { memcpy(&d, p, 4); return d; }
    if (width == 2) { memcpy(&w, p, 2); return w; }
    return *p;
}

static inline void rs_write(uint8_t *p, unsigned width, uint32_t value)
{
    if (width == 4) memcpy(p, &value, 4);
    else if (width == 2) { uint16_t w = (uint16_t)value; memcpy(p, &w, 2); }
    else *p = (uint8_t)value;
}

// A pointer is borrowed only until the next access to a device, TLB walk,
// exception or event. The page probe is observational, never sets A/D.
static inline bool rs_whole_segment(unsigned seg, bool write)
{
    unsigned flags = CPU_DESC_FLAG_WHOLEADR |
                     (write ? CPU_DESC_FLAG_WRITABLE : CPU_DESC_FLAG_READABLE);
    return SEG_IS_VALID(&CPU_STAT_SREG(seg)) && (CPU_STAT_SREG(seg).flag & flags) == flags;
}

// Keep expand-down, invalid or not-yet-checked descriptors on the
// faulting bus path. A V86 or 16-bit protected segment usually has a
// 64 KiB limit, even with an address-size prefix.
static inline bool rs_segment_span(unsigned seg, bool write, uint32_t offset,
                                   unsigned width, uint32_t *last)
{
    const descriptor_t *d = &CPU_STAT_SREG(seg);
    if (!SEG_IS_VALID(d) || !(d->flag & (write ? CPU_DESC_FLAG_WRITABLE : CPU_DESC_FLAG_READABLE)))
        return false;
    uint32_t limit = UINT32_MAX;
    if (!(d->flag & CPU_DESC_FLAG_WHOLEADR)) {
        if (SEG_IS_DATA(d) && SEG_IS_EXPANDDOWN_DATA(d)) return false;
        limit = d->u.seg.limit;
    }
    if (limit < width - 1 || offset > limit - (width - 1)) return false;
    *last = limit - (width - 1);
    return true;
}

static inline uint8_t *rs_page(uint32_t addr, bool write)
{
    if (CPU_STAT_PAGING)
        return cpu_rs_page(addr, write ? CPU_PAGE_WRITE_DATA : CPU_PAGE_READ_DATA);
#if defined(__aarch64__) && defined(__clang__) && !defined(NP2_MEMORY_ASM)
    // A protected-mode loader can work in the HMA before paging.
    // The caller bounds this access and any widening to one 4 KiB
    // page. The two HMA banks are 32 KiB, never VRAM. Check A20 and
    // live display overlays on each borrow, just as for a paged HMA.
    if (addr >= 0x100000 && addr < USE_HIMEM &&
        (CPU_ADRSMASK & 0x1fffff) == 0x1fffff)
        return memp_live_operand(addr, 1, write, false);
#endif
    return cpu_rep_page(addr, write);
}

static inline uint8_t *rs_operand(unsigned seg, uint32_t offset, unsigned width,
                                  bool write, bool rmw)
{
    uint32_t addr = CPU_STAT_SREGBASE(seg) + offset;
    if (CPU_STAT_PM) {
        uint32_t last;
        if (!rs_segment_span(seg, write, offset, width, &last) ||
            (addr & CPU_PAGE_MASK) > CPU_PAGE_SIZE - width ||
            (write && width == 1 && (addr & CPU_PAGE_MASK) == 0x457)) return NULL;
        return rs_page(addr, write);
    }
    if (addr > CPU_MEMWRITEMAX - width) {
#if defined(__aarch64__) && defined(__clang__) && !defined(NP2_MEMORY_ASM)
        return memp_live_operand(addr, width, write, rmw);
#else
        return NULL;
#endif
    }
    if (write && width == 1 && addr == 0x457) return NULL;
    return mem + addr;
}

// Real-mode POPF/POPFD is a scheduling boundary, even when IF did not
// change. Return all unused clocks to the scheduler after committing the
// CPU model's flag mask and the new single-step state.
static inline void rs_finish_popf(unsigned w, uint32_t value)
{
    uint32_t mask = I_FLAG | IOPL_FLAG;
    if (w == 4) {
        const uint32_t clear = RF_FLAG | VIF_FLAG | VIP_FLAG;
        mask |= clear;
        value &= ~clear;
    }
    set_eflags(value, mask);
    IRQCHECKTERM();
}

// Use the live, reset-time identity. A pending change in settings must
// not change instruction semantics halfway through an emulated session.
static inline bool rs_modern(void)
{
    return i386cpuid.cpu_family == RS_FAMILY && i386cpuid.cpu_model == RS_MODEL &&
           i386cpuid.cpu_stepping == RS_STEPPING;
}
bool rs_x87(const RSOp *, uint32_t pc);
bool rs_x87_loop(const RSOp *, unsigned count, uint32_t pc);
void rs_extended(const RSOp *);
unsigned rs_octet(void);
uint32_t rs_ea(unsigned modrm);
void rs_rmw(const RSOp *, unsigned opcode);
const uint8_t *rs_fetch_window(uint32_t pc, unsigned *size);
bool rs_frame(const RSOp *, uint32_t *next);
void rs_string(unsigned opcode, bool step);
void rs_assist(const RSOp *op, bool step);
void rs_boundary(bool step);
void rs_poll(const uint8_t *bytes, unsigned available, unsigned previous);

#endif
