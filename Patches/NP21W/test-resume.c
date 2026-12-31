/* NP21/W rev108 beta 8. Exercise the actual RF and REP decisions.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include <assert.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t UINT8;
typedef uint32_t UINT32;
typedef unsigned UINT;
enum { DE_EXCEPTION, DB_EXCEPTION, NMI_EXCEPTION, BP_EXCEPTION, OF_EXCEPTION,
       BR_EXCEPTION, UD_EXCEPTION, NM_EXCEPTION, DF_EXCEPTION, TS_EXCEPTION = 10,
       NP_EXCEPTION, SS_EXCEPTION, GP_EXCEPTION, PF_EXCEPTION,
       MF_EXCEPTION = 16, AC_EXCEPTION, EXCEPTION_NUM = 20, INTR_TYPE_EXCEPTION = 1 };
enum { MAX_PREFIX = 15, INST_STRING = 1, INST_PREFIX = 2, REP_CHECKZF = 4,
       CPU_DR7_GD = 1 << 13, CPU_DR6_BD = 1 << 13, CPU_DR6_BS = 1 << 14,
       CPU_DR7_RW_RO = 1, CPU_DR7_RW_IO, CPU_DR7_RW_RW,
       CPU_DEBUG_ACCESS_WRITE = 1, CPU_DEBUG_ACCESS_READ = 2, CPU_DEBUG_ACCESS_IO = 4,
       CPU_STAT_PM = 1, CPU_STAT_VM86 = 0, CPU_STAT_CPL = 0, CPU_STAT_CS_BASE = 0x10000,
       CPU_STAT_HLT = 0, RF_FLAG = 1 << 16, CPU_FEATURE_DE = 4, CPU_CR4_DE = 8 };
#define CPU_DR6_WRITABLE 0xe00fu
#define CPU_DR7_WRITABLE 0xffff23ffu
#define CPU_DR6_FIXED 0xffff0ff0u
#define CPU_DR7_FIXED 0x400u
static struct {
    struct { int op_32, as_32, repuse; } cpu_inst, cpu_inst_default;
    struct { int backout_sp; } cpu_stat;
} CPU_STATSAVE;
static UINT32 CPU_EIP, CPU_PREV_EIP, CPU_EFLAG, CPU_ESP, CPU_PREV_ESP;
static UINT32 CPU_ECX, dr[8], eax;
static uint16_t CPU_CX;
static int CPU_STAT_BP, CPU_TRAP, CPU_REMCLOCK, cpu_step_pending, CC_Z;
static int CPU_STAT_EXCEPTION_COUNTER, CPU_STAT_PREV_EXCEPTION;
static int dftable[1][1], exctype[EXCEPTION_NUM];
static jmp_buf exec_1step_jmpbuf;
static UINT8 insttable_info[256], bytes[16];
static void (*insttable_1byte[2][256])(void);
static void (*insttable_1byte_repfunc[2][256])(int);
#if defined(SUPPORT_CPU_DEBUGREG)
static struct { UINT32 cpu_feature; } i386cpuid;
static UINT32 CPU_CR4, cpu_debug_data_hits;
static UINT8 cpu_debug_data_active;
#endif
#define CPU_DR(n) dr[n]
#define CPU_DR6 dr[6]
#define CPU_DR7 dr[7]
#define CPU_REG32_B20(op) (&eax)
#define CPU_INST_OP32 CPU_STATSAVE.cpu_inst.op_32
#define CPU_INST_AS32 CPU_STATSAVE.cpu_inst.as_32
#define CPU_INST_REPUSE CPU_STATSAVE.cpu_inst.repuse
#define GET_PCBYTE(op) ((op) = bytes[CPU_EIP++])
#define GET_MODRM_PCBYTE(op) GET_PCBYTE(op)
#define CPU_WORKCLOCK(n) (CPU_REMCLOCK -= (n))
#define CC_NZ (!CC_Z)
#define CPU_CLEAR_PREV_ESP() (CPU_STATSAVE.cpu_stat.backout_sp = 0)
#define CPU_STAT_EXCEPTION_COUNTER_INC() (++CPU_STAT_EXCEPTION_COUNTER)
#define CPU_STAT_EXCEPTION_COUNTER_CLEAR() (CPU_STAT_EXCEPTION_COUNTER = 0)
#define IRQCHECKTERM() (CPU_REMCLOCK = 0)
#define EXCEPTION(num,code) exception(num,code)
#define INTERRUPT(num,type) interrupt(num,type,0,0)
#define siglongjmp longjmp
#define ia32_panic(...) abort()
#define __ASSERT assert
#define VERBOSE(x) ((void)0)

static int vector, saved_rf;
static UINT32 saved_ip;
static void interrupt(int num, int type, int has_error, int error)
{
    assert(type == INTR_TYPE_EXCEPTION && vector == -1);
    assert(has_error == (num == PF_EXCEPTION) && !error);
    vector = num;
    saved_rf = !!(CPU_EFLAG & RF_FLAG);
    saved_ip = CPU_EIP;
}
#include "functions.inc"

#ifdef BEFORE
enum { original = 1 };
#else
enum { original = 0 };
#endif
static void prefix(void) { CPU_INST_REPUSE = bytes[0]; }
static void branch(void) { CPU_EIP = CPU_PREV_EIP; }
static void element(void)
{
    CPU_WORKCLOCK(2);
#if defined(SUPPORT_CPU_DEBUGREG)
    if (cpu_debug_data_active & CPU_DEBUG_ACCESS_WRITE)
        cpu_debug_data_check(0x4010, 1, CPU_DEBUG_ACCESS_WRITE);
#endif
}
static void yield_after_one(int mode)
{
    assert(mode == (bytes[1] == 0xa4 ? 0 : bytes[0] == 0xf3 ? 1 : 2));
    element();
    if (CPU_INST_AS32) --CPU_ECX;
    else --CPU_CX;
    CPU_EIP = CPU_PREV_EIP;
}
static void prepare(int wide, int op, int count)
{
    CPU_STATSAVE.cpu_inst_default.as_32 = CPU_STATSAVE.cpu_inst_default.op_32 = wide;
    CPU_EIP = CPU_PREV_EIP = CPU_EFLAG = CPU_TRAP = 0;
    CPU_REMCLOCK = 7;
    CPU_CX = CPU_ECX = count;
    bytes[0] = op == 0xae ? 0xf2 : 0xf3;
    bytes[1] = op;
    CC_Z = bytes[0] == 0xf3;
    memset(dr, 0, sizeof(dr));
    vector = -1;
    insttable_info[bytes[0]] = INST_PREFIX;
    insttable_1byte[0][bytes[0]] = prefix;
    insttable_1byte[wide][op] = op == 0xeb ? branch : element;
    insttable_info[op] = op == 0xeb ? 0 : op == 0xa4 ? INST_STRING : INST_STRING | REP_CHECKZF;
    insttable_1byte_repfunc[wide][op] = NULL;
}
static void expect_fault(int num, int rf, UINT32 ip, void (*fn)(void))
{
    if (!setjmp(exec_1step_jmpbuf)) {
        if (fn) fn();
        else exception(num, 0);
        abort();
    }
    assert(vector == num && saved_ip == ip && saved_rf == rf);
}
static void faults(void)
{
    prepare(1, 0xa4, 2);
    CPU_EIP = 2;
    expect_fault(UD_EXCEPTION, 1, 0, NULL);
    prepare(1, 0xa4, 2);
    CPU_EIP = 2;
    expect_fault(PF_EXCEPTION, 1, 0, NULL);
    prepare(1, 0xa4, 2);
    CPU_EIP = 2;
    expect_fault(BP_EXCEPTION, 0, 2, NULL);
    for (int i = 0; i != 2; ++i) {
        prepare(1, 0xa4, 2);
        bytes[0] = 0xc0;
        CPU_DR7 = CPU_DR7_GD;
        expect_fault(DB_EXCEPTION, 1, 0, i ? MOV_DdRd : MOV_RdDd);
        assert(CPU_DR6 == CPU_DR6_BD && !CPU_DR7);
    }
#if defined(SUPPORT_CPU_DEBUGREG)
    prepare(1, 0xa4, 1);
    CPU_DR7 = 1;
    CPU_DR(0) = CPU_STAT_CS_BASE;
    expect_fault(DB_EXCEPTION, original, 0, exec_debugstep);
    assert(CPU_DR6 == 1 && CPU_ECX == 1);
    /* Debugger explicitly suppresses the fault for the restart. */
    CPU_EFLAG = RF_FLAG;
    exec_debugstep();
    assert(!CPU_EFLAG && CPU_EIP == 2 && CPU_ECX == 0);
