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
#include "rs_real.h"
#include <string.h>

_Static_assert((int)RS_AX == CPU_EAX_INDEX && (int)RS_DI == CPU_EDI_INDEX &&
               (int)RS_SS == CPU_SS_INDEX && (int)RS_GS == CPU_GS_INDEX,
               "RS requires the Intel register order");
_Static_assert(sizeof(CPU_STATSAVE.cpu_regs.reg) == 8 * sizeof(uint32_t), "unexpected GPR ABI");
_Static_assert(RS_CF == C_FLAG && RS_AF == A_FLAG && RS_SF == S_FLAG &&
               RS_ZF == Z_FLAG && RS_PF == P_FLAG, "unexpected flags ABI");

// Let full LTO specialize the two instruction-fetch lookups for
// CPU_PAGE_READ_CODE. Inlining the page helper at every data access
// also expands the scalar engine. Keep those decisions with Clang.
#if defined(__clang__) && defined(__aarch64__) && defined(__has_c_attribute)
#if __has_c_attribute(clang::always_inline)
#define RS_INLINE_CODE_PAGE [[clang::always_inline]]
#endif
#endif
#ifndef RS_INLINE_CODE_PAGE
#define RS_INLINE_CODE_PAGE
#endif

extern uint8_t * MEMCALL cpu_rep_page(uint32_t linear, int write);
extern uint8_t * MEMCALL cpu_rs_page(uint32_t linear, int access);
extern int MEMCALL cpu_rs_display_movsd(uint32_t dst, uint32_t src, unsigned bytes);
extern int MEMCALL cpu_rs_pixels(uint32_t from, uint32_t to, unsigned bytes, uint32_t *last);
extern uint8_t * MEMCALL memp_live_operand(uint32_t, unsigned, int, int);

bool rs_padding_safe(uint32_t pc, unsigned size);

// Direct, unpaged code in conventional RAM, main ROM or the HMA.
// A device read can switch the ITF bank or disable the HMA. Recheck
// this view after each IN, including every turn of a status loop.
extern const unsigned int *const memp_hma_map;
static inline const uint8_t *rs_low_code(uint32_t a)
{
    if (a < CPU_MEMREADMAX) return mem + a;
    if (a < 0xf8000 || a >= USE_HIMEM || (a & CPU_ADRSMASK) != a) return NULL;
    if (a < 0x100000) return mem + a + (CPU_ITFBANK ? VRAM_STEP : 0);
    return *memp_hma_map ? mem + a : NULL;
}

static inline unsigned rs_defaults(void)
{
    return (CPU_STATSAVE.cpu_inst_default.op_32 ? RS_OP32 : 0)
         | (CPU_STATSAVE.cpu_inst_default.as_32 ? RS_AS32 : 0);
}

