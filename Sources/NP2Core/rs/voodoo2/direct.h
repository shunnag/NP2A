// Register setup on the legacy PCI aperture. See Voodoo2 §§5.1–16.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef RS_V2_DIRECT_H
#define RS_V2_DIRECT_H

// Truncate binary32 towards zero, keeping the low bits of a fixed-point
// register. This also removes the large snap bias used by early Glide.
// No unbounded shifts or host float-to-integer conversions.
static inline bool v2_fixed(uint32_t bits, unsigned frac, uint32_t *out)
{
    unsigned e = (bits >> 23) & 255;
    if (e == 255) return false;
    int shift = (int)e - 150 + (int)frac;
    uint32_t u = (bits & 0x7fffffu) | 0x800000u;
    if (shift >= 32 || shift <= -24) u = 0;
    else if (shift < 0) u >>= -shift;
    else u <<= shift;
    *out = (bits >> 31) ? 0u - u : u;
    return true;
}

// The alternate map interleaves a parameter with its X and Y slopes.
// Both maps and both numeric formats feed the same physical registers.
// Bit 21 belongs to the FIFO instead when command fetching is enabled.
static bool v2_direct(V2Card *c, unsigned off, uint32_t val)
{
    unsigned reg = off & 1023;
    unsigned chip = (off >> 10) & 15;
    bool alternate = (off & V2_CMD) && (c->reg[V2_INIT3/4] & 1);
    if (reg == V2_TRI || reg == 0x100)
        return (!chip || (chip & 1)) && v2_draw(c, true, val);
    bool fp = reg >= 0x88;
    if (fp) reg -= 0x80;
    if (reg < V2_AX || reg >= V2_TRI) return false;
    if (alternate && reg >= V2_RED) {
        unsigned n = (reg - V2_RED) / 4;
        reg = V2_RED + (n / 3) * 4 + (n % 3) * 32;
    }
    unsigned start = reg < V2_RED ? reg : V2_RED + (reg & 31);
    // The current renderer shares S/T/W across the two TMUs.
    if (chip && !(chip & (start >= V2_S ? 7 : 1))) return false;
    unsigned frac = reg < V2_RED ? 4 : start < V2_S ? 12 : start == V2_W ? 30 : 18;
    if (fp && !v2_fixed(val, frac, &val)) return false;
    if (reg < V2_RED) val &= 65535;
    else if (start < V2_S && start != V2_Z)
        val = ((val & 0xffffffu) ^ 0x800000u) - 0x800000u;
    if (start == V2_W) return v2_issue(c, (chip << 10) | reg, val);
    c->reg[reg / 4] = val;
    return true;
}

#endif
