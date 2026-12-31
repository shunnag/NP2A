/* Portable tests for the exact decoder compiled into RSMOUSE.SYS.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint16_t UnitId, Flags, ButtonFlags, ButtonData;
    uint32_t RawButtons;
    int32_t LastX, LastY;
    uint32_t ExtraInformation;
} MOUSE_INPUT_DATA, *PMOUSE_INPUT_DATA;
enum { MOUSE_MOVE_ABSOLUTE = 1, MOUSE_WHEEL = 0x400, MOUSE_HWHEEL = 0x800 };
#include "packet.h"

static unsigned char check(const unsigned char *s)
{
    unsigned sum = 0;
    for (unsigned i = 1; i < 8; ++i) sum = (sum * 3 + s[i]) % 64;
    return sum + 32;
}

static void sample(unsigned x, unsigned y, int steps)
{
    unsigned char s[9] = {'W'};
    RS_POINTER out;
    for (unsigned i = 0; i < 3; ++i) {
        s[1+i] = ((x >> (6*i)) & 63) + 32;
        s[4+i] = ((y >> (6*i)) & 63) + 32;
    }
    s[7] = 64 + steps;
    s[8] = check(s);
    assert(rs_pointer_v1(s, 9, &out));
    assert(out.x == x && out.y == y && out.steps == steps);
    for (unsigned i = 0; i < 9; ++i) {
        s[i] ^= 1;
        assert(!rs_pointer_v1(s, 9, &out));
        s[i] ^= 1;
        assert(!rs_pointer_v1(s, i, &out));
    }
    assert(!rs_pointer_v1(s, 10, &out));
    for (unsigned i = 1; i < 8; ++i) {
        unsigned char save = s[i];
        s[i] = (i == 3 || i == 6) ? 48 : i == 7 ? 32 : 96;
        s[8] = check(s);
        assert(!rs_pointer_v1(s, 9, &out));
        s[i] = save;
    }

    MOUSE_INPUT_DATA packets[] = {
        {.ButtonFlags=1, .RawButtons=5, .UnitId=1},
        {.ButtonFlags=2, .Flags=2, .ExtraInformation=42},
        {.ButtonFlags=MOUSE_HWHEEL, .ButtonData=240}
    };
    MOUSE_INPUT_DATA expected[3];
    memcpy(expected, packets, sizeof expected);
    rs_apply_pointer(NULL, 0, &out);
    rs_apply_pointer(packets, 3, &out);
    for (unsigned i = 0; i < 3; ++i) {
        expected[i].Flags |= MOUSE_MOVE_ABSOLUTE;
        expected[i].LastX = x ? x : 1;
        expected[i].LastY = y ? y : 1;
    }
    if (steps) {
        expected[1].ButtonFlags |= MOUSE_WHEEL;
        expected[1].ButtonData = (uint16_t)(120 * steps);
    }
    assert(!memcmp(packets, expected, sizeof packets));
    rs_apply_pointer(packets + 1, 2, &out);
    assert(!memcmp(packets, expected, sizeof packets));
}

int main(void)
{
    RS_POINTER out;
    const char *invalid[] = {"", "R", "-1,-1", ",", "1", ",1", "1,", "1,,2", "2,1,2",
                             "65536,1", "1,65536", "000001,2", "1,000002", "1, 2", "1,2X"};
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i)
        assert(!rs_pointer_v0((const unsigned char *)invalid[i], (unsigned)strlen(invalid[i]), &out));
    for (unsigned x = 0; x <= 65535; ++x) {
        unsigned y = 65535 - x;
        char pair[12];
        int n = snprintf(pair, sizeof pair, "%u,%u", x, y);
        assert(rs_pointer_v0((const unsigned char *)pair, (unsigned)n, &out));
        assert(out.x == x && out.y == y && !out.steps);
        sample(x, y, (int)(x % 63) - 31);
    }
    puts("RSMOUSE: 65536 axis pairs, all steps, corrupt replies and class packets OK");
    return 0;
}
