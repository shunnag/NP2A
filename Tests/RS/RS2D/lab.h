/* Only the isolated test harness answers this CPL0 query. The regular
 * application, upstream emulators and real hardware are not targets.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
static int test_machine(void)
{
    unsigned a = 0x52534432u, b = 0x32445253u, c = 0, d = 0;
    __asm__ volatile("cpuid" : "+a"(a), "+b"(b), "+c"(c), "+d"(d) : : "memory");
    return a == 0x52534433u;
}
enum { XRES = 1024, YRES = 768, STRIDE = XRES * 4, FB_SIZE = STRIDE * YRES };
#ifdef RS_XPDM_LAB
#include "XPDM/channel.h"
#else
enum { VRAM = FB_SIZE };
#endif
