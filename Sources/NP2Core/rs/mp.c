// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// One PC-98, one bus and multiple architectural CPUs. An event advances
// once, irrespective of how many guest processors used its clock budget.
// Switching occurs only after returning from ia32() with no live jump
// target, native frame, guest RAM borrow or partially completed LOCK.
#include "machine.h"
#include "rs_mp.h"
#include "rs_fpu.h"
#include "parallel.h"
#include "workers.h"
#include <io/iocore.h>
#include "runtime.h"
#include "bits.h"
#include "boost.h"
#include "idle.h"
#include <nevent.h>
#include <io/upd4990.h>
#include <statsave.h>
#include <i386c/ia32/interface.h>
#include <pccore.h>
#include <stdio.h>
#include <stdlib.h>
#if defined(__aarch64__) && !defined(RS_NO_NEON)
#include <arm_neon.h>
#ifdef __has_builtin
#if __has_builtin(__builtin_memcpy_inline)
#define RS_INLINE_CPU_COPY 1
#endif
#endif
#endif
#if defined(SUPPORT_GAMEPORT)
#include <limits.h>
extern int gameport_tsccounter;
#endif

unsigned rs_mp_id, rs_mp_count = 1, rs_mp_requested = 1;
uint8_t rs_apic_requested;
bool rs_apic_active;
uint64_t rs_mp_slices, rs_mp_ipis, rs_mp_starts;
uint32_t rs_tsc_credit;

// The upstream save record reserves 32 64-bit slots for per-CPU MSRs.
// Use the last one for the OS-written AUX value, including on the BSP.
enum { AUX_SLOT = 31 };
_Static_assert(I386MSR_VERSION == 1 && sizeof(I386MSR_REG) == 3 * sizeof(uint64_t) &&
               sizeof(i386msr.regs) == (AUX_SLOT + 1) * sizeof(uint64_t), "review MSR banks");
enum { QUANTUM = RS_QUANTUM, MP_ROM = 0xfbe00 };

typedef struct {
    I386STAT state;
    I386MSR msr;
    uint64_t last_tick, tsc_bias;
    int32_t ahead;
} Processor;

static RSFabric bus;
static _Alignas(128) Processor slot[RS_CPUS];
static uint32_t previous_mask;
static uint64_t elapsed;
static bool idle_enabled;
static unsigned idle_quantum;

// The read set is checked against the selected CPU's current TLB on
// every reuse. No host pointer, TLB validity bit or speculative write
// survives a call. Register bytes include segment caches and the
// previous instruction, up to but excluding the untouched FPU state.
enum { IDLE_STATE = offsetof(I386STAT, cpu_inst_default) + sizeof(CPU_INST) };
typedef struct {
    int32_t ticks, pending;
    uint32_t pci;
    unsigned count;
    _Alignas(64) uint8_t input[IDLE_STATE], bytes[512];
    // At most one decode, an indirect load and a checked return slot per op.
    RSIdleRead reads[3 * RS_IDLE_LIMIT];
} IdleCheck;
static IdleCheck checks[RS_CPUS];
static bool grouped;


static uint64_t clock_now(void)
{
    int64_t used = (int64_t)CPU_BASECLOCK - CPU_REMCLOCK;
    return elapsed + (used > 0 ? (uint64_t)used : 0);
}

static void sync_timer(unsigned id, uint64_t now)
{
    Processor *p = &slot[id];
    if (now <= p->last_tick) return;
    if (bus.cpu[id].current) rs_local_tick(&bus.cpu[id], (uint32_t)(now - p->last_tick));
    p->last_tick = now;
}

static bool runnable(unsigned id)
{
    if (!slot[id].state.cpu_stat.hlt) return true;
    return rs_lapic_pending(&bus.cpu[id], (slot[id].state.cpu_regs.eflags.d & I_FLAG) != 0);
}

uint32_t rs_mp_features(void)
{
    uint32_t features = i386cpuid.cpu_feature & CPU_FEATURES_ALL;
    if (rs_modern()) features |= CPU_FEATURE_PSE | CPU_FEATURE_PGE | CPU_FEATURE_MSR | CPU_FEATURE_SEP;
    if (rs_apic_active) {
        features |= CPU_FEATURE_APIC;
        if (rs_mp_count > 1) features |= CPU_FEATURE_HTT;
        if (!(bus.cpu[rs_mp_id].base & RS_APIC_ENABLE)) features &= ~CPU_FEATURE_APIC;
    }
    return features;
}

uint32_t rs_mp_online(void)
{
    uint32_t mask = 1;
    for (unsigned i = 1; i < rs_mp_count; ++i)
        if (bus.cpu[i].state == RS_ONLINE) mask |= 1u << i;
    return mask;
}

void rs_mp_shutdown_reset(void)
{
    // CPU_SHUT can occur inside a prepaid slice. Only an external
    // reset or state load discards that slice's TSC credit.
    rs_workers_stop();
    rs_boost_reset();
    rs_mp_id = 0;
    memset(checks, 0, sizeof(checks));
    grouped = false;
    rs_fabric_init(&bus, rs_mp_count);
    memset(rs_backedge, 0, sizeof(rs_backedge));
    memset(slot, 0, sizeof(slot));
    previous_mask = CPU_ADRSMASK;
    elapsed = 0;
    rs_mp_tlb_clear();
}

void rs_mp_reset(void)
{
    const char *issue = getenv("NP2A_RS_ISSUE");
    rs_issue_select(issue && !strcmp(issue, "1"));
    const char *idle = getenv("NP2A_RS_IDLE");
    const char *schedule = getenv("NP2A_RS_SMP");
    idle_enabled = (!idle || strcmp(idle, "0")) && (!schedule || strcmp(schedule, "serial"));
    const char *period = getenv("NP2A_RS_SLICE");
    idle_quantum = 0;
    if (period && idle_enabled) {
        if (!strcmp(period, "1")) idle_quantum = QUANTUM;
        if (!strcmp(period, "4")) idle_quantum = 4 * QUANTUM;
        if (!strcmp(period, "16")) idle_quantum = 16 * QUANTUM;
        if (!strcmp(period, "64")) idle_quantum = 64 * QUANTUM;
    }
    rs_mp_slices = rs_mp_ipis = rs_mp_starts = 0;
    rs_mp_id = 0;
    rs_mp_count = 1;
    rs_apic_active = false;
    // Only use a known empty range of NP2kai's simulated ROM. Never
    // overwrite a user's BIOS or publish CPUs without a matching table.
    if ((rs_mp_requested > 1 || rs_apic_requested) && rs_valid_count(rs_mp_requested) &&
        rs_modern() &&
        !(pccore.rom & PCROM_BIOS) && !(pccore.model & PCMODEL_EPSON)) {
        unsigned i = 0;
        while (i < RS_MP_BYTES && mem[MP_ROM + i] == 0) ++i;
        if (i == RS_MP_BYTES) {
            rs_apic_active = true;
            rs_mp_count = rs_mp_requested;
        }
    }
    rs_tsc_credit = 0;
    rs_mp_shutdown_reset();
    if (rs_apic_active) {
        uint32_t features = rs_mp_features();
        rs_mp_table(mem + MP_ROM, MP_ROM, rs_mp_count, features);
        // The optional board inventory must not decide whether the
        // machine can use its MP table. An occupied region is left alone.
        enum { DMI_ROM = MP_ROM - RS_DMI_BYTES };
        rs_smbios(mem + DMI_ROM, DMI_ROM, rs_mp_count, features, pccore.extmem, pccore.realclock);
    }
    if (rs_runtime.diagnostics && (rs_mp_requested > 1 || rs_apic_requested))
        fprintf(stderr, "RS MP reset requested=%u count=%u model=%d firmware=%d\n",
                rs_mp_requested, rs_mp_count, rs_modern(), !!(pccore.rom & PCROM_BIOS));
}

