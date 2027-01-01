/* Appended to the test copy of i286c/v30patch.c after lock.inc.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */

/* Independent one-bit model. Include observed AF and OF even where
 * software is not guaranteed any particular value. */
static UINT16 shifted(unsigned nec, unsigned op, unsigned bits,
                      unsigned n, unsigned x, unsigned *flags)
{
    unsigned mask = (1u << bits) - 1;
    unsigned msb = (mask + 1) >> 1;
    x &= mask;
    for (unsigned i = 0; i < n; ++i) {
        unsigned prev = x, in = *flags & 1, out;
        if ((op & 1) == 0) {
            out = !!(prev & msb);
            x = (prev << 1) & mask;
            if (op == 0) x |= out;
            if (op == 2) x |= in;
        } else {
            out = prev & 1;
            x = prev >> 1;
            if (op == 1 && out) x |= msb;
            if (op == 3 && in) x |= msb;
            if (op == 7) x |= prev & msb;
        }
        *flags = (*flags & 0xd4) | out | (((prev ^ x) & msb) ? 0x800 : 0);
        if (op >= 4) {
            unsigned byte = x & 255, parity = 4;
            for (; byte; byte &= byte - 1) parity ^= 4;
            *flags &= 0x801;
            *flags |= parity | (!x ? 0x40 : 0) | ((x & msb) ? 0x80 : 0);
            if (!nec && ((op & 1) || (x & 16))) *flags |= 16;
        }
    }
    return (UINT16)x;
}

static int shift_case(unsigned nec, unsigned opcode, unsigned op, unsigned count,
                      unsigned mode, unsigned value, unsigned flags)
{
    /* AL/AX, even and odd DS:[DI], and CL/CX as its own count. */
    unsigned reg = mode == 0 || mode == 3;
    unsigned word = opcode & 1;
    unsigned single = (opcode & 0xfe) == 0xd0;
    unsigned immediate = (opcode & 0xfe) == 0xc0;
    unsigned steps = single ? 1 : nec ? count : count & 31;
    unsigned cycles = single ? (reg ? 2 : 7) : (reg ? 5 : 8) + steps;
    unsigned off = mode == 2 ? 9 : 8;
    const UINT8 code[] = {(UINT8)opcode, (UINT8)((op << 3) | (reg ? 0xc0 + (mode == 3) : 5)),
                          (UINT8)count};
    lock_case(code, sizeof code);
    CPU_TYPE = nec ? CPUTYPE_V30 : 0;
    I286_REMCLOCK = 1000;
    /* Both single-step entry points reload OF from the full saved word. */
    I286_FLAG = (UINT16)(flags | 2);
    I286_CX = (UINT16)(0x7900 | count);
    I286_DI = (UINT16)off;
    if (mode == 3) value = I286_CX;
    if (mode == 0) I286_AX = (UINT16)value;
    UINT8 *p = mem + DS_BASE + off;
    if (!reg) {
        p[-1] = 0xcd;
        STOREINTELWORD(p, value);
        p[2] = 0xef;
    }
    unsigned expected = shifted(nec, op, word ? 16 : 8, steps, value, &flags);
    if (!word) expected |= value & 0xff00;
    if (nec) v30c_step();
    else i286c_step();
    unsigned got = !reg ? LOADINTELWORD(p) : mode == 3 ? I286_CX : I286_AX;
    unsigned status = I286_FLAG & 0x8d5;
    if (got != expected || status != flags || I286_IP != 2 + immediate ||
        I286_REMCLOCK != 1000 - (int)cycles || (!reg && (p[-1] != 0xcd || p[2] != 0xef)) ||
        (mode != 3 && I286_CX != (0x7900 | count)) || (mode != 0 && I286_AX != 0x57b3)) {
        fprintf(stderr, "shift cpu%u %02x /%u count=%u dest=%u x=%04x got=%04x/%03x/%d expected=%04x/%03x/%u\n",
                nec, opcode, op, count, mode, value, got, status, 1000 - I286_REMCLOCK,
                expected, flags, cycles);
        return 0;
    }
    return 1;
}

__attribute__((visibility("default"))) int check_i286_shifts(void)
{
    I286STAT saved = i286core.s;
    UINT8 ranges[4][64];
    for (unsigned i = 0; i < 4; ++i) memcpy(ranges[i], mem + ((i+1)<<16), 64);
    const UINT8 ops[] = {0xc0,0xc1,0xd0,0xd1,0xd2,0xd3};
    for (unsigned nec = 0; nec < 2; ++nec) {
        for (unsigned i = 0; i < sizeof ops; ++i) {
            unsigned single = (ops[i] & 0xfe) == 0xd0;
            for (unsigned op = 0; op < 8; ++op) {
                for (unsigned n = 0; n < (single ? 1 : 256); ++n) {
                    for (unsigned dest = 0; dest < 4; ++dest) {
                        if (!shift_case(nec, ops[i], op, n, dest, 0x8189, 0) ||
                            !shift_case(nec, ops[i], op, n, dest, 0x7621, 0x8d5)) return 0;
                    }
                }
            }
        }
    }
    for (unsigned i = 0; i < 4; ++i) memcpy(mem + ((i+1)<<16), ranges[i], 64);
    i286core.s = saved;
    return 1;
}
