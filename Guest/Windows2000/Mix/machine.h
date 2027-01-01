// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Shared by the setup program and DriverEntry. Check the default RS-CPU
// brand before considering any device at the RS control page. Old hosts
// also have this brand, so StartDevice must check both MMIO signatures.
#pragma once
#include <cpuid.h>

static int rs_machine(void)
{
    unsigned a, b, c, d;
    return __get_cpuid(0x80000002u, &a, &b, &c, &d) &&
           a == 0x4132504eu && b == 0x2053522du && c == 0x392d4350u && d == 0x20313238u;
}