static uint64_t single_timestamp(void)
{
    // I/O can shorten a slice without immediately reconciling the
    // provisional credit. Stepping outside pccore uses the ordinary
    // end-of-slice TSC as its baseline.
    uint32_t prepaid = rs_tsc_credit ? rs_tsc_credit : (uint32_t)CPU_BASECLOCK;
    return CPU_MSR_TSC - prepaid + ((int64_t)CPU_BASECLOCK - CPU_REMCLOCK);
}

uint64_t rs_mp_device_ticks(void)
{
    // Both processors see the same time in a shared quantum. When
    // the APs are parked the BSP may run a much longer slice alone.
    // Never include a processor's APIC TSC bias or touch the gameport.
    if (!rs_apic_active) return single_timestamp();
    return rs_mp_count > 1 && CPU_BASECLOCK <= QUANTUM ? elapsed : clock_now();
}

uint64_t rs_mp_tsc(void)
{
#if defined(SUPPORT_GAMEPORT)
    if (gameport_tsccounter < INT_MAX) ++gameport_tsccounter;
#endif
    // The APIC board charges on its own slice boundaries, even when
    // only the BSP is fitted. TSC and local timers must use that clock.
    return rs_apic_active ? clock_now() + slot[rs_mp_id].tsc_bias : single_timestamp();
}

void rs_mp_timestamp(bool with_aux)
{
    if ((CPU_CR4 & CPU_CR4_TSD) && CPU_STAT_PM && (CPU_STAT_VM86 || CPU_STAT_CPL))
        EXCEPTION(GP_EXCEPTION, 0);
    uint64_t value = rs_mp_tsc();
    CPU_EAX = (uint32_t)value;
    CPU_EDX = (uint32_t)(value >> 32);
    if (with_aux) CPU_ECX = (uint32_t)i386msr.regs[AUX_SLOT];
    CPU_WORKCLOCK(12);
}

bool rs_mp_msr(bool write)
{
    RSLocal *c = &bus.cpu[rs_mp_id];
    bool sysenter = CPU_ECX >= 0x174 && CPU_ECX <= 0x176;
    if (!sysenter && CPU_ECX != 0xc0000103 && CPU_ECX != 0x10 &&
        (CPU_ECX != 0x1b || !rs_apic_active)) return false;
    if (CPU_STAT_PM && (CPU_STAT_VM86 || CPU_STAT_CPL)) { EXCEPTION(GP_EXCEPTION, 0); }
    if (sysenter) {
        // Keep the same saved register layout as the other CPU presets.
        // The 32-bit transfer instructions consume only the low bits.
        uint64_t *reg = CPU_ECX == 0x174 ? &i386msr.reg.ia32_sysenter_cs :
                        CPU_ECX == 0x175 ? &i386msr.reg.ia32_sysenter_esp :
                                           &i386msr.reg.ia32_sysenter_eip;
        if (write) *reg = (uint64_t)CPU_EDX << 32 | CPU_EAX;
        else {
            CPU_EAX = (uint32_t)*reg;
            CPU_EDX = (uint32_t)(*reg >> 32);
        }
        CPU_WORKCLOCK(12);
        return true;
    }
    if (CPU_ECX == 0xc0000103) {
        if (write) {
            if (CPU_EDX) EXCEPTION(GP_EXCEPTION, 0);
            i386msr.regs[AUX_SLOT] = CPU_EAX;
        } else {
            CPU_EAX = (uint32_t)i386msr.regs[AUX_SLOT];
            CPU_EDX = 0;
        }
        CPU_WORKCLOCK(12);
        return true;
    }
    if (CPU_ECX == 0x10) {
        if (write) {
            uint64_t value = (uint64_t)CPU_EDX << 32 | CPU_EAX;
            if (rs_apic_active) slot[rs_mp_id].tsc_bias = value - clock_now();
            else CPU_MSR_TSC += value - single_timestamp();
            CPU_WORKCLOCK(12);
        } else rs_mp_timestamp(false);
        return true;
    }
    CPU_WORKCLOCK(12);
    if (write) {
        // This board has fixed APIC pages and no x2APIC.
        if (CPU_EDX || (CPU_EAX & ~(RS_BSP | RS_APIC_ENABLE)) != RS_LAPIC_BASE)
            EXCEPTION(GP_EXCEPTION, 0);
        c->base = (c->base & ~RS_APIC_ENABLE) | (CPU_EAX & RS_APIC_ENABLE);
    } else {
        CPU_EAX = c->base;
        CPU_EDX = 0;
    }
    return true;
}

bool rs_mp_pic(void) { return rs_lapic_pic(&bus); }
bool rs_mp_idle_slices(void) { return idle_quantum && rs_apic_active && rs_mp_count == 2; }
void rs_mp_line(unsigned irq, bool raised) { rs_ioapic_line(&bus, irq, raised); }

uint32_t rs_mp_read(uint32_t address)
{
    if (address < RS_LAPIC_BASE) return rs_ioapic_read(&bus, address & 4095);
    if (!(bus.cpu[rs_mp_id].base & RS_APIC_ENABLE)) return UINT32_MAX;
    if ((address & 4095) == 0x390) sync_timer(rs_mp_id, clock_now());
    return rs_lapic_read(&bus, rs_mp_id, address & 4095);
}

void rs_mp_write(uint32_t address, uint32_t value)
{
    unsigned off = address & 4095;
    if (address < RS_LAPIC_BASE) {
        rs_ioapic_write(&bus, off, value);
    } else if (bus.cpu[rs_mp_id].base & RS_APIC_ENABLE) {
        sync_timer(rs_mp_id, clock_now());
        rs_lapic_write(&bus, rs_mp_id, off, value);
        if (off == 0x300) rs_mp_ipis++;
        if (off == 0x300 || off == 0x380 || off == 0x80 || off == 0xb0)
            IRQCHECKTERM();
    }
}

