/* Private test-only channel compiled into the temporary RS core.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static unsigned report(unsigned kind, unsigned value)
{
    unsigned a = 0x52535630u, b = 0x32504349u, c = kind, d = value;
    __asm__ volatile("cpuid" : "+a"(a), "+b"(b), "+c"(c), "+d"(d) : : "memory");
    return a;
}
