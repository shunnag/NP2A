// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Optional RS-Mix playback engine. Aligned DWORD access in the shared
// display control page. All offsets are in bytes. No host pointers.
#ifndef NP2A_RS_MIXREG_H
#define NP2A_RS_MIXREG_H

enum {
    MIX_ID = 0x100, MIX_SIGNATURE = 0x31585352, // "RSX1"
    // NPDISP 0.4 can own [0x100,0x180). In that profile the four
    // global registers start here instead. The voice table never moves.
    MIX_ALT_ID = 0x180,
    MIX_MASTER_L = 0x104, MIX_MASTER_R = 0x108, MIX_MUTE = 0x10c,
    MIX_VOICES = 0x200, MIX_STRIDE = 64, MIX_SLOTS = 48,
    MIX_LIMIT = MIX_VOICES + MIX_SLOTS * MIX_STRIDE,
    MIX_CTRL = 0, MIX_PHYS = 4, MIX_BYTES = 8, MIX_RATE = 12,
    MIX_FORMAT = 16, MIX_PLAYHEAD = 20, MIX_GAIN = 24,
    MIX_STOP = 0, MIX_PAUSE = 2, MIX_RUN = 3, // KSSTATE
    MIX_16BIT = 1, MIX_STEREO = 2, MIX_BUFFER_MAX = 65536,
    MIX_MIN_HZ = 100, MIX_MAX_HZ = 100000
};

#endif
