/* Run the upstream pair handlers with a segmented memory spy.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned UINT;
typedef uint16_t UINT16, REG16;
typedef uint32_t UINT32;
typedef int16_t SINT16;
#define I286FN static void
#define CPUTYPE_V30 1
#define LOW16(n) ((UINT16)(n))
#define SEGSELECT(n) ((UINT32)(n) << 4)
#define I286_MSW 0
#define I286_WORKCLOCK(n) ((void)(n))
#define GET_PCBYTE(op) (op) = modrm; ++I286_IP;
#define REG16_B53(op) (&ax)
#define GET_EA(op, p) (assert((op) == modrm), *(p) = source, I286_IP += 2, offset)
#define CALC_EA(op) (I286_IP += 2, source + offset)
#define INT_NUM(v, ip) do { vector = (v); saved = LOW16(ip); } while (0)

static unsigned CPU_TYPE, modrm, offset, vector, I286_PREFIX, reads;
static UINT16 ax, I286_IP, I286_ES, I286_DS, saved;
static UINT32 ES_BASE, DS_BASE, DS_FIX;
enum { source = 0x10000 };
static uint8_t memory[0x10004];

static uint8_t i286_memoryread(UINT32 p)
{
    assert(p >= source && p-source < sizeof memory);
    ++reads;
    return memory[p-source];
}

static REG16 i286_memoryread_w(UINT32 p)
{
    REG16 lo = i286_memoryread(p);
    return (REG16)(lo | (i286_memoryread(p+1) << 8));
}

/* HANDLERS */

static void setup(unsigned nec, unsigned addr)
{
    CPU_TYPE = nec;
    I286_PREFIX = 2;
    I286_IP = 0x103;
    I286_DS = 0x2000;
    I286_ES = 0x3000;
    DS_BASE = DS_FIX = SEGSELECT(I286_DS);
    ES_BASE = SEGSELECT(I286_ES);
    ax = 0x7777;
    modrm = 6;
    offset = addr;
    vector = saved = reads = 0;
    memset(memory, 0xdd, sizeof memory);
    for (unsigned i = 0; i < 4; ++i)
        memory[LOW16(addr+i)] = (uint8_t)(0x21+i);
}

int main(void)
{
    for (unsigned nec = 0; nec < 2; ++nec)
    for (unsigned ds = 0; ds < 2; ++ds)
    for (unsigned off = 0xfffc; off <= 0xffff; ++off) {
        setup(nec, off);
        if (ds) _lds_r16_ea();
        else _les_r16_ea();
        if (PATCHED && !nec && (off & 1)) {
            assert(vector == 13 && saved == 0x100 && ax == 0x7777);
            assert(I286_ES == 0x3000 && I286_DS == 0x2000);
            assert(reads == (off == 0xfffd ? 2u : 0u));
        } else {
            assert(!vector && reads == 4);
            assert(ax == (!PATCHED && off == 0xffff ? 0xdd21 : 0x2221));
            REG16 selector = !PATCHED && off == 0xfffd ? 0xdd23 : 0x2423;
            assert(I286_DS == (ds ? selector : 0x2000));
            assert(I286_ES == (ds ? 0x3000 : selector));
        }
        assert(ES_BASE == SEGSELECT(I286_ES));
        assert(DS_BASE == SEGSELECT(I286_DS) && DS_FIX == DS_BASE);
    }
    for (unsigned nec = 0; nec < 2; ++nec)
    for (int value = -4; value <= 4; ++value) {
        setup(nec, 0xfffe);
        ax = (REG16)value;
        memory[0xfffe] = 0xfd;
        memory[0xffff] = 0xff;
        memory[0] = 3;
        memory[1] = 0;
        _bound();
        if (PATCHED) {
            assert(reads == 4);
            if (value >= -3 && value <= 3) assert(!vector);
            else assert(vector == 5 && saved == (nec ? 0x106 : 0x100));
        } else assert(vector == 5 && saved == 0x106);
    }
    for (unsigned i = 0; i < 3; ++i) {
        setup(0, 0);
        modrm = 0xc0;
        if (!i) _bound();
        else if (i == 1) _les_r16_ea();
        else _lds_r16_ea();
        assert(!reads && vector == 6 && saved == (PATCHED ? 0x100 : i ? 0x102 : 0x104));
    }
    puts(PATCHED ? "Word pairs: signed limits, segment wraps, atomic fault and restart OK" :
                   "Original: unsigned BOUND, linear byte and return IP differences reproduced");
    return 0;
}
