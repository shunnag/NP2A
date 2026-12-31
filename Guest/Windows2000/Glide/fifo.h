/* Account for the Glide adapter's pending vertex list.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <stdint.h>

// Voodoo2 status, section 5.1. There is no separate PCI
// backlog. Account one memory FIFO slot per DWORD of vertex data.
static inline uint32_t glide_fifo_status(unsigned words)
{
    return 63u | ((65535u - words) << 12) | (words ? 1u << 9 : 0);
}

static inline unsigned glide_fifo_used(uint32_t status)
{
    return 65535u - ((status >> 12) & 65535u);
}

// Voodoo2 Glide 3 returns the expanded level before the raw entry count.
static inline unsigned glide_fifo_expanded(unsigned words)
{
    return (words << 8) + (words >> 8);
}

// A reservation includes one packet header. Compare by subtraction so
// even a client supplying INT_MAX cannot overflow the size calculation.
static inline int glide_fifo_needs_room(unsigned free_bytes, int bytes)
{
    return bytes >= 0 && (free_bytes < 4 || (unsigned)bytes > free_bytes - 4);
}
