// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Hypervisor.framework runs Arm, not x86. Only RS's bounded, self-contained
// Arm blocks are eligible. The regular JIT does not depend on this module.
#include "host.h"

#if defined(__APPLE__) && defined(__aarch64__)
#include <TargetConditionals.h>
#endif
#if defined(TARGET_OS_OSX) && TARGET_OS_OSX && !defined(NP2A_RS_NO_HV)
#include <Hypervisor/Hypervisor.h>
#include <libkern/OSCacheControl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

// A 16 KiB translation granule, one L2 block for the low 32 MiB of IPA.
// The second stage actually backs three pages only. Use normal memory,
// not the device-memory defaults of an Arm guest with its MMU off.
enum {
    page = 16384, table = page, code = page * 2, data = page * 3,
    entry = 4096, return_stub = 2048
};

_Static_assert(data == RS_VM_FRAME_ADDRESS && RS_HOST_MAX_FRAME <= page, "VM data layout");
struct RSVirtual {
    uint8_t *ram;
    hv_vcpu_t id;
    hv_vcpu_exit_t *reason;
    bool attached;
    bool tso;
    size_t length;
};

void rs_vm_detach(RSVirtual *v)
{
    if (v && v->attached) {
        hv_vcpu_destroy(v->id);
        v->attached = false;
        v->tso = false;
    }
}

void rs_vm_destroy(RSVirtual *v)
{
    if (!v) return;
    rs_vm_detach(v);
    hv_vm_destroy();
    munmap(v->ram, page * 3);
    free(v);
}

RSVirtual *rs_vm_create(void)
{
    if (getpagesize() != page) return NULL;
    RSVirtual *v = calloc(1, sizeof(*v));
    if (!v) return NULL;
    v->ram = mmap(NULL, page * 3, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    if (v->ram == MAP_FAILED) { free(v); return NULL; }
    if (hv_vm_create(NULL) != HV_SUCCESS) {
        munmap(v->ram, page * 3);
        free(v);
        return NULL;
    }
    *(uint64_t *)v->ram = (1u << 10) | (3u << 8) | 1u;
    uint8_t *text = v->ram + page;
    for (int n = 0; n < 2048; n += 128)
        *(uint32_t *)(text + n) = 0xd4000022u; // HVC #1 on guest faults
    *(uint32_t *)(text + return_stub) = 0xd4000002u; // HVC #0 on return
    sys_icache_invalidate(text, entry);
    if (hv_vm_map(v->ram, table, page, HV_MEMORY_READ) ||
        hv_vm_map(text, code, page, HV_MEMORY_READ | HV_MEMORY_EXEC) ||
        hv_vm_map(v->ram + 2 * page, data, page, HV_MEMORY_READ | HV_MEMORY_WRITE)) {
        rs_vm_destroy(v);
        return NULL;
    }
    return v;
}

bool rs_vm_attach(RSVirtual *v, bool prefer_tso)
{
    if (!v || v->attached || hv_vcpu_create(&v->id, &v->reason, NULL)) return false;
    v->attached = true;
    hv_vcpu_t cpu = v->id;
    uint64_t tcr = 32u | (1u<<8) | (1u<<10) | (3u<<12) | (2u<<14)
                 | (32u<<16) | (1u<<23) | (1u<<30);
    uint64_t sctlr;
    if (hv_vcpu_set_sys_reg(cpu, HV_SYS_REG_VBAR_EL1, code) ||
        hv_vcpu_set_sys_reg(cpu, HV_SYS_REG_TTBR0_EL1, table) ||
        hv_vcpu_set_sys_reg(cpu, HV_SYS_REG_MAIR_EL1, 0xffu) ||
        hv_vcpu_set_sys_reg(cpu, HV_SYS_REG_TCR_EL1, tcr) ||
        hv_vcpu_get_sys_reg(cpu, HV_SYS_REG_SCTLR_EL1, &sctlr) ||
        hv_vcpu_set_sys_reg(cpu, HV_SYS_REG_SCTLR_EL1, sctlr | 0x1005u)) {
        rs_vm_detach(v);
        return false;
    }
    // ACTLR_EL1.EnTSO is optional, even on platforms that implement HVF.
    // Never infer availability from a chip name or the presence of Rosetta.
    uint64_t actlr = 0;
    v->tso = prefer_tso && !hv_vcpu_set_sys_reg(cpu, HV_SYS_REG_ACTLR_EL1, 2u) &&
             !hv_vcpu_get_sys_reg(cpu, HV_SYS_REG_ACTLR_EL1, &actlr) && (actlr & 2u);
    return true;
}

bool rs_vm_has_tso(const RSVirtual *v) { return v && v->tso; }

bool rs_vm_run(RSVirtual *v, const uint32_t *words, size_t length,
               void *frame, size_t frame_size)
{
    if (!v || !v->attached || !words || !length || length % 4 ||
        length > RS_HOST_MAX_CODE || !frame || !frame_size ||
        frame_size > RS_HOST_MAX_FRAME) return false;
    uint8_t *text = v->ram + page + entry;
    if (v->length != length || memcmp(text, words, length)) {
        memcpy(text, words, length);
        sys_icache_invalidate(text, length);
        v->length = length;
    }
    uint8_t *state = v->ram + page * 2;
    memcpy(state, frame, frame_size);
    hv_vcpu_t cpu = v->id;
    if (hv_vcpu_set_reg(cpu, HV_REG_PC, code + entry) ||
        hv_vcpu_set_reg(cpu, HV_REG_CPSR, 0x3c5) || // EL1h, DAIF masked
        hv_vcpu_set_reg(cpu, HV_REG_LR, code + return_stub) ||
        hv_vcpu_set_reg(cpu, HV_REG_X0, data) || hv_vcpu_run(cpu) ||
        v->reason->reason != HV_EXIT_REASON_EXCEPTION ||
        (v->reason->exception.syndrome >> 26) != 0x16 ||
        (v->reason->exception.syndrome & 0xffff) != 0) return false;
    memcpy(frame, state, frame_size);
    return true;
}
#else
RSVirtual *rs_vm_create(void) { return NULL; }
void rs_vm_destroy(RSVirtual *v) {}
bool rs_vm_attach(RSVirtual *v, bool prefer_tso) { return false; }
void rs_vm_detach(RSVirtual *v) {}
bool rs_vm_has_tso(const RSVirtual *v) { return false; }
bool rs_vm_run(RSVirtual *v, const uint32_t *words, size_t length,
               void *frame, size_t frame_size) { return false; }
#endif
