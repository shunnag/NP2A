// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// One PC-98, one bus and multiple architectural CPUs. An event advances
// once, irrespective of how many guest processors used its clock budget.
// Switching occurs only after returning from ia32() with no live jump
// target, native frame, guest RAM borrow or partially completed LOCK.
#include "machine.h"
#include "rs_mp.h"
#include "runtime.h"
#include <i386c/ia32/interface.h>
#include <pccore.h>
#include <stdio.h>

unsigned rs_mp_id, rs_mp_count = 1, rs_mp_requested = 1;
uint64_t rs_mp_slices, rs_mp_ipis, rs_mp_starts;
enum { QUANTUM = 1024, MP_ROM = 0xfbe00 };

typedef struct {
    I386STAT state;
    I386MSR msr;
    uint64_t last_tick, tsc_bias;
    int32_t ahead;
} Processor;

static RSFabric bus;
static Processor slot[RS_CPUS];
static uint32_t previous_mask;
static uint64_t elapsed;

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
    if (rs_mp_count > 1) {
        features |= CPU_FEATURE_APIC | CPU_FEATURE_MSR | CPU_FEATURE_HTT;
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
    rs_mp_id = 0;
    rs_fabric_init(&bus, rs_mp_count);
    memset(slot, 0, sizeof(slot));
    previous_mask = CPU_ADRSMASK;
    elapsed = 0;
    rs_mp_tlb_clear();
}

void rs_mp_reset(void)
{
    rs_mp_slices = rs_mp_ipis = rs_mp_starts = 0;
    rs_mp_id = 0;
    rs_mp_count = 1;
    // Only use a known empty range of NP2kai's simulated ROM. Never
    // overwrite a user's BIOS or publish CPUs without a matching table.
    if (rs_mp_requested > 1 && rs_valid_count(rs_mp_requested) && rs_modern() &&
        !(pccore.rom & PCROM_BIOS) && !(pccore.model & PCMODEL_EPSON)) {
        unsigned i = 0;
        while (i < RS_MP_BYTES && mem[MP_ROM + i] == 0) ++i;
        if (i == RS_MP_BYTES) rs_mp_count = rs_mp_requested;
    }
    rs_mp_shutdown_reset();
    if (rs_mp_count > 1) {
        rs_mp_table(mem + MP_ROM, MP_ROM, rs_mp_count, rs_mp_features());
    }
    if (rs_runtime.diagnostics && rs_mp_requested > 1)
        fprintf(stderr, "RS MP reset requested=%u count=%u model=%d firmware=%d\n",
                rs_mp_requested, rs_mp_count, rs_modern(), !!(pccore.rom & PCROM_BIOS));
}

void rs_mp_timestamp(void)
{
    if ((CPU_CR4 & CPU_CR4_TSD) && CPU_STAT_PM && (CPU_STAT_VM86 || CPU_STAT_CPL))
        EXCEPTION(GP_EXCEPTION, 0);
    uint64_t value = clock_now() + slot[rs_mp_id].tsc_bias;
    CPU_EAX = (uint32_t)value;
    CPU_EDX = (uint32_t)(value >> 32);
    CPU_WORKCLOCK(12);
}

bool rs_mp_msr(bool write)
{
    RSLocal *c = &bus.cpu[rs_mp_id];
    if ((CPU_ECX != 0x1b && CPU_ECX != 0x10) || rs_mp_count < 2) return false;
    if (CPU_STAT_PM && (CPU_STAT_VM86 || CPU_STAT_CPL)) { EXCEPTION(GP_EXCEPTION, 0); }
    if (CPU_ECX == 0x10) {
        if (write) {
            slot[rs_mp_id].tsc_bias = ((uint64_t)CPU_EDX << 32 | CPU_EAX) - clock_now();
            CPU_WORKCLOCK(12);
        } else rs_mp_timestamp();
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
    return true;
}

void rs_mp_limit(void)
{
    // An uniprocessor OS need not pay for empty time slices on parked APs.
    if (CPU_BASECLOCK <= QUANTUM) return;
    for (unsigned i = 0; i < rs_mp_count; ++i) {
        const RSLocal *c = &bus.cpu[i];
        if (c->current || (i && (c->state == RS_STARTING ||
                                (c->state == RS_ONLINE && runnable(i))))) {
            CPU_REMCLOCK -= CPU_BASECLOCK - QUANTUM;
            CPU_BASECLOCK = QUANTUM;
            break;
        }
    }
}

// I386STAT has both private state and board state. Keep A20, ITF and
// memory bank selection global, and retain the current physical clock.
// No GPR pointers move: NP2kai's single-instruction services refer to this
// same active register file. Cold TLBs are selected before initialisation.
static void save(unsigned i)
{
    memcpy(&slot[i].state, &CPU_STATSAVE, offsetof(I386STAT, cpu_type));
    slot[i].msr = i386msr;
}

static void restore(unsigned i)
{
    uint32_t mask = CPU_ADRSMASK;
    rs_mp_id = i;
    memcpy(&CPU_STATSAVE, &slot[i].state, offsetof(I386STAT, cpu_type));
    CPU_ADRSMASK = mask;
    i386msr = slot[i].msr;
#if defined(USE_CPU_EIPMASK)
    CPU_EIPMASK = CPU_STATSAVE.cpu_inst_default.op_32 ? UINT32_MAX : UINT16_MAX;
#endif
#if defined(USE_CPU_MODRMPREFETCH)
    opCache = 0;
#endif
    if (previous_mask != mask) {
        previous_mask = mask;
        rs_mp_tlb_clear();
    } else rs_mp_tlb_select();
}

static void start(unsigned i)
{
    RSLocal *c = &bus.cpu[i];
    uint32_t mask = CPU_ADRSMASK;
#if defined(USE_TSC)
    uint64_t stamp = CPU_MSR_TSC;
#endif
    rs_mp_id = i;
    memset(&CPU_STATSAVE, 0, offsetof(I386STAT, cpu_type));
    i386msr = (I386MSR){.version = I386MSR_VERSION};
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

void rs_mp_advance(void)
{
    int32_t window = CPU_BASECLOCK;
    if (window <= 0) return;
    int32_t done[RS_CPUS] = {0};
    bool saved = false;
    for (unsigned i = 1; i < rs_mp_count; ++i) {
        RSLocal *c = &bus.cpu[i];
        if (c->state == RS_WAIT_SIPI) continue;
        if (c->state == RS_ONLINE && !runnable(i)) {
            done[i] = slot[i].ahead;
            continue;
        }
        if (!saved) {
            done[0] = CPU_BASECLOCK - CPU_REMCLOCK;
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
            rs_mp_slices++;
            ia32();
        }
        // If a device or IRQCHECKTERM shortened this event, time already
        // spent by its other CPUs is debited on their next dispatch.
        done[i] = CPU_BASECLOCK - CPU_REMCLOCK;
        if (CPU_RESETREQ) {
            c->state = RS_WAIT_SIPI;
            CPU_RESETREQ = 0;
        }
        save(i);
    }
    if (saved) {
        restore(0);
        CPU_REMCLOCK = CPU_BASECLOCK - done[0];
        for (unsigned i = 1; i < rs_mp_count; ++i)
            slot[i].ahead = done[i] > CPU_BASECLOCK ? done[i] - CPU_BASECLOCK : 0;
    }
    if (CPU_BASECLOCK > 0) {
        elapsed += (uint32_t)CPU_BASECLOCK;
        for (unsigned i = 0; i < rs_mp_count; ++i) sync_timer(i, elapsed);
    }
}