static bool paired_loop(void);

bool rs_mp_enter(void)
{
    int vector = rs_lapic_ack(&bus, rs_mp_id, CPU_isEI != 0);
    if (vector >= 0) {
        CPU_INTERRUPT(vector, 0);
        if (CPU_REMCLOCK <= 0) return false;
    }
    if (rs_mp_id && CPU_STAT_HLT) {
        CPU_HALT();
        return false;
    }
    if (rs_mp_count == 2 && CPU_STAT_USER_MODE && paired_loop()) return false;
    return true;
}

static bool batch(void)
{
    if (!rs_backedge[0] || dmac.working || CPU_REMCLOCK <= 0 || CPU_REMCLOCK > CPU_BASECLOCK)
        return false;
    RSParticipant active[RS_CPUS];
    unsigned n = 0;
    // An accepted loop cannot issue an IPI, access a device or change IF.
    // Stop at or before the next timer expiry. Never speculate across an
    // already pending interrupt or the BSP's virtual wire PIC service.
    int32_t span = CPU_BASECLOCK;
    if (span > 1024 * QUANTUM) span = 1024 * QUANTUM;
    for (unsigned i = 0; i < rs_mp_count; ++i) {
        const RSLocal *c = &bus.cpu[i];
        if (c->state == RS_WAIT_SIPI) continue;
        if (c->state != RS_ONLINE) return false;
        I386STAT *cpu = i ? &slot[i].state : &CPU_STATSAVE;
        bool enabled = (cpu->cpu_regs.eflags.d & I_FLAG) != 0;
        if ((!i && enabled && rs_lapic_pic(&bus)) || rs_lapic_pending(c, enabled)) return false;
        uint64_t next = rs_local_deadline(c);
        if (next < (unsigned)span) span = (int32_t)next;
        // A halted AP cannot change memory until it wakes. Its local
        // timer above still limits the window of all other CPUs.
        if (i && cpu->cpu_stat.hlt) continue;
        if (!rs_backedge[i]) return false;
        int32_t ahead = i ? slot[i].ahead : CPU_BASECLOCK - CPU_REMCLOCK;
        active[n++] = (RSParticipant){cpu, i, ahead};
    }
    // Preserve the same interleave boundary on both sides of the group.
    span &= ~(QUANTUM - 1);
    span = rs_batch(active, n, span);
    if (!span) return false;
    CPU_BASECLOCK = span;
    CPU_REMCLOCK = span - active[0].ahead;
    for (unsigned i = 1; i < n; ++i) slot[active[i].id].ahead = active[i].ahead;
    return true;
}

extern uint8_t * MEMCALL cpu_rs_mp_page(unsigned, uint32_t, int, int);
typedef struct { const CPU_STAT *state; unsigned id; } IdleCPU;

static const uint8_t *idle_page(const void *context, unsigned seg, uint32_t at,
                                unsigned size, bool store)
{
    const IdleCPU *p = context;
    const descriptor_t *s = &p->state->sreg[seg];
    uint32_t a = s->u.seg.segbase + at;
    if (!SEG_IS_VALID(s) || !SEG_IS_PRESENT(s) || SEG_IS_SYSTEM(s) ||
        at > s->u.seg.limit || size - 1 > s->u.seg.limit - at ||
        (a & CPU_PAGE_MASK) + size > CPU_PAGE_SIZE) return NULL;
    if (seg != RS_CS && (SEG_IS_CODE(s) || SEG_IS_EXPANDDOWN_DATA(s) ||
                         (store && !SEG_IS_WRITABLE_DATA(s)))) return NULL;
    int access = seg == RS_CS ? CPU_PAGE_READ_CODE : store ? CPU_PAGE_WRITE_DATA : CPU_PAGE_READ_DATA;
    const uint8_t *ptr = cpu_rs_mp_page(p->id, a, access, p->state->page_wp);
    if (!ptr) return NULL;
    IdleCheck *proof = &checks[p->id];
    if (proof->count == sizeof(proof->reads) / sizeof(proof->reads[0])) return NULL;
    proof->reads[proof->count++] = (RSIdleRead){a, 0, (uint16_t)size, access};
    return ptr;
}

// No guest, worker or device runs between the read-only probe and this
// snapshot. A missing mapping or a full buffer simply declines the proof.
static bool snapshot_idle(IdleCheck *proof, unsigned id, int wp)
{
    proof->count = rs_idle_compact(proof->reads, proof->count, CPU_PAGE_SIZE);
    unsigned used = 0;
    for (unsigned j = 0; j < proof->count; ++j) {
        RSIdleRead *r = &proof->reads[j];
        const uint8_t *ptr = cpu_rs_mp_page(id, r->linear, r->access, wp);
        if (!ptr || used + r->size > sizeof(proof->bytes)) return false;
        r->index = (uint16_t)used;
        memcpy(proof->bytes + used, ptr, r->size);
        used += r->size;
    }
    return true;
}

// A reuse usually compares equal. Compare the exact same prefix as
// retirement, including padding. The last vector ends before the FPU.
static inline bool same_idle_input(const IdleCheck *proof, const I386STAT *cpu)
{
#if defined(__aarch64__) && !defined(RS_NO_NEON)
    _Static_assert(IDLE_STATE >= 16, "idle state must contain a full vector");
    const uint8_t *a = proof->input, *b = (const uint8_t *)cpu;
    if (memcmp(a, b, 16)) return false;
    uint8x16_t diff = vdupq_n_u8(0);
#if defined(__clang__)
#pragma clang loop unroll(full)
#endif
    for (size_t i = 16; i <= IDLE_STATE - 16; i += 16)
        diff = vorrq_u8(diff, veorq_u8(vld1q_u8(a + i), vld1q_u8(b + i)));
    if (IDLE_STATE % 16) {
        size_t i = IDLE_STATE - 16;
        diff = vorrq_u8(diff, veorq_u8(vld1q_u8(a + i), vld1q_u8(b + i)));
    }
    return vmaxvq_u8(diff) == 0;
#else
    return memcmp(proof->input, cpu, IDLE_STATE) == 0;
#endif
}

// Use overlapping ends only within one validated span. Never read an
// extra byte, even when the following page happens to be ordinary RAM.
static inline bool same_idle_bytes(const uint8_t *a, const uint8_t *b, unsigned n)
{
    if (n == 4) return !memcmp(a, b, 4);
    if (n >= 8 && n <= 16) return !memcmp(a, b, 8) && !memcmp(a + n - 8, b + n - 8, 8);
    if (n > 16 && n <= 32) return !memcmp(a, b, 16) && !memcmp(a + n - 16, b + n - 16, 16);
    return !memcmp(a, b, n);
}

