/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 * Only linked into the temporary, RAM-only PC-9821 instruction fixture.
 * The diagnostic owns the first MiB. No PC peripheral emulation. */
#include <stdio.h>
#include <string.h>
#include <compiler.h>
#include <cpucore.h>
#include <pccore.h>
#if defined(CPUCORE_IA32)
#include <ia32/cpu.h>

static unsigned active, posts, bytes, other;

int vectors_io(unsigned port, unsigned kind, unsigned data)
{
    if (!active) return 0;
    if (port == 0x190 && kind == 9) {
        fprintf(stderr, "POST %02x\n", data & 255);
        ++posts;
    } else if (port == 0xe9 && kind == 9 && ++bytes <= 4000000) {
        putchar(data & 255);
    } else if (port != 0x64 || kind != 1) {
        ++other;
    }
    return 1;
}

__attribute__((visibility("default"))) int post_run(void)
{
    extern int vectors_ram_bus(void);
    if (vectors_ram_bus()) return 1;
    memset(mem, 0, 0x110000);
    if (fread(mem + 0xe0000, 1, 0x20000, stdin) != 0x20000 || getchar() != EOF) return 1;
    /* Enter the ROM's own reset vector through its low alias. */
    CPU_CS = 0xf000;
    CS_BASE = 0xf0000;
    CPU_EIP = 0xfff0;
    CPU_EFLAG = 2;
    CPU_OV = CPU_TRAP = CPU_STAT_HLT = 0;
    CPU_IDTR_BASE = 0;
    CPU_IDTR_LIMIT = 0x3ff;
    active = 1;
    for (unsigned n = 0; n < 10000000 && !CPU_STAT_HLT && posts < 34 && !other; ++n) {
        CPU_REMCLOCK = 16384;
        CPU_EXEC();
        if (posts && CPU_CS == 0xf000 && CPU_EIP == 0xfff0) break;
    }
    active = 0;
    fprintf(stderr, "stop %04x:%08x CR2=%08x PDE1=%08x PTE=%08x unexpected_io=%u\n",
            CPU_CS, CPU_EIP, CPU_CR2, memp_read32_fast(0x1004), memp_read32_fast(0x327c), other);
    return !CPU_STAT_HLT || other;
}
#endif
