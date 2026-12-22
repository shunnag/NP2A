// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Run the production attachment logic against the successful and failed
// replies a future host could give. No VM, host register or entitlement
// is used here. host.c and ordering.c exercise the actual framework.
#include "vm_priv.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if !defined(NP2A_RS_NO_TSO) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 150000
#define IS_ACTLR(reg) ((reg) == HV_SYS_REG_ACTLR_EL1)
#else
#define IS_ACTLR(reg) ((reg) == (hv_sys_reg_t)0xc081)
#endif

enum response { normal, no_register, read_only, ignored, no_readback, no_retry };
static struct {
    enum response reply;
    unsigned created, reads, writes;
    bool live, initial, enabled;
} mock;

static hv_return_t mock_create(hv_vcpu_t *cpu, hv_vcpu_exit_t **reason, hv_vcpu_config_t config)
{
    assert(!mock.live && !config && mock.created < 2);
    if (++mock.created == 2 && mock.reply == no_retry) return HV_ERROR;
    mock.live = true;
    mock.enabled = mock.initial;
    *cpu = mock.created;
    *reason = NULL;
    return HV_SUCCESS;
}

static hv_return_t mock_destroy(hv_vcpu_t cpu)
{
    assert(mock.live && cpu == mock.created);
    mock.live = false;
    return HV_SUCCESS;
}

static hv_return_t mock_get(hv_vcpu_t cpu, hv_sys_reg_t reg, uint64_t *value)
{
    assert(mock.live && cpu == mock.created);
    if (reg == HV_SYS_REG_SCTLR_EL1) {
        *value = 0;
        return HV_SUCCESS;
    }
    assert(IS_ACTLR(reg));
    ++mock.reads;
    if (mock.reply == no_register ||
        ((mock.reply == no_readback || mock.reply == no_retry) && mock.reads == 2))
        return HV_ERROR;
    *value = mock.enabled ? 2 : 0;
    return HV_SUCCESS;
}

static hv_return_t mock_set(hv_vcpu_t cpu, hv_sys_reg_t reg, uint64_t value)
{
    assert(mock.live && cpu == mock.created);
    if (!IS_ACTLR(reg)) return HV_SUCCESS;
    assert(value == 2 || !value);
    ++mock.writes;
    if (mock.reply == read_only) return HV_ERROR;
    if (mock.reply != ignored) mock.enabled = value != 0;
    return HV_SUCCESS;
}

// Redirect just these four calls in this test translation unit.
#define hv_vcpu_create mock_create
#define hv_vcpu_destroy mock_destroy
#define hv_vcpu_get_sys_reg mock_get
#define hv_vcpu_set_sys_reg mock_set
#include "virtual.c"

static void check(enum response reply, bool initial, bool prefer, bool ok, bool tso,
                  unsigned created, unsigned reads, unsigned writes)
{
    RSVirtual v = {0};
    memset(&mock, 0, sizeof(mock));
    mock.reply = reply;
    mock.initial = initial;
    assert(rs_vm_attach(&v, prefer) == ok);
    assert(mock.live == ok && v.attached == ok);
    assert(rs_vm_has_tso(&v) == tso);
    assert(mock.created == created && mock.reads == reads && mock.writes == writes);
    rs_vm_detach(&v);
    assert(!mock.live && !rs_vm_has_tso(&v));
}

int main(void)
{
#if defined(NP2A_RS_NO_TSO) || __MAC_OS_X_VERSION_MAX_ALLOWED < 150000
    check(normal, false, false, true, false, 1, 0, 0);
    check(normal, false, true,  true, false, 1, 0, 0);
    puts("TSO disabled in this build: no ACTLR access");
#else
    // Success, already in the requested mode, and explicit opt-out.
    check(normal, false, true,  true, true,  1, 2, 1);
    check(normal, true,  true,  true, true,  1, 1, 0);
    check(normal, false, false, true, false, 1, 1, 0);
    check(normal, true,  false, true, false, 1, 2, 1);
    // Absence, rejected write, silent rejection and unverified change.
    check(no_register, false, true, true,  false, 1, 1, 0);
    check(read_only,   false, true, true,  false, 1, 1, 1);
    check(ignored,     false, true, true,  false, 1, 2, 1);
    check(no_readback, false, true, true,  false, 2, 3, 1);
    check(no_retry,    false, true, false, false, 2, 2, 1);
    // A vCPU stuck in TSO cannot be used to measure plain Arm ordering.
    check(read_only,   true, false, false, false, 1, 1, 1);
    check(ignored,     true, false, false, false, 1, 2, 1);
    check(no_readback, true, false, false, false, 1, 2, 1);
    puts("TSO runtime selection: 12 simulated host responses OK");
#endif
    return 0;
}
