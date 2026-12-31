/* Focused test for the prefix handlers, using an observer in place of
 * the operand and an explicit interrupt recorder. The full translation
 * units are built separately for NP2 Release x64.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdio.h>

typedef unsigned UINT;
typedef void (*I286OP)(void);
#define I286FN static void
#define MAX_PREFIX 8
#define DS_BASE 2
#define SS_BASE 3
#define ES_BASE 4
static UINT DS_FIX, SS_FIX, I286_PREFIX, I286_IP, fault, clocks;
static const unsigned char *bytes;
static UINT length, selected, prefixes, ds, ss;
static const I286OP i286op[256], i286op_repe[256], i286op_repne[256];
#define GET_PCBYTE(v) do { assert(I286_IP < length); (v) = bytes[I286_IP++]; } while (0)
#define I286_WORKCLOCK(n) (clocks += (n))
#define REMOVE_PREFIX do { DS_FIX = DS_BASE; SS_FIX = SS_BASE; } while (0);
#define INT_NUM(n, ip) do { assert((ip) == length); fault = (n); } while (0)

static void observe(UINT table)
{
    assert(!selected);
    selected = table;
    prefixes = I286_PREFIX;
    ds = DS_FIX;
    ss = SS_FIX;
}

static void normal(void) { observe(1); }
static void repe(void) { observe(2); }
static void repne(void) { observe(3); }

/* HANDLERS */

static void begin(const unsigned char *code, unsigned count)
{
    bytes = code;
    length = count;
    I286_PREFIX = I286_IP = clocks = fault = selected = prefixes = ds = ss = 0;
    REMOVE_PREFIX
}

static void step(void)
{
    UINT op;
    GET_PCBYTE(op);
    i286op[op]();
}

int main(void)
{
    static const unsigned char v[][4] = {
        {0x26,0xf0,0xaa}, {0xf0,0x26,0xaa},
        {0xf2,0xf0,0xaa}, {0xf0,0xf2,0xaa},
        {0xf3,0xf0,0xaa}, {0xf0,0xf3,0xaa},
        {0xf2,0x26,0xf0,0xaa}, {0x26,0xf0,0xf3,0xaa},
        {0xf0,0xf0,0x26,0xaa}, {0x26,0xf3,0xf0,0xaa}
    };
    static const UINT expected[] = {1,1,3,3,2,2,3,2,1,2};
    for (UINT i = 0; i < sizeof(v)/sizeof(v[0]); ++i) {
        begin(v[i], i < 6 ? 3 : 4);
        step();
        if (PATCHED) {
            assert(selected == expected[i]);
            assert(prefixes == length-1 && I286_IP == length);
            int es = i < 2 || i >= 6;
            assert(ds == (es ? ES_BASE : DS_BASE));
            assert(ss == (es ? ES_BASE : SS_BASE));
            assert(clocks == (i == 8 ? 4 : 2));
        } else {
            assert(!selected && I286_IP < length && clocks == 2);
            if (i == 0 || i == 2 || i == 4) {
                step();
                assert(selected == 1 && !prefixes && ds == DS_BASE && ss == SS_BASE);
            }
        }
        assert(!fault && !I286_PREFIX && DS_FIX == DS_BASE && SS_FIX == SS_BASE);
    }

    if (PATCHED) {
        static const unsigned char many[] = {0xf0,0xf0,0xf0,0xf0,0xf0,0xf0,0xf0,0xf0,0xaa};
        begin(many+1, 8);
        step();
        assert(!fault && selected == 1 && prefixes == 7 && clocks == 14);
        begin(many, 8);
        step();
        assert(fault == 6 && !selected && clocks == 16);
    }
    for (UINT i = 0; i < 3; ++i) {
        begin(NULL, 0);
        reserved[i]();
        assert(!I286_IP && clocks == 2 && !I286_PREFIX);
        begin(NULL, 0);
        nec[i]();
        assert(!I286_IP && clocks == 2 && !I286_PREFIX);
    }
    puts(PATCHED ? "Prefix dispatch, segment cleanup, limit, F1 and V30 OK"
                 : "Original F0 boundary and loss of segment and repeat state reproduced");
    return 0;
}
