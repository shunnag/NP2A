// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_MP_H
#define NP2A_RS_MP_H
#include "apic.h"

// Cold-plug is explicit and only takes effect at the next machine reset.
// Ordinary PC-9821 models never see this board extension.
extern unsigned rs_mp_count, rs_mp_id, rs_mp_requested;
extern uint8_t rs_apic_requested;
extern bool rs_apic_active;
extern uint64_t rs_mp_slices, rs_mp_ipis, rs_mp_starts;
extern uint32_t rs_tsc_credit;
struct TagStatFlagHandle;
void rs_mp_unplug(void);
bool rs_mp_save(struct TagStatFlagHandle *);
bool rs_mp_load(struct TagStatFlagHandle *, unsigned size, bool restore);
void rs_mp_reset(void);
void rs_mp_shutdown_reset(void);
void rs_mp_tlb_select(void);
void rs_mp_tlb_clear(void);
void rs_mp_limit(void);
void rs_mp_advance(void);
bool rs_mp_idle_disjoint(unsigned peer, const uint8_t *store, unsigned width);
uint32_t rs_mp_x87_span(uint32_t cost, uint32_t taken, uint32_t last,
                        const uint8_t *store, unsigned width);
uint32_t rs_mp_pixel_copy(uint32_t from, uint32_t to, uint32_t last, uint32_t cost,
                          uint32_t tail, uint32_t *value, unsigned *excess);
bool rs_mp_enter(void);
bool rs_mp_pic(void);
bool rs_mp_idle_slices(void);
void rs_mp_line(unsigned irq, bool raised);
uint32_t rs_mp_read(uint32_t address);
void rs_mp_write(uint32_t address, uint32_t value);
uint32_t rs_mp_features(void);
uint32_t rs_mp_online(void);
bool rs_mp_msr(bool write);
uint64_t rs_mp_device_ticks(void);
uint64_t rs_mp_tsc(void);
void rs_mp_timestamp(bool with_aux);
static inline bool rs_mp_mmio(uint32_t address)
{
    return (address & 0xfffff000u) == RS_LAPIC_BASE || (address & 0xfffff000u) == RS_IOAPIC_BASE;
}
#endif
