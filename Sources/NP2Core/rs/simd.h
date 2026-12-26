// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Bind vector register numbers to NP2kai's architectural save area.
// No host vector type, packing or unaligned access is assumed here.
#ifndef NP2A_RS_SIMD_H
#define NP2A_RS_SIMD_H
#include "machine.h"
#include "packed.h"
#include "chain.h"
#include "runtime.h"

static inline bool rs_extensions(unsigned set)
{
    uint32_t need = ((set & 1) ? CPU_FEATURE_ECX_SSSE3 : 0) |
                    ((set & 2) ? CPU_FEATURE_ECX_SSE4_1 : 0) |
                    ((set & 4) ? CPU_FEATURE_ECX_SSE4_2 : 0) |
                    ((set & 8) ? CPU_FEATURE_ECX_SSE3 : 0);
    // Existing Core 2 and Core i presets advertise subsets of this
    // map. Keep their feature gates even when a translation is cached.
    return (i386cpuid.cpu_feature_ecx & need) == need;
}

static inline bool rs_xmm_context(void)
{
    return rs_modern() && CPU_STAT_PM && !CPU_STAT_VM86 && CPU_STAT_PAGING &&
           !CPU_STAT_BP && !CPU_STAT_BP_EVENT && !CPU_TRAP;
}

static inline bool rs_simd_ready(unsigned w)
{
    // The MMX subset also contains the extensions introduced with SSE
    // and SSE2. Older personas use their own feature-gated handlers.
    uint32_t need = CPU_FEATURE_MMX | CPU_FEATURE_SSE | CPU_FEATURE_SSE2;
    return (w == 8 || w == 16) && (i386cpuid.cpu_feature & need) == need &&
           (w == 8 || !rs_modern() || (CPU_CR4 & CPU_CR4_OSFXSR)) &&
           !(CPU_CR0 & (CPU_CR0_TS | CPU_CR0_EM));
}

// Match NP2kai's EMMS, including its reset of TOP and MMX mode. Leave
// the register payloads and the ninth (x87 memory) operand untouched.
static inline void rs_empty_mmx(void)
{
    _Static_assert(FPU_REG_NUM == 8, "MMX register count");
    for (unsigned i = 0; i < FPU_REG_NUM; ++i) FPU_STAT.tag[i] = TAG_Empty;
    FPU_STAT_TOP = 0;
    FPU_STATUSWORD &= ~0x3800;
    FPU_STAT.mmxenable = 0;
}

static inline void rs_mmx_tags(void)
{
    if (!FPU_STAT.mmxenable) {
        FPU_STAT.mmxenable = 1;
        for (unsigned i = 0; i < 8; i++) {
            FPU_STAT.tag[i] = TAG_Valid;
            FPU_STAT.reg[i].ul.ext = 0xffff;
        }
    }
    FPU_STAT_TOP = 0;
    FPU_STATUSWORD &= ~0x3800;
}

static inline uint8_t *rs_simd_register(unsigned reg, unsigned w)
{
    return w == 8 ? FPU_STAT.reg[reg].b : FPU_STAT.xmm_reg[reg].ul8;
}

static inline void rs_simd_step(const RSOp *o, uint8_t *operand)
{
    unsigned w = o->width;
    if (w == 8) rs_mmx_tags();
    uint8_t *dst = o->dst == RS_MEM ? operand : rs_simd_register(o->dst, w);
    const uint8_t *src = o->src == RS_MEM ? operand : rs_simd_register(o->src, w);
    if (o->cc == RSV_MOVE) {
        if (dst == src) return;
        if (w == 16) memcpy(dst, src, 16);
        else memcpy(dst, src, 8);
    } else rs_packed_step(o, dst, src);
}

static inline void rs_simd_load(RSVector *bank, unsigned w)
{
    _Static_assert(sizeof(XMM_REG) == 16, "unexpected XMM layout");
    if (w == 16) memcpy(bank, FPU_STAT.xmm_reg, 8 * sizeof(RSVector));
    else for (unsigned i = 0; i < 8; i++) memcpy(bank[i].lane, FPU_STAT.reg[i].b, 8);
}

static inline void rs_simd_save(const RSVector *bank, unsigned w)
{
    if (w == 16) memcpy(FPU_STAT.xmm_reg, bank, 8 * sizeof(RSVector));
    else {
        rs_mmx_tags();
        for (unsigned i = 0; i < 8; i++) memcpy(FPU_STAT.reg[i].b, bank[i].lane, 8);
    }
}
/* Serial fragments and regions share one bank until the CPU commits.
 * A declined graph can still retry its scalar head. Never eagerly mark
 * a floating operation as retired on that path. */
static inline bool rs_chain_xmm(RSChain *x, bool floating)
{
    if ((!x->vectors && (!rs_xmm_context() || !rs_simd_ready(16))) ||
        (floating && (!rs_runtime.afp || (SSE_MXCSR & RSF_MASKS) != RSF_MASKS))) return false;
    if (!x->vectors) rs_simd_load(x->frame.vectors, 16);
    if (floating && !x->arithmetic && x->frame.fp_scope != 2) {
        x->frame.guest_fpcr = rs_fp_jit_control(SSE_MXCSR, false);
        x->frame.guest_fpsr = 0;
    }
    if (floating) rs_hold_xmm(x);
    return true;
}
#endif