static bool matches(const IdleCheck *proof, unsigned id, const I386STAT *cpu)
{
    if (!same_idle_input(proof, cpu)) return false;
    for (unsigned j = 0; j < proof->count; ) {
        const RSIdleRead *r = &proof->reads[j];
        const uint8_t *page = cpu_rs_mp_page(id, r->linear & ~CPU_PAGE_MASK,
                                             r->access, cpu->cpu_stat.page_wp);
        if (!page) return false;
        // Reuse this lookup only within this invocation and access class.
        do {
            const uint8_t *ptr = page + (r->linear & CPU_PAGE_MASK);
            const uint8_t *saved = proof->bytes + r->index;
            if (!same_idle_bytes(saved, ptr, r->size)) return false;
            if (++j == proof->count) break;
            ++r;
        } while (r->access == r[-1].access && (r->linear ^ r[-1].linear) < CPU_PAGE_SIZE);
    }
    return true;
}

// Learning requires a normal retirement at exactly the predicted
// boundary. A failed probe never creates a skip, even on its first hit.
static void learn_idle(const I386STAT *cpu, unsigned id, int32_t ahead, int32_t budget, uint32_t pci)
{
    const CPU_REGS *r = &cpu->cpu_regs;
    const CPU_STAT *s = &cpu->cpu_stat;
    const descriptor_t *cs = &s->sreg[RS_CS];
    IdleCheck *proof = &checks[id];
    proof->ticks = proof->pending = 0;
    if ((r->eflags.d & (T_FLAG | RF_FLAG)) || !s->protected_mode || !s->paging ||
        s->vm86 || s->user_mode || !s->ss_32 || !cpu->cpu_inst_default.op_32 ||
        !cpu->cpu_inst_default.as_32 || !SEG_IS_CODE(cs) || cs->rpl ||
        cs->u.seg.segbase || cs->u.seg.limit != UINT32_MAX || s->trap || s->bp ||
        s->bp_ev || s->nerror || s->resetreq || s->hlt || s->backout_sp) return;
    uint32_t pc = r->eip.d;
    if ((pc & CPU_PAGE_MASK) < 2) return;
    const uint8_t *prefix = cpu_rs_mp_page(id, pc - 2, CPU_PAGE_READ_CODE, s->page_wp);
    if (!prefix || prefix[0] != 0xfb || prefix[1] != 0x90) return;
    IdleCPU context = { s, id };
    RSIdleView v = { .pc = pc, .flags = {r->eflags.d & 255, s->ovflag}, .pci_entry = pci, .issue = rs_issue,
                     .context = &context, .borrow = idle_page };
    memcpy(v.reg, r->reg, sizeof(v.reg));
    proof->count = 0;
    int32_t ticks = (int32_t)rs_idle_period(&v);
    if (!ticks || ticks > budget || !snapshot_idle(proof, id, s->page_wp)) return;
    memcpy(proof->input, cpu, IDLE_STATE);
    proof->pci = pci;
    proof->ticks = ticks;
    proof->pending = ahead + ticks;
}

static inline int32_t idle_period(const I386STAT *cpu, unsigned id, int32_t ahead,
                                  int32_t window, bool learn)
{
    const CPU_REGS *r = &cpu->cpu_regs;
    // ia32a20enable flushes the running CPU's TLB. Only a second CPU
    // needs restore() to invalidate borrowed translations after an A20
    // change. A one-CPU MPS board never switches contexts.
    if (r->prev_eip.d + 1 != r->eip.d || !(r->eflags.d & I_FLAG) || ahead < 0 || ahead >= window ||
        !idle_enabled || !rs_runtime.jit || (rs_boost.shift && !rs_boost.sliced) || !rs_modern() ||
        CPU_ADRSMASK != UINT32_MAX || (rs_mp_count > 1 && previous_mask != CPU_ADRSMASK) || dmac.working ||
        bus.cpu[id].state != RS_ONLINE || rs_lapic_pending(&bus.cpu[id], true)) return 0;
    IdleCheck *proof = &checks[id];
    uint32_t pci = 0;
#if defined(SUPPORT_PCI)
    pci = pcidev.bios32entrypoint;
#endif
    if (proof->ticks && !proof->pending && proof->pci == pci && matches(proof, id, cpu))
        return proof->ticks <= window - ahead ? proof->ticks : 0;
    if (learn) learn_idle(cpu, id, ahead, window - ahead, pci);
    return 0;
}

static inline void retire_idle(unsigned id, int32_t used)
{
    IdleCheck *p = &checks[id];
    if (p->pending) {
        if (p->pending != used || CPU_REMCLOCK || !same_idle_input(p, &CPU_STATSAVE))
            p->ticks = 0;
        p->pending = 0;
    }
}

// One proven BSP period ends at its STI shadow, as in IRQCHECKTERM.
// If every AP has the same period and no debt, all of the following
// complete windows are identical. Include neither a partial period
// nor any time beyond the earliest board or local timer event.
static bool group_idle(int32_t ahead, int32_t ticks)
{
    int32_t limit = CPU_BASECLOCK;
    if (g_nevent.waitevents || pccore.multiple != pccore.maxmultiple || limit - ahead < ticks * 2)
        return false;
    unsigned active = 0;
    for (unsigned i = 0; i < rs_mp_count; ++i) {
        uint64_t next = rs_local_deadline(&bus.cpu[i]);
        if (next < (unsigned)limit) limit = (int32_t)next;
        if (limit - ahead < ticks * 2) return false;
        if (!i || bus.cpu[i].state == RS_WAIT_SIPI) continue;
        if (slot[i].ahead || bus.cpu[i].state != RS_ONLINE) return false;
        // Match the serial dispatcher. A halted CPU without a pending
        // wakeup retires no instructions. Its timer still bounds the
        // window above and advances with every other local timer.
        if (!runnable(i)) continue;
        if (idle_period(&slot[i].state, i, 0, ticks, false) != ticks) return false;
        ++active;
    }
    unsigned periods = (unsigned)((limit - ahead) / ticks);
    CPU_BASECLOCK = (int32_t)periods * ticks;
    CPU_REMCLOCK = -ahead;
    rs_mp_slices += (uint64_t)periods * active;
    rs_runtime.idle_periods += periods;
    rs_runtime.idle_clocks += CPU_BASECLOCK;
    rs_runtime.idle_bsp++;
    grouped = true;
    return true;
}

static void advance_idle(int32_t ahead, int32_t ticks, unsigned count)
{
    // A long slice for one idle CPU need not prevent combining two
    // identical, verified loops. A BSP lead shorter than one period
    // is preserved: the AP completes as many whole periods and
    // shortens the window by exactly that lead. Recheck the AP's
    // inputs and both timer limits before skipping it.
    if ((count == 1 || (ahead < ticks && !slot[1].ahead && checks[1].ticks == ticks)) &&
        group_idle(ahead, ticks)) return;
    CPU_BASECLOCK = ahead + (int32_t)count * ticks;
    CPU_REMCLOCK = 0;
    rs_runtime.idle_bsp += count;
}

