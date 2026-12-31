// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_CHAIN_H
#define NP2A_RS_CHAIN_H
#include "trace.h"
#include "rs_page.h"

// Straight-line paths with dependent addresses. Unlike a loop trace,
// an exit here can be in the middle, just before a guard that failed.
// User and supervisor paths read the live DTLB without changing it.
// No chain is eligible for an Arm VM transition or a single step.
typedef enum {
    RS_NO_CHAIN, RS_REAL, RS_V86, RS_FLAT, RS_USER, RS_SUPER, RS_SUPER_WP
} RSPath;
static inline bool rs_paged_path(RSPath path)
{
    return path == RS_V86 || path >= RS_USER;
}
// The JIT and the short SMP edge interpreter must ask for the
// identical direct permission. Supervisor writes depend on CR0.WP.
static inline unsigned rs_page_key(RSPath path, bool write)
{
    return path >= RS_SUPER ? (write ? (path == RS_SUPER_WP ? 3 : 2) : 0)
                            : (write ? 4 : 1);
}
// CALL r16/r32 reads the unmodified source, including when it is (E)SP.
static inline bool rs_call_reg(const RSOp *o)
{
    return o->kind == RS_FRAME && o->opcode == 0xff && o->extra == 2 && o->src < 8;
}
// FF /2 and FF /6 need both a source read and a stack write. Only
// flat paged 32-bit fragments can issue both direct memory guards.
static inline bool rs_stack_memory(const RSOp *o)
{
    return o->kind == RS_FRAME && o->opcode == 0xff && o->src == RS_MEM &&
           o->width == 4 && (o->extra == 2 || o->extra == 6);
}
static inline bool rs_call_indirect(const RSOp *o)
{
    return rs_call_reg(o) || (rs_stack_memory(o) && o->extra == 2);
}
// A near transfer whose guest destination must be read at run time.
// A cached target is only a hint for a prevalidated direct edge.
static inline bool rs_dynamic_target(const RSOp *o)
{
    return o->kind == RS_RET || o->kind == RS_INDIRECT || rs_call_indirect(o);
}
// Width-matched PUSHA/POPA and LEAVE use one guarded, contiguous
// stack window in all six memory regimes. No control transfer here.
static inline bool rs_register_frame(const RSOp *o)
{
    return o->kind == RS_FRAME &&
           (o->opcode == 0x60 || o->opcode == 0x61 || o->opcode == 0xc9);
}
// A real-mode immediate CALL FAR or a return with a 16-bit IP.
// No gate, descriptor walk or memory-indirect destination is lowered.
static inline bool rs_far_link(const RSOp *o)
{
    return o->kind == RS_FRAME && o->width == 2 &&
           (o->opcode == 0x9a || o->opcode == 0xcb || o->opcode == 0xca);
}
enum {
    RS_FAR_STACK = 16, RS_LOW_IVT = 32, RS_PRIVILEGED = 64, RS_FS_SHIFT = 7,
    RS_PAGED_FS_R = RS_DATA_R << RS_FS_SHIFT, RS_PAGED_FS_W = RS_DATA_W << RS_FS_SHIFT,
    RS_PAGED_FS = RS_PAGED_FS_R | RS_PAGED_FS_W
};
enum { RS_LOW_SIZE = 0xa0000, RS_DF_KEEP = 0, RS_DF_CLEAR, RS_DF_SET };
typedef struct {
    RSFrame frame;
    const void *ram; // conventional RAM, or the active data TLB
    const uint8_t *code;
    // Only segmented paths use segment bases. Flat CPL0 code can
    // instead read this snapshot until a control write ends the chain.
    union {
        uint32_t base[6];
        struct { uint32_t control[4], fs_base; };
    };
    uint16_t selector[6];
    uint32_t pc, push_flags, prev_sp, recorded;
    uint32_t interrupt; // validated frame offset (INT) or restored FLAGS (IRET)
    uint32_t hma; // 0x100000 only when both unpaged HMA banks are live RAM
    uint32_t banks; // complete 64 KiB banks between 110000h and F00000h
    const uint32_t *devices;
    const uint8_t *extended;
    uint32_t local_address, local_value; // CPU-local read-only ID, valid for this chain only
    uint32_t last, writer, visits, overflow; // multiple-block outcome (region.h)
    uint32_t vectors, arithmetic; // chain-wide counts of fragments using the live XMM state
    uint32_t vector_visit, math_visit; // nonzero if reached in this graph invocation
    unsigned blocked; // data accesses forbidden at this chain entry
    const RSBlock *issue; // decoded x87 operands, valid only inside this chain
    // Private spill space for checked arithmetic. A failed leaf may
    // touch only these slots and the ordinary callee-save area.
    union {
        uint64_t fp[9];
        _Alignas(16) uint64_t extended_fp[9][2];
    };
    uintptr_t fp_store[8];
    uint32_t fp_address, fp_status, fp_last;
    // Committed x87 checkpoint in a mixed graph. A later FP guard
    // may change fp_address but cannot change these fields.
    uint32_t fp_dirty, fp_sw, fp_id, fp_offset, fp_segment;
    uint32_t fp_precision; // actual width selected at region entry
    uint32_t fp_round; // Arm RMode only, independent of the live SSE bank
    const RSBlock *fp_request; // compile a second precision after restoring the CPU
    uint64_t fp_saved_control, fp_saved_status;
} RSChain;