// The default operand size masks a *taken* relative branch, but
// does not truncate a sequential instruction fetch on a 386+. At
// FFFF the final byte still retires. The next fetch at 10000 raises
// #GP with a stacked IP of zero. Keep the unchecked presets unchanged.
static inline uint32_t rs_sequential_mask(unsigned mode)
{
    return (mode & RS_OP32) || (!CPU_STAT_PM && rs_checked()) ? UINT32_MAX : UINT16_MAX;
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

// Even two different mappings of the same physical page must see each
// other's writes. Compare host addresses, not segment or linear numbers.
static inline bool rs_aliases(const uint8_t *p, unsigned w, const uint8_t *code, unsigned n)
{
    return (uintptr_t)p - (uintptr_t)code < n || (uintptr_t)code - (uintptr_t)p < w;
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

// Use the descriptor checks already performed by the ordinary bus.
// A cold first read or write has observable cache effects. Never
// infer those bits just because a descriptor would pass the checks.
static inline unsigned rs_flat_permissions(const CPU_STAT *c, unsigned seg)
{
    const descriptor_t *d = &c->sreg[seg];
    _Static_assert(RS_DATA_R == CPU_DESC_FLAG_READABLE && RS_DATA_W == CPU_DESC_FLAG_WRITABLE,
                   "check data segment access flags");
    if (!SEG_IS_VALID(d) || d->u.seg.segbase || !(d->flag & CPU_DESC_FLAG_WHOLEADR) ||
        SEG_IS_EXPANDDOWN_DATA(d) || d->u.seg.limit != UINT32_MAX) return 0;
    return d->flag & (RS_DATA_R | RS_DATA_W);
}

// Direct access to constant offsets in the first page of a paged
// user's FS segment. Loads must not require a previous store, e.g.
// after a context switch. Keep the full read/write check for stores.
// No descriptor access or fault on speculative use.
static inline unsigned rs_fs_permissions(const CPU_STAT *c)
{
    const descriptor_t *d = &c->sreg[RS_FS];
    if (!SEG_IS_VALID(d) || !SEG_IS_PRESENT(d) || !(d->flag & CPU_DESC_FLAG_READABLE) ||
        !SEG_IS_DATA(d) || !SEG_IS_WRITABLE_DATA(d) || SEG_IS_EXPANDDOWN_DATA(d) ||
        d->u.seg.limit < 4095) return 0;
    return d->flag & (RS_DATA_R | RS_DATA_W);
}

static inline unsigned rs_flat_blocked(const CPU_STAT *c)
{
    unsigned ds = rs_flat_permissions(c, RS_DS);
    unsigned ss = c->ss_32 ? rs_flat_permissions(c, RS_SS) : 0;
    return RS_ALL_DATA ^ (ds | (ss << RS_STACK_SHIFT));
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

static inline bool rs_protected_span(unsigned seg, uint32_t offset, uint32_t addr,
                                     unsigned width, bool write)
{
    uint32_t last;
    return rs_segment_span(seg, write, offset, width, &last) &&
           (addr & CPU_PAGE_MASK) <= CPU_PAGE_SIZE - width &&
           !(write && width == 1 && (addr & CPU_PAGE_MASK) == 0x457);
}

static inline uint8_t *rs_operand(unsigned seg, uint32_t offset, unsigned width,
                                  bool write, bool rmw)
{
    uint32_t addr = CPU_STAT_SREGBASE(seg) + offset;
    if (CPU_STAT_PM) {
        if (!rs_protected_span(seg, offset, addr, width, write)) return NULL;
        return rs_page(addr, write);
    }
    if (!rs_real_span(seg, offset, width)) return NULL;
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

// Even in real mode the machine checks a far call against the
// cached stack descriptor. An unreal-mode SS can fail this check.
static inline bool rs_call_stack(unsigned sw, uint32_t last)
{
    const descriptor_t *ss = &CPU_SS_DESC;
    return SEG_IS_VALID(ss) && SEG_IS_PRESENT(ss) && !SEG_IS_SYSTEM(ss) &&
           !SEG_IS_CODE(ss) && SEG_IS_WRITABLE_DATA(ss) && !SEG_IS_EXPANDDOWN_DATA(ss) &&
           !!ss->d == (sw == 4) && last <= ss->u.seg.limit;
}

static inline bool rs_direct_interrupts(void)
{
#if defined(ENABLE_TRAP)
    return false;
#else
    return !CPU_TRAP && !CPU_STAT_BP && !CPU_STAT_BP_EVENT;
#endif
}

// Real-mode software interrupt frame, on a validated ordinary RAM
// span disjoint from its IVT entry. Use the flags at the INT itself.
static inline void rs_save_interrupt(uint32_t frame, uint16_t ip, uint32_t flags, RSFlags f)
{
    uint16_t saved = (flags & 0xf700u) | (uint8_t)f.low | (f.ov ? O_FLAG : 0) | 2;
    rs_write(mem + frame + 4, 2, saved);
    rs_write(mem + frame + 2, 2, CPU_CS);
    rs_write(mem + frame, 2, ip);
}

// V86 with restricted IOPL requires VME or #GP *before* touching SS.
static inline bool rs_direct_flags(void)
{
    return !CPU_STAT_PM || !CPU_STAT_VM86 || CPU_STAT_IOPL == CPU_IOPL3;
}

// POPF/POPFD ends a slice even when IF was masked. Match the board's
// CPU profile, including its RF/VIP/VIF policy and writable EFLAGS bits.
static inline void rs_finish_popf(unsigned w, uint32_t value)
{
    uint32_t mask = I_FLAG | IOPL_FLAG;
    if (CPU_STAT_PM && (CPU_STAT_VM86 || CPU_STAT_CPL != 0))
        mask = CPU_STAT_VM86 || CPU_STAT_CPL <= CPU_STAT_IOPL ? I_FLAG : 0;
    if (w == 4 && !(CPU_STAT_PM && CPU_STAT_VM86)) {
        uint32_t clear = RF_FLAG | (mask ? VIF_FLAG | VIP_FLAG : 0);
        mask |= clear;
        value &= ~clear;
    }
    set_eflags(value, mask);
    IRQCHECKTERM();
}

// The operand following STI/MOV SS/POP SS must be fetched with the
// committed state, even at the end of a page or a scheduling slice.
typedef enum { RS_NO_SHADOW, RS_AFTER_STI, RS_AFTER_SS } RSShadow;

static inline bool rs_can_set_if(void)
{
    return !CPU_STAT_PM || CPU_STAT_IOPL >= (CPU_STAT_VM86 ? 3 : CPU_STAT_CPL);
}

static inline void rs_set_if(bool on)
{
    CPU_FLAG = (CPU_FLAG & ~I_FLAG) | (on ? I_FLAG : 0);
}

bool rs_x87(const RSOp *, uint32_t pc, uint8_t **stored);
typedef struct {
    uint32_t next, previous;
    int clocks;
    bool stop;
} RSFloatRun;
unsigned rs_xmm_series(const RSOp *, unsigned count, RSFloatRun *, unsigned mask);
unsigned rs_x87_series(const RSOp *, unsigned count, RSFloatRun *, const uint8_t *code, unsigned size);
bool rs_x87_loop(const RSOp *, unsigned count, uint32_t pc, const uint8_t *code, unsigned size);
void rs_extended(const RSOp *);
void rs_386_extended(unsigned sub);
bool rs_386_wide(unsigned w, unsigned group, uint32_t src, RSFlags *f);
void rs_386_imul(unsigned opcode);
void rs_386_group2(unsigned opcode);
void rs_386_group3(unsigned opcode);
void rs_386_decimal(unsigned opcode);
void rs_386_registers(bool pop);
void rs_selector32(unsigned seg, bool pop);
bool rs_xmm_decoded(const RSOp *, uint8_t **stored);
bool rs_xmm(const RSOp *, unsigned sub, bool prefix66);
bool rs_media(const RSOp *, unsigned code, bool prefix66);
uint32_t rs_check_linear(unsigned, uint32_t, unsigned, bool write, bool flush);
void rs_group15(const RSOp *, bool size_override);
typedef struct {
    uint8_t *direct;
    uint32_t first, second;
    unsigned split;
} RSOperand;
RSOperand rs_prepare(uint32_t offset, unsigned size, unsigned alignment, bool write);
void rs_transfer(RSOperand, uint8_t *image, unsigned pos, unsigned n, bool write);
unsigned rs_octet(void);
uint32_t rs_ea(unsigned modrm);
void rs_rmw(const RSOp *, unsigned opcode);
const uint8_t *rs_fetch_window(uint32_t pc, unsigned *size);
typedef struct {
    const uint8_t *address;
    unsigned size;
} RSFrameStore;
bool rs_kernel_transfer(const RSOp *, uint32_t *next, uint32_t *flags);
bool rs_frame(const RSOp *, uint32_t *next, RSFrameStore *);
void rs_string(unsigned opcode, bool step);
RSShadow rs_assist(const RSOp *op, bool step);
RSShadow rs_boundary(bool step, int first);
void rs_poll(const uint8_t *bytes, unsigned available, unsigned previous);
void rs_port(const RSOp *op, const uint8_t *code, unsigned available);

#endif
