/* Minimal stack and register fixture for the portable NP2 handlers.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef uint8_t UINT8, REG8;
typedef uint16_t UINT16, REG16;
typedef unsigned UINT;
enum { CPUTYPE_V30 = 1, T_FLAG = 0x100, I_FLAG = 0x200, O_FLAG = 0x800 };
static UINT8 I286_AH, mem[1024];
static UINT16 I286_IP, I286_CS, I286_FLAG, stack[4];
static unsigned CPU_TYPE, I286_OV, CS_BASE, sp, clocks;
static int I286_TRAP, i286c_step_pending;
#define I286_FLAGL (*(UINT8 *)&I286_FLAG)
#define I286FN static void
#define CPUCALL
#define TRACEOUT(args) ((void)0)
#define LOADINTELWORD(p) ((UINT16)((p)[0] | ((p)[1] << 8)))
#define i286_memoryread(addr) 0x90
#define I286_WORKCLOCK(c) (clocks += (c))
#define I286IRQCHECKTERM ((void)0);
#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "CPU=%u line %d: %s\n", CPU_TYPE, __LINE__, #x); \
    exit(1); \
} } while (0)
#define REGPUSH0(v) do { CHECK(sp); stack[--sp] = (v); } while (0);
#define REGPUSH(v,c) do { REGPUSH0(v) I286_WORKCLOCK(c); } while (0);
#define REGPOP0(v) do { CHECK(sp < 4); (v) = stack[sp++]; } while (0);

/* HANDLERS */

static void pushf(void)
{
    if (CPU_TYPE) v30_pushf();
    else _pushf();
}

static void check_ah(void)
{
    int prior = CPU_TYPE && !PATCHED;
    for (unsigned ah = 0; ah < 256; ++ah) {
        I286_FLAG = 0x600;
        I286_OV = O_FLAG;
        I286_AH = ah;
        clocks = 0;
        _sahf();
        I286_AH = 0;
        _lahf();
        CHECK(I286_AH == (prior ? ah : ((ah & 0xd5) | 2)));
        CHECK((I286_FLAG & 0xff00) == 0x600 && I286_OV == O_FLAG && clocks == 4);
    }
    I286_FLAG = I286_OV = 0;
    I286_AH = 0x28;
    sp = 4;
    _sahf();
    _lahf();
    pushf();
    i286c_intnum(3, 6);
    printf("%s AH=%02x PUSHF=%04x INT3=%04x\n",
           CPU_TYPE ? "V30" : "286", I286_AH, stack[3], stack[2]);
    CHECK(sp == 0 && stack[0] == 6);
    CHECK(I286_AH == (prior ? 0x28 : 2));
    CHECK(stack[2] == (prior ? 0x28 : CPU_TYPE ? 0xf002 : 2));
    CHECK(stack[3] == (prior ? 0xf028 : stack[2]));
}

static void check_word(unsigned word)
{
    unsigned low = CPU_TYPE && !PATCHED ? (word & 0xfff) : (word & 0xfd5) | 2;
    unsigned expected = low | (CPU_TYPE ? 0xf000 : 0);
    int trap = CPU_TYPE ? (word & 0x300) == 0x300 : !!(word & T_FLAG);
    for (int iret = 0; iret < 2; ++iret) {
        stack[1] = 0x1234;
        stack[2] = 0x4567;
        stack[3] = word;
        sp = iret ? 1 : 3;
        clocks = 0;
        if (iret) {
            _iret();
            CHECK(I286_IP == 0x1234 && CS_BASE == 0x45670);
        } else if (CPU_TYPE) v30_popf();
        else _popf();
        CHECK(sp == 4 && clocks == (iret ? 31u : 5u));
        CHECK(!!I286_TRAP == trap && I286_OV == (word & O_FLAG));
        CHECK(I286_FLAG == (low & 0x7ff));
        pushf();
        CHECK(sp == 3 && stack[3] == expected);
    }

    for (int irq = 0; irq < 2; ++irq) {
        /* Stale OF in the low word must never override the latch. */
        I286_FLAG = word ^ O_FLAG;
        I286_OV = word & O_FLAG ? 0x8000 : 0;
        I286_CS = 0x123;
        I286_IP = 0x456;
        i286c_step_pending = I286_TRAP = 1;
        sp = 4;
        clocks = 0;
        pushf();
        if (irq) i286c_interrupt(2);
        else i286c_intnum(3, I286_IP);
        CHECK(sp == 0 && clocks == 23 && !I286_TRAP && !i286c_step_pending);
        CHECK(stack[0] == 0x456 && stack[1] == 0x123 && stack[3] == expected);
        CHECK(stack[2] == (CPU_TYPE && !PATCHED ? low : expected));
        CHECK(!(I286_FLAG & (T_FLAG | I_FLAG)));
    }
}

int main(void)
{
    I286_FLAG = 1;
    CHECK(I286_FLAGL == 1);
    for (CPU_TYPE = 0; CPU_TYPE <= 1; ++CPU_TYPE) {
        check_ah();
        for (unsigned word = 0; word <= 0xffff; ++word) check_word(word);
    }
    puts("286/V30: 256 AH and 65536 PSW inputs per core, stack, trap and clock checks OK");
    return 0;
}