// One dispatch only. No cached addresses, no state file dependency.
// A nonzero bsp_period means CPU 0 has already retired a proven idle
// period and CPU 1 is about to execute. Otherwise CPU 0 goes first.
static struct {
    int32_t limit, initial, bsp_period, extra_bsp;
} pair;

// Check each physical store against the peer's code, reads and
// call/return stack slot, including aliases in separate address spaces.
bool rs_mp_idle_disjoint(unsigned id, const uint8_t *store, unsigned width)
{
    const IdleCheck *proof = checks + id;
    for (unsigned i = 0; i < proof->count; ++i) {
        const RSIdleRead *r = proof->reads + i;
        const uint8_t *p = cpu_rs_mp_page(id, r->linear, r->access, slot[id].state.cpu_stat.page_wp);
        if (!p || rs_aliases(store, width, p, r->size)) return false;
    }
    return true;
}

// One worker may borrow whole periods of an idle peer. User-mode loops
// enter at dispatch. Only the bounded RAM-to-VRAM copy can enter later.
// The first dispatch is already budgeted. Both local timers and the
// board constrain how much *additional* time is available.
static int32_t pair_window(unsigned *room, bool pixels)
{
    unsigned id = rs_mp_id;
    if (rs_mp_count != 2 || !rs_apic_active || rs_boost.shift || grouped || pair.limit < 2 * QUANTUM ||
        CPU_REMCLOCK <= 0 || id != !!pair.bsp_period ||
        (!pixels && (CPU_REMCLOCK != pair.initial || !CPU_STAT_USER_MODE)) ||
        rs_runtime.vm || !CPU_STAT_PM || !CPU_STAT_PAGING ||
        CPU_STAT_VM86 || CPU_RESETREQ || CPU_TRAP || (CPU_EFLAG & (T_FLAG | RF_FLAG)) ||
        CPU_STATSAVE.cpu_stat.bp || CPU_STATSAVE.cpu_stat.bp_ev || g_nevent.waitevents ||
        rs_mp_pic() || pccore.multiple != pccore.maxmultiple ||
        rs_lapic_pending(&bus.cpu[id], CPU_isEI != 0)) return 0;
    unsigned peer = 1 - id;
    int32_t base = id ? pair.bsp_period : QUANTUM;
    if (CPU_BASECLOCK != base || (!id && slot[1].ahead)) return 0;
    int32_t limit = pair.limit;
    if (limit > 1024 * QUANTUM) limit = 1024 * QUANTUM;
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t next = rs_local_deadline(&bus.cpu[i]);
        if (next < (unsigned)limit) limit = (int32_t)next;
    }
    int32_t ticks = idle_period(&slot[peer].state, peer, 0, base, false);
    if (!ticks || (id && ticks != base) || limit - base < ticks) return 0;
    *room = (unsigned)(limit - base);
    return ticks;
}

static void extend_pair(int32_t ticks, unsigned periods)
{
    // An idle AP shortens the first full quantum to 'ticks'. Carry
    // that debit unchanged; all later periods add 'ticks' to both clocks.
    // With an idle BSP the first period was already charged by advance_idle.
    int32_t extra = (int32_t)periods * ticks;
    if (rs_mp_id) {
        pair.extra_bsp = extra;
        rs_runtime.idle_bsp += periods;
        rs_mp_slices += periods;
    } else {
        grouped = true;
        rs_runtime.idle_ap += periods + 1;
        rs_mp_slices += periods + 1;
    }
    CPU_REMCLOCK += extra + ticks - CPU_BASECLOCK;
    CPU_BASECLOCK = extra + ticks;
}

// Either CPU can enter the kernel copy after earlier instructions.
// Revalidate the idle peer and the current event queue. The live first
// budget is QUANTUM on the BSP, one idle BSP period on the AP.
// The bounded copy has no I/O and only writes VRAM, disjoint from the
// ordinary RAM allowed in the idle proof. Charge time only after success.
uint32_t rs_mp_pixel_copy(uint32_t from, uint32_t to, uint32_t last, uint32_t cost,
                          uint32_t tail, uint32_t *value, unsigned *excess)
{
    if (pair.extra_bsp || CPU_REMCLOCK > pair.initial || rs_runtime.mode != RS_AUTO ||
        bus.cpu[1].state != RS_ONLINE || CPU_STAT_CPL || CPU_STAT_USER_MODE ||
        !g_nevent.readyevents) return 0;
    unsigned room;
    int32_t ticks = pair_window(&room, true);
    if (!ticks || (unsigned)ticks < cost) return 0;
    int32_t next = g_nevent.item[g_nevent.level[0]].clock;
    if (next <= CPU_BASECLOCK) return 0;
    unsigned remaining = (unsigned)(next - CPU_BASECLOCK);
    if (remaining < room) room = remaining;
    RSIdleSpan span = rs_idle_span(CPU_REMCLOCK, ticks, room, cost, tail, last);
    if (!span.runs || !cpu_rs_pixels(from, to, span.runs * 4, value)) return 0;
    // Measure from the original slice. extend_pair also applies the
    // one-time BSP debit when its peer shortens the first quantum.
    *excess = span.runs * cost - ((unsigned)CPU_REMCLOCK + span.periods * (unsigned)ticks);
    extend_pair(ticks, span.periods);
    return span.runs;
}

// The x87 caller must finish the reported iterations and charge their
// full cost without returning to the decoder.
uint32_t rs_mp_x87_span(uint32_t cost, uint32_t taken, uint32_t last,
                        const uint8_t *store, unsigned width)
{
    unsigned room;
    int32_t ticks = pair_window(&room, false);
    if (!ticks || (unsigned)ticks < cost ||
        (store && !rs_mp_idle_disjoint(1 - rs_mp_id, store, width))) return 0;
    RSIdleSpan span = rs_idle_span(CPU_REMCLOCK, ticks, room, cost, taken, last);
    if (!span.runs) return 0;
    extend_pair(ticks, span.periods);
    rs_runtime.idle_x87[rs_mp_id] += span.periods;
    return span.runs;
}

// After interrupt delivery and before the first instruction. A stale
// loop hint or a partial attempt must leave the original slice intact.
static bool paired_loop(void)
{
    unsigned id = rs_mp_id, room;
    const RSBlock *b = rs_backedge[id];
    if (!b || CPU_EIP - b->tag >= b->plan.size || !b->plan.loop ||
        !checks[1 - id].ticks || rs_runtime.mode != RS_AUTO) return false;
    int32_t ticks = pair_window(&room, false), spent;
    if (!ticks) return false;
    unsigned periods = rs_idle_job(id, (unsigned)ticks, room, &spent);
    if (!periods) return false;
    extend_pair(ticks, periods);
    CPU_REMCLOCK -= spent;
    rs_runtime.idle_jit[id] += periods;
    return true;
}

