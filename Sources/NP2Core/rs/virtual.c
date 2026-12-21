// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Hypervisor.framework runs Arm, not x86. Only RS's bounded, self-contained
// Arm blocks are eligible. The regular JIT does not depend on this module.
#include "host.h"

#if defined(__APPLE__) && defined(__aarch64__)
#include <TargetConditionals.h>
#endif
#if defined(TARGET_OS_OSX) && TARGET_OS_OSX && !defined(NP2A_RS_NO_HV)
#include "vm_priv.h"
#include <Availability.h>
#include <libkern/OSCacheControl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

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
    v->tso = false;
#if !defined(NP2A_RS_NO_TSO) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 150000
    if (__builtin_available(macOS 15.0, *)) {
        uint64_t value = 0;
        if (!hv_vcpu_get_sys_reg(cpu, HV_SYS_REG_ACTLR_EL1, &value)) {
            if (!!(value & 2u) != prefer_tso &&
                !hv_vcpu_set_sys_reg(cpu, HV_SYS_REG_ACTLR_EL1, prefer_tso ? 2u : 0u) &&
                hv_vcpu_get_sys_reg(cpu, HV_SYS_REG_ACTLR_EL1, &value)) {
                // The change succeeded but cannot be verified. Recreate
                // the vCPU with defaults, never report an assumed mode.
                rs_vm_detach(v);
                return prefer_tso && rs_vm_attach(v, false);
            }
            v->tso = (value & 2u) != 0;
            if (!prefer_tso && v->tso) {
                rs_vm_detach(v);
                return false;
            }
        }
    }
#endif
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
    if (!rs_vm_enter(v, 0)) return false;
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
