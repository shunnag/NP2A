// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Only prepended to a temporary virtual.c by test-rs-fallback --simulate-tso.
// Exercise real guest execution and recovery. For simulated replies, leave
// ACTLR untouched. A forced TSO-on reply must prevent entry to the VM.
#include "vm_priv.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *reply;
static unsigned attempts;
static bool wrote, unverifiable, observed;

static bool selected(const char *name)
{
    if (!reply || strcmp(reply, name)) return false;
    if (!observed) fprintf(stderr, "HVF test: %s\n", name);
    observed = true;
    return true;
}

static hv_return_t test_create(hv_vcpu_t *cpu, hv_vcpu_exit_t **reason, hv_vcpu_config_t config)
{
    reply = getenv("NP2A_TEST_HVF_REPLY");
    if ((++attempts > 1 && selected("lost-cpu")) ||
        (unverifiable && selected("retry-failed"))) return HV_ERROR;
    wrote = false;
    return hv_vcpu_create(cpu, reason, config);
}

static hv_return_t test_get(hv_vcpu_t cpu, hv_sys_reg_t reg, uint64_t *value)
{
    if (!reply || reg != HV_SYS_REG_ACTLR_EL1) return hv_vcpu_get_sys_reg(cpu, reg, value);
    if (selected("absent")) return HV_ERROR;
    if (wrote && (selected("unreadable") || !strcmp(reply, "retry-failed"))) {
        unverifiable = true;
        return HV_ERROR;
    }
    if (wrote) selected("ignored");
    *value = selected("stuck-on") ? 2 : 0;
    return HV_SUCCESS;
}

static hv_return_t test_set(hv_vcpu_t cpu, hv_sys_reg_t reg, uint64_t value)
{
    if (!reply || reg != HV_SYS_REG_ACTLR_EL1) return hv_vcpu_set_sys_reg(cpu, reg, value);
    wrote = true;
    return selected("denied") ? HV_ERROR : HV_SUCCESS;
}

#define hv_vcpu_create test_create
#define hv_vcpu_get_sys_reg test_get
#define hv_vcpu_set_sys_reg test_set
