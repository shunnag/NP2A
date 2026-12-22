// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Neko Project 21/W io/npjoyio.h v3: two read-only I/O ports.
// No polling timer on the Mac and no need for a sound board game port.
#include <compiler.h>
#include <io/iocore.h>
#include "npjoy.h"

enum { STATUS_PORT = 0x7e3, DATA_PORT = 0x7e5, END = 7 };
static uint8_t packet[END] = {0, 0, 0, 0, 'N', 'J', 3};
static unsigned cursor = END;
uint8_t rs_joy_requested;

static UINT IOINPCALL read_pad(UINT port)
{
    if (port == STATUS_PORT) {
        // The status read starts a fresh report. Preserve the sample until
        // all seven bytes have been read even when the pad disconnects.
        uint16_t x, y;
        uint8_t face = rs_joy_sample(&x, &y);
        packet[0] = (uint8_t)x;
        packet[1] = (uint8_t)(x >> 8);
        packet[2] = (uint8_t)y;
        packet[3] = (uint8_t)(y >> 8);
        cursor = 0;
        return face == 0xff ? 0xa0u : 0xb0u | face;
    }
    return cursor < END ? packet[cursor++] : 0xff;
}

void rs_joy_bind(void)
{
    // Reset and restore both disconnect any in-flight host input. The
    // next status read gives the driver a complete new report.
    cursor = END;
    if (rs_joy_requested && iocore_attachinp(DATA_PORT, read_pad) == SUCCESS)
        iocore_attachinp(STATUS_PORT, read_pad);
}
