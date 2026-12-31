/* Appended to clip_ports.c in the temporary test build.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <string.h>

__attribute__((visibility("default"))) int clip_version(int enabled)
{
    for (const char *key = "npclip"; *key; ++key) iocore_out8(0x7ef, *key);
    const char *expected = enabled ? "NPCL0101" : "NOCL";
    do {
        if (iocore_inp8(0x7ef) != *expected) return 0;
    } while (*expected++);
    return rs_clip.enabled == !!enabled;
}

static void clip_put32(uint32_t v)
{
    for (int i = 0; i < 4; ++i) iocore_out8(DATA_PORT, (v >> (8 * i)) & 255);
}

__attribute__((visibility("default"))) int clip_connect(uint32_t session)
{
    iocore_out8(CONTROL_PORT, 2);
    clip_put32(session);
    iocore_out8(DATA_PORT, 1);
    iocore_out8(DATA_PORT, 0xb0);
    iocore_out8(DATA_PORT, 4);
    clip_put32(1024);
    for (unsigned i = 0; i < 12; ++i) {
        if (!i && iocore_inp8(DATA_PORT)) return 0;
        if (i) (void)iocore_inp8(DATA_PORT);
    }
    return iocore_inp8(CONTROL_PORT) == 0x8b;
}

__attribute__((visibility("default"))) int clip_copy(const uint8_t *bytes, unsigned n)
{
    uint32_t session = rs_clip.session;
    iocore_out8(CONTROL_PORT, 0x10);
    clip_put32(session);
    if (iocore_inp8(DATA_PORT)) return 0;
    for (unsigned i = 0; i < 12; ++i) (void)iocore_inp8(DATA_PORT);
    for (unsigned i = 0; i < n; ++i)
        if (iocore_inp8(DATA_PORT) != bytes[i]) return 0;
    iocore_out8(CONTROL_PORT, 0x11);
    clip_put32(session);
    clip_put32(1);
    if (iocore_inp8(DATA_PORT)) return 0;
    iocore_out8(CONTROL_PORT, 0x12);
    clip_put32(session);
    clip_put32(1);
    iocore_out8(DATA_PORT, 0);
    if (iocore_inp8(DATA_PORT)) return 0;

    iocore_out8(CONTROL_PORT, 0x20);
    clip_put32(session);
    clip_put32(1);
    clip_put32(1);
    clip_put32(n);
    if (iocore_inp8(DATA_PORT)) return 0;
    for (unsigned i = 0; i < n; ++i) iocore_out8(DATA_PORT, bytes[i]);
    iocore_out8(CONTROL_PORT, 0x21);
    clip_put32(session);
    clip_put32(1);
    return !iocore_inp8(DATA_PORT);
}