// Alternate interleave for two processors. Complete several verified
// idle loops while the paged peer is still parked. No guest or
// device code runs between the proof and retirement. The resulting
// time is debt if the peer subsequently shortens this dispatch.
static unsigned idle_dispatch(unsigned peer, unsigned ticks, int32_t ahead)
{
    if (!idle_quantum || rs_mp_count != 2 || !rs_apic_active || !rs_runtime.jit ||
        rs_runtime.vm || (rs_runtime.mode != RS_AUTO && rs_runtime.mode != RS_TURBO) ||
        !ticks || ahead < 0 ||
        g_nevent.waitevents || rs_mp_pic() || pccore.multiple != pccore.maxmultiple ||
        bus.cpu[peer].state != RS_ONLINE || rs_lapic_pending(&bus.cpu[peer], true)) return 1;
    const I386STAT *cpu = peer ? &slot[peer].state : &CPU_STATSAVE;
    const CPU_STAT *s = &cpu->cpu_stat;
    if (!s->protected_mode || !s->paging || s->vm86 || s->hlt ||
        s->trap || s->bp || s->bp_ev || s->resetreq || !(cpu->cpu_regs.eflags.d & I_FLAG) ||
        (cpu->cpu_regs.eflags.d & (T_FLAG | RF_FLAG))) return 1;
    unsigned limit = CPU_BASECLOCK;
    if (limit > idle_quantum) limit = idle_quantum;
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t next = rs_local_deadline(&bus.cpu[i]);
        if (next < limit) limit = (unsigned)next;
    }
    unsigned periods = rs_idle_group(ticks, (unsigned)ahead, limit);
    return periods > 1 ? periods : 1;
}

// A real HLT leaves -1 in CPU_REMCLOCK. Keep that convention, including
// the AP's untouched debt, by executing the ordinary halt path once for
// a whole number of empty quanta. Never round a timer expiry up. Its
// final partial quantum is handled by the original dispatcher.
static bool halted_window(void)
{
    if (!idle_enabled || CPU_BASECLOCK < 2 * QUANTUM ||
        CPU_REMCLOCK < CPU_BASECLOCK - 1 || CPU_REMCLOCK > CPU_BASECLOCK ||
        CPU_RESETREQ || CPU_TRAP || dmac.working || g_nevent.waitevents ||
        pccore.multiple != pccore.maxmultiple || rs_mp_pic()) return false;
    uint64_t next = UINT64_MAX;
    for (unsigned i = 0; i < rs_mp_count; ++i) {
        const RSLocal *c = &bus.cpu[i];
        if (i && c->state == RS_WAIT_SIPI) continue;
        const I386STAT *cpu = i ? &slot[i].state : &CPU_STATSAVE;
        if (c->state != RS_ONLINE || !cpu->cpu_stat.hlt ||
            rs_lapic_pending(c, (cpu->cpu_regs.eflags.d & I_FLAG) != 0)) return false;
        uint64_t deadline = rs_local_deadline(c);
        if (deadline < next) next = deadline;
    }
    // With no local timer the ordinary scheduler already gives the BSP
    // the entire board window, including its tail.
    if (next == UINT64_MAX || next < 2 * QUANTUM) return false;
    int32_t span = next < (unsigned)CPU_BASECLOCK ? (int32_t)next : CPU_BASECLOCK;
    span &= ~(QUANTUM - 1);
    rs_runtime.halt_saved += (unsigned)span / QUANTUM - 1;
    CPU_REMCLOCK -= CPU_BASECLOCK - span;
    CPU_BASECLOCK = span;
    return true;
}

void rs_mp_limit(void)
{
    grouped = false;
    pair.limit = CPU_BASECLOCK;
    pair.initial = pair.bsp_period = pair.extra_bsp = 0;
    if (CPU_REMCLOCK > 0 && CPU_REMCLOCK <= CPU_BASECLOCK &&
        CPU_PREV_EIP + 1 == CPU_EIP && !rs_mp_pic()) {
        int32_t ahead = CPU_BASECLOCK - CPU_REMCLOCK;
        int32_t budget = CPU_BASECLOCK > QUANTUM ? QUANTUM : CPU_BASECLOCK;
        int32_t ticks = idle_period(&CPU_STATSAVE, 0, ahead, budget, true);
        if (ticks) {
            unsigned periods = idle_dispatch(1, (unsigned)ticks, ahead);
            advance_idle(ahead, ticks, periods);
            if (periods == 1 && !ahead && !grouped && rs_mp_count == 2) {
                pair.bsp_period = ticks;
                pair.initial = ticks - slot[1].ahead;
            }
            return;
        }
    }
    // A uniprocessor OS need not pay for empty time slices on parked APs.
    if (CPU_BASECLOCK <= QUANTUM) return;
    if (CPU_STAT_HLT && halted_window()) return;
    if (CPU_BASECLOCK >= 4 * QUANTUM && batch()) return;
    for (unsigned i = 0; i < rs_mp_count; ++i) {
        const RSLocal *c = &bus.cpu[i];
        if (c->current || (i && (c->state == RS_STARTING ||
                                (c->state == RS_ONLINE && runnable(i))))) {
            CPU_REMCLOCK -= CPU_BASECLOCK - QUANTUM;
            CPU_BASECLOCK = QUANTUM;
            pair.initial = CPU_REMCLOCK;
            break;
        }
    }
}

// Only SYSENTER and TSC_AUX are live in this MSR format. Keep the BSP's
// reserved words in i386msr and each AP's in its save record. They are
// preserved across a state round trip without copying them on every slice.
static inline void transfer_msr(I386MSR *dst, const I386MSR *src)
{
    dst->version = src->version;
    dst->reg = src->reg;
    dst->regs[AUX_SLOT] = src->regs[AUX_SLOT];
}

// Only the active CPU and a separate slot are ever copied. Avoid a
// library call for the fixed-size prefix on Arm64. No register bank
// is assumed clean, including the x87 and SIMD state on an idle peer.
static inline void switch_registers(I386STAT *dst, const I386STAT *src)
{
#ifdef RS_INLINE_CPU_COPY
    __builtin_memcpy_inline(dst, src, offsetof(I386STAT, cpu_type));
#else
    memcpy(dst, src, offsetof(I386STAT, cpu_type));
#endif
}

