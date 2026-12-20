// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Legacy IA-32 context switching. No host FP or vector state is shared
// with the guest. Every entry runs on the owner of the machine bus.
#include "machine.h"
#include "rs_fpu.h"
#include <i386c/ia32/interface.h>
#include <i386c/ia32/paging.h>
#include <stdatomic.h>

enum { FX_X87 = 160, FX_BOTH = 288, MXCSR_MASK = 0xffff };
_Static_assert(sizeof(SSE_XMMREG(0)) == 16, "XMM state layout");
_Static_assert(sizeof(FPU_STAT.reg[0].b) == 10, "IA-32 extended format");

// Access checks without reading MMIO. CLFLUSH permits execute-only code.
uint32_t rs_check_linear(unsigned seg, uint32_t offset, unsigned size, bool write, bool flush)
{
    const descriptor_t *d = &CPU_STAT_SREG(seg);
    unsigned fault = seg == CPU_SS_INDEX ? SS_EXCEPTION : GP_EXCEPTION;
    if (CPU_STAT_PM) {
        if (!SEG_IS_VALID(d)) { EXCEPTION(GP_EXCEPTION, 0); }
        if (!SEG_IS_PRESENT(d) || SEG_IS_SYSTEM(d) ||
            (write && (SEG_IS_CODE(d) || !SEG_IS_WRITABLE_DATA(d))) ||
            (!write && !flush && SEG_IS_CODE(d) && !SEG_IS_READABLE_CODE(d))) {
            EXCEPTION(fault, 0);
        }
    }
    uint32_t last = offset + size - 1;
    bool down = CPU_STAT_PM && SEG_IS_DATA(d) && SEG_IS_EXPANDDOWN_DATA(d);
    if (last < offset || (down ? (offset <= d->u.seg.limit || (!SEG_IS_32BIT(d) && last > 0xffff))
                               : last > d->u.seg.limit)) {
        EXCEPTION(fault, 0);
    }
    return d->u.seg.segbase + offset;
}

// A vector operand or FX image covers at most two pages. Resolve both
// before the first write, even when the first physical page contains a
// paging structure. Use the bus for split, device and banked addresses.
RSOperand rs_prepare(uint32_t offset, unsigned n, unsigned alignment, bool write)
{
    unsigned seg = CPU_INST_SEGREG_INDEX;
    uint32_t addr = rs_check_linear(seg, offset, n, write, false);
    if (addr & (alignment - 1)) { EXCEPTION(GP_EXCEPTION, 0); }
    RSOperand m = { .direct = rs_operand(seg, offset, n, write, false), .first = addr, .split = n };
    if (!m.direct && CPU_STAT_PAGING) {
        int access = CPU_STAT_USER_MODE | (write ? CPU_PAGE_WRITE_DATA : CPU_PAGE_READ_DATA);
        m.first = laddr2paddr(addr, access);
        m.split = CPU_PAGE_SIZE - (addr & CPU_PAGE_MASK);
        if (m.split < n) m.second = laddr2paddr(addr + m.split, access);
    }
    return m;
}

void rs_transfer(RSOperand m, uint8_t *image, unsigned pos, unsigned n, bool write)
{
    if (m.direct) {
        if (write) memcpy(m.direct + pos, image + pos, n);
        else memcpy(image + pos, m.direct + pos, n);
        return;
    }
    for (unsigned i = pos; i < pos + n; ) {
        uint32_t phys = i < m.split ? m.first + i : m.second + (i - m.split);
        unsigned left = pos + n - i;
        if (i < m.split && left > m.split - i) left = m.split - i;
        unsigned w = left >= 4 ? 4 : left >= 2 ? 2 : 1;
        if (!write) {
            uint32_t x = w == 4 ? cpu_memoryread_d(phys)
                       : w == 2 ? cpu_memoryread_w(phys) : cpu_memoryread(phys);
            rs_write(image + i, w, x);
        } else if (w == 4) cpu_memorywrite_d(phys, rs_read(image + i, 4));
        else if (w == 2) cpu_memorywrite_w(phys, (uint16_t)rs_read(image + i, 2));
        else cpu_memorywrite(phys, image[i]);
        i += w;
    }
}

static FP_TAG classify(const FP_REG *r)
{
    unsigned exp = r->ul.ext & 0x7fff;
    if (!exp && !r->ul.upper && !r->ul.lower) return TAG_Zero;
    if (!exp || exp == 0x7fff || !(r->ul.upper >> 31)) return TAG_Weird;
    return TAG_Valid;
}

