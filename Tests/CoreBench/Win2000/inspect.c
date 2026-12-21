/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Read architectural fields and exclude host pointers and padding.
 * The test driver samples the boot processor after every frame. */
#include <compiler.h>
#include <cpucore.h>
#include <pccore.h>
#if defined(CPUCORE_IA32)
#include <ia32/cpu.h>
#include <stdio.h>
#include <zlib.h>

__attribute__((visibility("default"))) void sample_setup_cpu(void)
{
    UINT64 fields[] = {
        CPU_MSR_TSC, CPU_CLOCK, CPU_REMCLOCK, CPU_CS, CPU_EIP, CPU_SS, CPU_ESP, CPU_EAX, CPU_EBX, CPU_ECX, CPU_EDX,
        CPU_ESI, CPU_EDI, CPU_EBP, CPU_CR0, CPU_CR3, CPU_CR4,
        FPU_CTRLWORD, FPU_STATUSWORD, FPU_STAT_TOP, FPU_INSTPTR_OFFSET,
        FPU_INSTPTR_SEG, FPU_DATAPTR_OFFSET, FPU_DATAPTR_SEG, FPU_LASTINSTOP, SSE_MXCSR
    };
    uLong sum = crc32(0, (const Bytef *)fields, sizeof(fields));
    for (unsigned i = 0; i < 8; i++) {
        UINT64 st[] = {FPU_STAT.tag[i], FPU_STAT.reg[i].d.signExp, FPU_STAT.reg[i].d.signif};
        sum = crc32(sum, (const Bytef *)st, sizeof(st));
        sum = crc32(sum, (const Bytef *)FPU_STAT.xmm_reg[i].ul8, 16);
    }
    printf("%08lx\n", sum);
}
#endif