// I386STAT has both private state and board state. Keep A20, ITF and
// memory bank selection global, and retain the current physical clock.
// No GPR pointers move: NP2kai's single-instruction services refer to this
// same active register file. Cold TLBs are selected before initialisation.
static void save(unsigned i)
{
    switch_registers(&slot[i].state, &CPU_STATSAVE);
    transfer_msr(&slot[i].msr, &i386msr);
}

static inline void select_context(void)
{
    rs_x87_select();
#if defined(USE_CPU_EIPMASK)
    CPU_EIPMASK = CPU_STATSAVE.cpu_inst_default.op_32 ? UINT32_MAX : UINT16_MAX;
#endif
#if defined(USE_CPU_MODRMPREFETCH)
    opCache = 0;
#endif
}

static void restore(unsigned i)
{
    uint32_t mask = CPU_ADRSMASK;
    rs_mp_id = i;
    switch_registers(&CPU_STATSAVE, &slot[i].state);
    CPU_ADRSMASK = mask;
    transfer_msr(&i386msr, &slot[i].msr);
    select_context();
    if (previous_mask != mask) {
        previous_mask = mask;
        rs_mp_tlb_clear();
    } else rs_mp_tlb_select();
}

static void start(unsigned i)
{
    RSLocal *c = &bus.cpu[i];
    checks[i].ticks = checks[i].pending = 0;
    uint32_t mask = CPU_ADRSMASK;
#if defined(USE_TSC)
    uint64_t stamp = CPU_MSR_TSC;
#endif
    rs_mp_id = i;
    memset(&CPU_STATSAVE, 0, offsetof(I386STAT, cpu_type));
    slot[i].msr = (I386MSR){.version = I386MSR_VERSION};
    transfer_msr(&i386msr, &slot[i].msr);
    ia32_initreg();
    CPU_ADRSMASK = mask;
#if defined(USE_TSC)
    CPU_MSR_TSC = stamp;
#endif
    LOAD_SEGREG(CPU_CS_INDEX, (uint16_t)c->vector << 8);
    CPU_EIP = 0;
    CPU_EDX = RS_MODEL_SIGNATURE;
    c->state = RS_ONLINE;
    slot[i].ahead = 0;
    rs_mp_starts++;
}

// If the BSP finished an idle period or halted, can the same AP run
// the next slice without round-tripping both full register banks?
// The AP may have modified anything. Re-prove the BSP after *each*
// ia32() return. No guest code runs between this check and that slice.
static bool retain_ap(void)
{
#if defined(SUPPORT_MULTITHREAD) || defined(SUPPORT_ASYNC_CPU) || defined(TRACE) || defined(NP2_WIN)
    return false;
#else
    if (rs_boost.shift) return false;
    // When CPU 0 is sleeping the BSP cannot issue stores or IPIs.
    // It still owns the board TSC prepayment and one tick of HLT debt.
    bool halt = !pair.bsp_period;
    int32_t ticks = halt ? QUANTUM : pair.bsp_period;
    if (halt) {
        const I386STAT *bsp = &slot[0].state;
        if (!idle_enabled || !rs_runtime.jit || rs_runtime.mode != RS_AUTO ||
            !bsp->cpu_stat.hlt || bsp->cpu_stat.resetreq ||
            bsp->cpu_stat.trap || bsp->cpu_stat.bp || bsp->cpu_stat.bp_ev ||
            (bsp->cpu_regs.eflags.d & (T_FLAG | RF_FLAG)) ||
            bus.cpu[0].state != RS_ONLINE ||
            rs_lapic_pending(&bus.cpu[0], true) || dmac.working ||
            previous_mask != CPU_ADRSMASK || checks[0].pending) return false;
    }
    if (CPU_BASECLOCK != ticks || pair.extra_bsp || CPU_REMCLOCK > 0 ||
        CPU_REMCLOCK <= -ticks || !CPU_STAT_PM || !CPU_STAT_PAGING || !CPU_STAT_USER_MODE ||
        CPU_STAT_VM86 || CPU_TRAP || CPU_STATSAVE.cpu_stat.bp || CPU_STATSAVE.cpu_stat.bp_ev ||
        CPU_RESETREQ || CPU_STAT_HLT || CPU_PREV_EIP + 1 == CPU_EIP ||
        !rs_apic_active || rs_mp_count != 2 || rs_mp_id != 1 || rs_runtime.vm ||
        checks[1].pending || bus.cpu[1].state != RS_ONLINE || rs_mp_pic() || !pcstat.screendispflag ||
        pccore.multiple != pccore.maxmultiple || g_nevent.waitevents ||
        rs_lapic_pending(&bus.cpu[1], CPU_isEI != 0)) return false;
#ifdef USE_TSC
    if (rs_tsc_credit != (unsigned)ticks) return false;
#endif
    if (rs_local_deadline(&bus.cpu[0]) <= (unsigned)ticks ||
        rs_local_deadline(&bus.cpu[1]) <= (unsigned)ticks) return false;

    // nevent_progress below must not fire a handler or end a frame
    // while the AP's registers are selected. A complete interval must
    // remain for the BSP. Do not rely on the ordering of long deadlines.
    bool frame = false;
    for (unsigned i = 0; i < g_nevent.readyevents; ++i) {
        NEVENTID id = g_nevent.level[i];
        if (g_nevent.item[id].clock < 2 * ticks) return false;
        frame |= id == NEVENT_FLAMES;
    }
    if (!frame || (!halt && idle_period(&slot[0].state, 0, 0, ticks, false) != ticks)) return false;

    // Same end-of-slice clocks as pccore_exec, then the same next
    // budget. The prepaid TSC adjustment cancels since baseclk == ticks.
    slot[1].ahead = -CPU_REMCLOCK;
    elapsed += (uint32_t)ticks;
    sync_timer(0, elapsed);
    sync_timer(1, elapsed);
    CPU_REMCLOCK = halt ? -1 : 0;
#ifdef SUPPORT_HRTIMER
    upd4990_hrtimer_count();
#endif
    nevent_progress();
    pair.limit = CPU_BASECLOCK;
    pair.initial = ticks - slot[1].ahead;
    CPU_REMCLOCK = pair.initial;
    CPU_BASECLOCK = ticks;
#ifdef USE_TSC
    CPU_MSR_TSC += (uint32_t)ticks;
#endif
    select_context();
    rs_mp_tlb_select();
    if (halt) rs_runtime.halt_retained++;
    else {
        rs_runtime.idle_bsp++;
        rs_runtime.idle_retained++;
    }
    return true;
#endif
}