#endif
}
static void strings(int wide, int op)
{
    for (int path = 0; path < 4; ++path) {
        prepare(wide, op, 2);
        if (path == 0) {
            CPU_TRAP = 1;
            CPU_REMCLOCK = 100;
            exec_debugstep();
            assert(cpu_step_pending);
        } else if (path == 1) {
            exec_1step();
        } else {
            if (path == 3) insttable_1byte_repfunc[wide][op] = yield_after_one;
            exec_allstep();
        }
        assert(CPU_EIP == 0 && (wide ? CPU_ECX : CPU_CX) == 1);
        assert(!!(CPU_EFLAG & RF_FLAG) == !original);
        CPU_REMCLOCK = 7;
        exec_debugstep();
        assert(CPU_EIP == 2 && (wide ? CPU_ECX : CPU_CX) == 0 && !CPU_EFLAG);
    }
    if (op != 0xa4) {
        prepare(wide, op, 2);
        CC_Z = !CC_Z;
        exec_allstep();
        assert(CPU_EIP == 2 && (wide ? CPU_ECX : CPU_CX) == 1 && !CPU_EFLAG);
    }
    prepare(wide, op, 0);
    CPU_EFLAG = RF_FLAG;
    exec_debugstep();
    assert(CPU_EIP == 2 && !CPU_EFLAG);
#if defined(SUPPORT_CPU_DEBUGREG)
    for (int count = 1; count <= 2; ++count) {
        prepare(wide, op, count);
        CPU_REMCLOCK = 100;
        CPU_DR7 = (1u << 16) | 1u;
        CPU_DR(0) = 0x4010;
        expect_fault(DB_EXCEPTION, count == 2 && !original, count == 2 ? 0 : 2, exec_debugstep);
        assert(CPU_DR6 == 1 && (wide ? CPU_ECX : CPU_CX) == (UINT32)count - 1);
    }
#endif
}
int main(void)
{
    faults();
    for (int wide = 0; wide <= 1; ++wide) {
        strings(wide, 0xa4);
        strings(wide, 0xa6);
        strings(wide, 0xae);
        prepare(wide, 0xeb, 2);
        CPU_EFLAG = RF_FLAG;
        exec_debugstep();
        assert(CPU_EIP == 0 && !!(CPU_EFLAG & RF_FLAG) == original);
    }
    printf("%s / debug registers %s / faults, REP and self-branch OK\n",
           original ? "original reproduced" : "patched",
#if defined(SUPPORT_CPU_DEBUGREG)
           "on"
#else
           "off"
#endif
    );
    return 0;
}
