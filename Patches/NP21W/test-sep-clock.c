/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Check each handler separately. No guest or Windows API needed. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
#define CPUCALL
#define USE_CPU_EIPMASK
enum {
    I_FLAG = 0x200, RF_FLAG = 0x10000, VM_FLAG = 0x20000,
    CPU_MODE_USER = 1, CPU_MODE_SUPERVISER = 0, GP_EXCEPTION = 13
};
static struct {
    struct { uint64_t ia32_sysenter_cs, ia32_sysenter_eip, ia32_sysenter_esp; } reg;
} i386msr;
static struct { struct { UINT8 op_32, as_32; } cpu_inst_default; } CPU_STATSAVE;
static UINT32 CPU_EIP, CPU_ESP, CPU_ECX, CPU_EDX, REAL_EFLAGREG, CPU_EIPMASK;
static UINT16 CPU_CS, CPU_SS;
static UINT8 CPU_STAT_CPL, CPU_STAT_PM, CPU_STAT_SS32, CPU_STAT_USER_MODE;
static UINT8 CPU_INST_OP32, CPU_INST_AS32;
static int CPU_REMCLOCK, faults;
#define EXCEPTION(vector, code) do { assert((vector) == GP_EXCEPTION && !(code)); ++faults; return; } while (0)

static void set_eflags(UINT32 next, UINT32 mask) {
    REAL_EFLAGREG = (REAL_EFLAGREG & ~mask) | (next & mask);
}

#include "sep.inc"

int main(void) {
    CPU_STAT_PM = 1;
    CPU_REMCLOCK = 240;
    i386msr.reg.ia32_sysenter_cs = 3;
    SYSENTER();
    SYSEXIT();
    assert(faults == 2 && CPU_REMCLOCK == 240);
    i386msr.reg.ia32_sysenter_cs = 0x39;
    i386msr.reg.ia32_sysenter_eip = 0x123450;
    i386msr.reg.ia32_sysenter_esp = 0x61000;
    CPU_EDX = 0x112244;
    CPU_ECX = 0x53000;
    set_cpl(3);
    SYSEXIT();
    assert(faults == 3 && CPU_REMCLOCK == 240);
    for (int i = 0; i < 10; ++i) {
        int start = CPU_REMCLOCK;
        REAL_EFLAGREG = 0x603;
        SYSENTER();
        assert(CPU_REMCLOCK == start - (FIXED ? 12 : 0));
        assert(!CPU_STAT_CPL && CPU_CS == 0x38 && CPU_SS == 0x40);
        assert(CPU_EIP == 0x123450 && CPU_ESP == 0x61000 && REAL_EFLAGREG == 0x403);
        assert(CPU_STAT_SS32 && CPU_EIPMASK == UINT32_MAX);
        SYSEXIT();
        assert(CPU_REMCLOCK == start - (FIXED ? 24 : 0));
        assert(CPU_STAT_CPL == 3 && CPU_CS == 0x4b && CPU_SS == 0x53);
        assert(CPU_EIP == CPU_EDX && CPU_ESP == CPU_ECX);
    }
    assert(faults == 3);
    printf("%s: 10 calls and returns, 240 -> %d cycles remaining, 3 fault paths OK\n",
           FIXED ? "patched" : "original", CPU_REMCLOCK);
}
