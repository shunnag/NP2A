// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// The virtual processor package, independent of the host and NP2kai.
#ifndef NP2A_RS_APIC_H
#define NP2A_RS_APIC_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define RS_LAPIC_BASE 0xfee00000u
#define RS_IOAPIC_BASE 0xfec00000u
enum { RS_CPUS = 8, RS_PINS = 16, RS_IO_ID = 8, RS_MP_BYTES = 512 };
enum { RS_WAIT_SIPI, RS_STARTING, RS_ONLINE };
enum { RS_APIC_ENABLE = 1u << 11, RS_BSP = 1u << 8, RS_SW_ENABLE = 1u << 8,
       RS_LEVEL = 1u << 15, RS_MASKED = 1u << 16, RS_PERIODIC = 1u << 17 };

typedef struct {
    uint32_t base, tpr, ldr, dfr, svr, esr, error;
    uint32_t isr[8], irr[8], tmr[8];
    uint32_t icr, target, lvt[6], initial, current, divider, phase;
    uint8_t state, vector, nmi, reserved;
} RSLocal;

typedef struct {
    RSLocal cpu[RS_CPUS];
    uint32_t route[RS_PINS][2], pending[RS_PINS];
    uint32_t lines;
    uint8_t count, select, io_id, last;
} RSFabric;

static inline bool rs_valid_count(unsigned n)
{
    return n && n <= RS_CPUS && !(n & (n - 1));
}

bool rs_fabric_init(RSFabric *, unsigned count);
uint32_t rs_lapic_read(const RSFabric *, unsigned id, unsigned offset);
void rs_lapic_write(RSFabric *, unsigned id, unsigned offset, uint32_t value);
void rs_lapic_tick(RSFabric *, uint32_t clocks);
void rs_local_tick(RSLocal *, uint32_t clocks);
uint64_t rs_local_deadline(const RSLocal *);
bool rs_lapic_pending(const RSLocal *, bool interrupts_enabled);
int rs_lapic_ack(RSFabric *, unsigned id, bool interrupts_enabled);
bool rs_lapic_pic(const RSFabric *);
uint32_t rs_ioapic_read(const RSFabric *, unsigned offset);
void rs_ioapic_write(RSFabric *, unsigned offset, uint32_t value);
void rs_ioapic_line(RSFabric *, unsigned irq, bool raised);
enum { RS_DMI_BYTES = 1536 };
size_t rs_smbios(uint8_t *rom, uint32_t address, unsigned count, uint32_t features,
                 unsigned ext_mib, unsigned clock_hz);
size_t rs_mp_table(uint8_t *dest, uint32_t base, unsigned count, uint32_t features);
#endif