static void context(uint32_t offset, bool save)
{
    bool simd = CPU_CR4 & CPU_CR4_OSFXSR;
    // No transfer reaches the software-owned trailer at offsets 464..511.
    RSOperand m = rs_prepare(offset, simd ? FX_BOTH : FX_X87, 16, save);
    _Alignas(16) uint8_t image[FX_BOTH];
    if (save) {
        unsigned top = FPU_STAT_TOP, tag = 0;
        for (unsigned i = 0; i < 8; i++) tag |= (FPU_STAT.tag[i] != TAG_Empty) << i;
        rs_write(image, 2, FPU_CTRLWORD);
        rs_write(image + 2, 2, (FPU_STATUSWORD & ~FP_TOP_FLAG) | (top << FP_TOP_SHIFT));
        rs_write(image + 4, 2, tag);
        rs_write(image + 6, 2, FPU_LASTINSTOP & 0x7ff);
        rs_write(image + 8, 4, FPU_INSTPTR_OFFSET);
        rs_write(image + 12, 4, FPU_INSTPTR_SEG);
        rs_write(image + 16, 4, FPU_DATAPTR_OFFSET);
        rs_write(image + 20, 4, FPU_DATAPTR_SEG);
        if (simd) {
            rs_write(image + 24, 4, SSE_MXCSR);
            rs_write(image + 28, 4, MXCSR_MASK);
            memcpy(image + FX_X87, &SSE_XMMREG(0), 128);
        }
        for (unsigned i = 0; i < 8; i++)
            memcpy(image + 32 + 16*i, FPU_STAT.reg[(top + i) & 7].b, 10);
    }
    rs_transfer(m, image, 0, simd ? 32 : 24, save);
    for (unsigned i = 0; i < 8; i++) rs_transfer(m, image, 32 + 16*i, 10, save);
    if (simd) rs_transfer(m, image, FX_X87, 128, save);
    if (save) return;

    // No architectural register changes until all reads and checks pass.
    if (simd) {
        uint32_t mx = rs_read(image + 24, 4);
        if (mx & ~MXCSR_MASK) { EXCEPTION(GP_EXCEPTION, 0); }
        SSE_MXCSR = mx;
        memcpy(&SSE_XMMREG(0), image + FX_X87, 128);
    }
    FPU_CTRLWORD = (rs_read(image, 2) & 0x1f3f) | 0x40;
    FPU_STAT.round = (FP_RND)((FPU_CTRLWORD >> 10) & 3);
    rs_x87_select();
    FPU_STATUSWORD = rs_read(image + 2, 2);
    unsigned top = FPU_STAT_TOP = FP_TOP_GET();
    FPU_LASTINSTOP = rs_read(image + 6, 2) & 0x7ff;
    FPU_INSTPTR_OFFSET = rs_read(image + 8, 4);
    FPU_INSTPTR_SEG = rs_read(image + 12, 2);
    FPU_INSTPTR.pad = 0;
    FPU_DATAPTR_OFFSET = rs_read(image + 16, 4);
    FPU_DATAPTR_SEG = rs_read(image + 20, 2);
    FPU_DATAPTR.pad = 0;
    for (unsigned i = 0; i < 8; i++) {
        unsigned index = (top + i) & 7;
        FP_REG *r = &FPU_STAT.reg[index];
        memset(r, 0, sizeof(*r));
        memcpy(r->b, image + 32 + 16*i, 10);
        FPU_STAT.tag[index] = (image[4] & (1 << index)) ? classify(r) : TAG_Empty;
    }
    // MMX has no independent flag in an FX image. The next MMX
    // instruction re-establishes its tag convention from these bits.
    FPU_STAT.mmxenable = 0;
}

void rs_group15(const RSOp *op, bool override)
{
    unsigned modrm = rs_octet(), g = (modrm >> 3) & 7;
    uint32_t features = i386cpuid.cpu_feature;
    if (op->rep || override) { EXCEPTION(UD_EXCEPTION, 0); }
    CPU_WORKCLOCK(6);
    if (modrm >= 0xc0) {
        if (g < 5 || !(features & (g == 7 ? CPU_FEATURE_SSE : CPU_FEATURE_SSE2))) {
            EXCEPTION(UD_EXCEPTION, 0);
        }
        // Host helpers and workers are quiescent at this instruction.
        atomic_thread_fence(memory_order_seq_cst);
        return;
    }
    if (g < 2) {
        if (!(features & CPU_FEATURE_FXSR)) { EXCEPTION(UD_EXCEPTION, 0); }
        if (CPU_CR0 & (CPU_CR0_TS | CPU_CR0_EM)) { EXCEPTION(NM_EXCEPTION, 0); }
        context(rs_ea(modrm), g == 0);
    } else if (g < 4) {
        if (!(features & CPU_FEATURE_SSE) || !(CPU_CR4 & CPU_CR4_OSFXSR) ||
            (CPU_CR0 & CPU_CR0_EM)) { EXCEPTION(UD_EXCEPTION, 0); }
        if (CPU_CR0 & CPU_CR0_TS) { EXCEPTION(NM_EXCEPTION, 0); }
        uint32_t offset = rs_ea(modrm);
        if (g == 2) {
            uint32_t val = cpu_vmemoryread_d(CPU_INST_SEGREG_INDEX, offset);
            if (val & ~MXCSR_MASK) { EXCEPTION(GP_EXCEPTION, 0); }
            SSE_MXCSR = val;
        } else cpu_vmemorywrite_d(CPU_INST_SEGREG_INDEX, offset, SSE_MXCSR);
    } else if (g == 7 && (features & CPU_FEATURE_CLFSH)) {
        uint32_t offset = rs_ea(modrm);
        uint32_t addr = rs_check_linear(CPU_INST_SEGREG_INDEX, offset, 1, false, true);
        if (CPU_STAT_PAGING) (void)laddr2paddr(addr, CPU_PAGE_READ_DATA | CPU_STAT_USER_MODE);
        // Code blocks validate their bytes on entry. No host cache
        // maintenance, device read or speculative PTE dirty bit.
        atomic_thread_fence(memory_order_seq_cst);
    } else { EXCEPTION(UD_EXCEPTION, 0); }
}
