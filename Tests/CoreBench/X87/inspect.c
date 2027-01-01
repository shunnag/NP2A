/* Compiled into a temporary IA-32 core only. Run actual guest instructions
 * and compare their stores without reading any FPU internals.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <compiler.h>
#include <cpucore.h>
#include <pccore.h>
#if defined(CPUCORE_IA32)
#include <ia32/cpu.h>

__attribute__((visibility("default"))) int x87_instructions(void)
{
    /* Each generated program starts with FNINIT. One frame consists of
       length, code, and the complete initial data area (including guards). */
    uint8_t frame[1 + 192 + 128];
    unsigned row = 0;
    size_t n;
    while ((n = fread(frame, 1, sizeof frame, stdin)) != 0) {
        ++row;
        if (n != sizeof frame || !frame[0] || frame[0] > 192) return 1;
        CPU_STAT_PM = CPU_STAT_PAGING = CPU_STAT_SS32 = 0;
        CPU_STATSAVE.cpu_inst_default.op_32 = 0;
        CPU_STATSAVE.cpu_inst_default.as_32 = 0;
        CPU_EIP = CPU_EAX = CPU_EBX = CPU_ECX = CPU_EDX = 0;
        CPU_EBP = CPU_ESI = CPU_EDI = 0;
        CPU_CS = 0x1000;
        CPU_DS = CPU_ES = 0x2000;
        CPU_SS = 0x3000;
        CS_BASE = 0x10000;
        DS_BASE = ES_BASE = 0x20000;
        SS_BASE = 0x30000;
        CPU_ESP = 0x100;
        CPU_EFLAG = 0x8d7;
        CPU_OV = 0x800;
        CPU_TRAP = 0;
        memcpy(mem + CS_BASE, frame + 1, 192);
        memcpy(mem + DS_BASE, frame + 193, 128);
        while (CPU_EIP < frame[0]) {
            UINT32 before = CPU_EIP;
            CPU_REMCLOCK = 1;
            CPU_EXEC();
            if (CPU_CS != 0x1000 || CPU_EIP <= before || CPU_EIP > frame[0]) {
                fprintf(stderr, "x87 row %u, IP %x -> %04x:%x\n", row, before, CPU_CS, CPU_EIP);
                return 1;
            }
        }
        if (CPU_ESP != 0x100 || fwrite(mem + DS_BASE, 1, 128, stdout) != 128) return 1;
    }
    return ferror(stdin);
}
#endif