void rs_mp_advance(void)
{
    int32_t window = CPU_BASECLOCK;
    if (window <= 0) return;
    int32_t done[RS_CPUS] = {CPU_BASECLOCK - CPU_REMCLOCK};
    retire_idle(0, done[0]);
    bool saved = false, advanced = false;
    for (unsigned i = 1; !grouped && i < rs_mp_count; ++i) {
        RSLocal *c = &bus.cpu[i];
        if (c->state == RS_WAIT_SIPI) continue;
        if (c->state == RS_ONLINE && !runnable(i)) {
            done[i] = slot[i].ahead;
            continue;
        }
        advanced = true;
        int32_t ticks = idle_period(&slot[i].state, i, slot[i].ahead, CPU_BASECLOCK, true);
        if (ticks) {
            // Recheck after the preceding CPU. It may have changed the
            // data, code, mapping, reset state or sent an IPI.
            unsigned periods = idle_dispatch(0, (unsigned)ticks, slot[i].ahead);
            done[i] = CPU_BASECLOCK = slot[i].ahead + (int32_t)periods * ticks;
            rs_mp_slices += periods;
            rs_runtime.idle_ap += periods;
            continue;
        }
        if (!saved) {
            save(0);
            saved = true;
        }
        // A SIPI is a boundary. Set CS:IP now and issue the first
        // instruction on the following slice, never before the IPI.
        if (c->state == RS_STARTING) {
            start(i);
            save(i);
            continue;
        }
        restore(i);
        CPU_REMCLOCK = CPU_BASECLOCK - slot[i].ahead;
        if (CPU_REMCLOCK > 0) {
            do {
                rs_mp_slices++;
                ia32();
            } while ((pair.bsp_period || (done[0] == QUANTUM + 1 &&
                       slot[0].state.cpu_stat.hlt)) && retain_ap());
        }
        // If a device or IRQCHECKTERM shortened this event, time already
        // spent by its other CPUs is debited on their next dispatch.
        done[i] = CPU_BASECLOCK - CPU_REMCLOCK;
        retire_idle(i, done[i]);
        if (CPU_RESETREQ) {
            c->state = RS_WAIT_SIPI;
            CPU_RESETREQ = 0;
        }
        save(i);
    }
    if (saved) restore(0);
    if (advanced) {
        CPU_REMCLOCK = CPU_BASECLOCK - done[0] - pair.extra_bsp;
        for (unsigned i = 1; i < rs_mp_count; ++i)
            slot[i].ahead = done[i] > CPU_BASECLOCK ? done[i] - CPU_BASECLOCK : 0;
    }
    if (CPU_BASECLOCK > 0) {
        elapsed += (uint32_t)CPU_BASECLOCK;
        for (unsigned i = 0; i < rs_mp_count; ++i) sync_timer(i, elapsed);
    }
}

// Only the BSP is represented in the ordinary NP2kai CPU and MSR records.
// Save its local timer and TSC offset, not a second copy of its registers.
// Like I386STAT, this record is for the same build ABI. It never contains
// I386EXT, a TLB entry, host pointer, JIT code or hardware vCPU handle.
typedef struct {
    RSFabric fabric;
    uint64_t ticks, starts, slices, ipis;
    uint64_t bsp_tick, bsp_bias;
    Processor ap[RS_CPUS - 1];
} Package;

static uint32_t checksum(const Package *image)
{
    const uint8_t *p = (const uint8_t *)(const void *)image;
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < sizeof(*image); ++i) crc = rs_crc32c(crc, p[i], 1);
    return ~crc;
}

void rs_mp_unplug(void)
{
    // A state without an MP record has no APIC board. Drop any old
    // processors and pending interrupts before restoring optional state.
    rs_mp_count = 1;
    rs_apic_active = false;
    rs_mp_starts = rs_mp_slices = rs_mp_ipis = 0;
    rs_tsc_credit = 0;
    rs_mp_shutdown_reset();
}

bool rs_mp_save(STFLAGH file)
{
    if (rs_mp_id || !rs_apic_active || bus.count != rs_mp_count) return false;
    Package image;
    memset(&image, 0, sizeof(image));
    image.fabric = bus;
    image.ticks = elapsed;
    image.starts = rs_mp_starts;
    image.slices = rs_mp_slices;
    image.ipis = rs_mp_ipis;
    image.bsp_tick = slot[0].last_tick;
    image.bsp_bias = slot[0].tsc_bias;
    memcpy(image.ap, slot + 1, sizeof(Processor) * (rs_mp_count - 1));
    uint32_t crc = checksum(&image);
    return !statflag_write(file, &image, sizeof(image)) &&
           !statflag_write(file, &crc, sizeof(crc));
}

static bool valid_package(const Package *image)
{
    const RSFabric *f = &image->fabric;
    if (!rs_valid_count(f->count) || f->last >= f->count ||
        f->io_id > 15 || f->cpu[0].state != RS_ONLINE) return false;
    for (unsigned i = 0; i < f->count; ++i) {
        const RSLocal *c = &f->cpu[i];
        if (c->state > RS_ONLINE || c->phase > 127 || (c->divider & ~11u) ||
            (c->base & ~RS_APIC_ENABLE) != (RS_LAPIC_BASE | (i ? 0 : RS_BSP))) return false;
        if (!i || c->state != RS_ONLINE) continue;
        const Processor *p = &image->ap[i - 1];
        const I386STAT *s = &p->state;
        if (p->ahead < 0 || p->ahead > 0x1000000 ||
            s->cpu_inst_default.op_32 > 1 || s->cpu_inst_default.as_32 > 1 ||
            s->cpu_inst.op_32 > 1 || s->cpu_inst.as_32 > 1 ||
            (s->cpu_inst.seg_used && s->cpu_inst.seg_base >= CPU_SEGREG_NUM) ||
            s->cpu_stat.ss_32 > 1 || s->cpu_stat.sreg[CPU_CS_INDEX].dpl > 3 ||
            p->msr.version != I386MSR_VERSION) return false;
#if defined(USE_FPU)
        if (s->fpu_stat.top >= 8) return false;
#endif
    }
    return true;
}

bool rs_mp_load(STFLAGH file, unsigned size, bool restore_state)
{
    Package image;
    uint32_t crc;
    if (size != sizeof(image) + sizeof(crc) ||
        statflag_read(file, &image, sizeof(image)) || statflag_read(file, &crc, sizeof(crc)) ||
        crc != checksum(&image) || !valid_package(&image)) return false;
    if (restore_state) {
        if (!rs_modern() || rs_mp_id) return false;
        memset(checks, 0, sizeof(checks));
        grouped = false;
        bus = image.fabric;
        rs_mp_count = bus.count;
        rs_apic_active = true;
        elapsed = image.ticks;
        rs_mp_starts = image.starts;
        rs_mp_slices = image.slices;
        rs_mp_ipis = image.ipis;
        slot[0].last_tick = image.bsp_tick;
        slot[0].tsc_bias = image.bsp_bias;
        memcpy(slot + 1, image.ap, sizeof(image.ap));
        previous_mask = CPU_ADRSMASK;
        rs_mp_tlb_clear();
    }
    return true;
}
