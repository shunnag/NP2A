// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Private HVF layout, also used by the two-vCPU ordering experiment.
// Only the regular, copying rs_vm_run() entry is part of the CPU API.
#ifndef NP2A_RS_VM_PRIV_H
#define NP2A_RS_VM_PRIV_H
#include "host.h"
#include <Hypervisor/Hypervisor.h>

// A 16 KiB translation granule, one L2 block for the low 32 MiB of IPA.
// The second stage actually backs three pages only. Use normal memory,
// not the device-memory defaults of an Arm guest with its MMU off.
enum {
    page = 16384, table = page, code = page * 2, data = page * 3,
    entry = 4096, return_stub = 2048
};

_Static_assert(entry + RS_HOST_MAX_CODE <= page, "VM text layout");
_Static_assert(data == RS_VM_FRAME_ADDRESS && RS_HOST_MAX_FRAME <= page, "VM data layout");
struct RSVirtual {
    uint8_t *ram;
    hv_vcpu_t id;
    hv_vcpu_exit_t *reason;
    bool attached;
    bool tso;
    size_t length;
};

static inline bool rs_vm_enter(RSVirtual *v, unsigned offset)
{
    if (!v || !v->attached || offset >= RS_HOST_MAX_CODE || (offset & 3)) return false;
    hv_vcpu_t cpu = v->id;
    if (hv_vcpu_set_reg(cpu, HV_REG_PC, code + entry + offset) ||
        hv_vcpu_set_reg(cpu, HV_REG_CPSR, 0x3c5) || // EL1h, DAIF masked
        hv_vcpu_set_reg(cpu, HV_REG_LR, code + return_stub) ||
        hv_vcpu_set_reg(cpu, HV_REG_X0, data) || hv_vcpu_run(cpu) ||
        v->reason->reason != HV_EXIT_REASON_EXCEPTION ||
        (v->reason->exception.syndrome >> 26) != 0x16 ||
        (v->reason->exception.syndrome & 0xffff) != 0) return false;
    return true;
}
#endif
