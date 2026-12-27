/* The default build requires the isolated CPL0 test host. The optional
 * private guest build requires the stock NP2A-RS CPU and uses no test ABI.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
static int test_machine(void)
{
#if defined(RS_XPDM_GUEST) && defined(RS_XPDM_LAB)
    // First 16 bytes of RS_BRAND: "NP2A-RS PC-9821 ". The miniport
    // also verifies the NPDISP register block. WDM checks the PCI subsystem.
    unsigned a = 0x80000002u, b, c, d;
    __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
    return a == 0x4132504eu && b == 0x2053522du && c == 0x392d4350u && d == 0x20313238u;
#else
    unsigned a = 0x52534432u, b = 0x32445253u, c = 0, d = 0;
    __asm__ volatile("cpuid" : "+a"(a), "+b"(b), "+c"(c), "+d"(d) : : "memory");
    return a == 0x52534433u;
#endif
}
enum { XRES = 1024, YRES = 768, STRIDE = XRES * 4, FB_SIZE = STRIDE * YRES };
#ifdef RS_XPDM_LAB
#include "XPDM/channel.h"
#ifdef RS_XPDM_DDI9
#include "nd2.h"
#endif
#else
enum { VRAM = FB_SIZE };
#endif