// Keep the masked guest FP environment over a serial ring-3 chain.
// Only integer dispatch, byte and permission checks and generated
// leaves run between entry and release. The CPU thread never calls
// the bus, publishes a fragment or switches processors in this span.
static inline void rs_hold_xmm(RSChain *x)
{
#if defined(__aarch64__)
    RSFrame *s = &x->frame;
    if (s->fp_scope != 1) return;
    uint64_t saved_control, saved_status;
    __asm__ volatile("mrs %0, fpcr\n"
                     "mrs %1, fpsr\n"
                     "msr fpcr, %2"
                     : "=&r"(saved_control), "=&r"(saved_status)
                     : "r"((uint64_t)s->guest_fpcr) : "memory");
    x->fp_saved_control = saved_control;
    x->fp_saved_status = saved_status;
    s->fp_scope = 2;
#else
    (void)x;
#endif
}

static inline void rs_release_xmm(RSChain *x)
{
#if defined(__aarch64__)
    RSFrame *s = &x->frame;
    if (s->fp_scope != 2) return;
    __asm__ volatile("msr fpcr, %0\n"
                     "msr fpsr, %1"
                     :: "r"(x->fp_saved_control), "r"(x->fp_saved_status) : "memory");
    s->fp_scope = 1;
#else
    (void)x;
#endif
}

bool rs_x87_compile(RSBlock *b);
void rs_x87_alternate(RSBlock *b);
bool rs_lower_x87(const RSBlock *, unsigned precision, RSCode *, RSX87Plan *);

// Constant at each guard. "writer" is a 1-based index. Segments is
// the set that must be reloaded through the machine's descriptor ABI.
typedef struct {
    unsigned count, size, writer, segments, direction;
    bool prev, cli;
} RSProgress;
static inline uint32_t rs_pack(RSProgress p)
{
    return p.count | (p.size << 5) | (p.writer << 12) | (p.segments << 17)
           | (p.direction << 23) | ((unsigned)p.prev << 25) | ((unsigned)p.cli << 26);
}
static inline RSProgress rs_unpack(uint32_t tag)
{
    return (RSProgress){tag & 31, tag >> 5 & 127, tag >> 12 & 31,
                        tag >> 17 & 63, tag >> 23 & 3, (tag >> 25 & 1) != 0, (tag >> 26 & 1) != 0};
}
RSPath rs_path(void);
// Only user-mode chains and their serial regions may use SIMD.
// RS_CHAIN_XMM also admits guarded integer MMX, in a separate bank.
// Arithmetic also requires masked exceptions and an AFP-capable host.
typedef enum { RS_CHAIN_SCALAR, RS_CHAIN_XMM, RS_CHAIN_AFP } RSChainLevel;
// A loop keeps its back edge. For long, non-looping user traces,
// let a linked caller reach the first internal Jcc directly. Short
// traces benefit more from keeping the join in one translation.
static inline bool rs_link_candidate(const RSBlock *b, RSPath path, RSChainLevel level)
{
    const RSPlan *p = &b->plan;
    if (!path || p->loop || p->video) return false;
    if (p->conditional && (path != RS_USER || level == RS_CHAIN_SCALAR ||
                           p->escape || p->count < 8)) return false;
    if (p->bank && level == RS_CHAIN_SCALAR) return false;
    return path >= RS_FLAT || (p->nmem && p->count && b->op[p->count - 1].kind >= RS_JMP);
}
bool rs_lower_chain_target(RSBlock *, RSCode *, RSPath, RSChainLevel);
static inline bool rs_lower_chain(RSBlock *b, RSCode *out, RSPath path)
{
    return rs_lower_chain_target(b, out, path, RS_CHAIN_SCALAR);
}
bool rs_chain_execute(RSBlock *, uint32_t pc, const uint8_t *code);
#endif
