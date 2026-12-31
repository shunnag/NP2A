// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include <compiler.h>
#include <io/iocore.h>
#include "clip.h"

enum { CONTROL_PORT = 0x7f0, DATA_PORT = 0x7f1 };
RSClip rs_clip;
uint8_t rs_clip_requested;

static UINT IOINPCALL input(UINT port)
{
    return rs_clip_read(&rs_clip, port == DATA_PORT);
}

static void IOOUTCALL output(UINT port, UINT value)
{
    rs_clip_write(&rs_clip, port == DATA_PORT, (uint8_t)value);
}

void rs_clip_bind(void)
{
    rs_clip_reset(&rs_clip, rs_clip_requested);
    if (!rs_clip.enabled) return;
    if (iocore_attachinp(CONTROL_PORT, input) != SUCCESS ||
        iocore_attachinp(DATA_PORT, input) != SUCCESS ||
        iocore_attachout(CONTROL_PORT, output) != SUCCESS ||
        iocore_attachout(DATA_PORT, output) != SUCCESS)
        rs_clip_reset(&rs_clip, false);
}
