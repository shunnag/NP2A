// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_VOODOO2_H
#define NP2A_RS_VOODOO2_H
#include <stdbool.h>
#include <stdint.h>

struct TagStatFlagHandle;
struct np2a_framebuffer;
struct np2a_rgb565;
struct ND2;

extern uint8_t rs_v2_requested;
extern unsigned rs_v2_count;
extern uint8_t rs_v2_pages[256];

static inline bool rs_v2_mmio(uint32_t address)
{
    return rs_v2_pages[address >> 24] != 0;
}

unsigned rs_v2_transfer(struct ND2 *d, uint32_t op);
void rs_v2_reset(void);
void rs_v2_rebind(void);
void rs_v2_destroy(void);
uint32_t rs_v2_read(uint32_t address, unsigned bytes);
void rs_v2_write(uint32_t address, unsigned bytes, uint32_t value);
bool rs_v2_movsd(uint32_t address, const void *source, unsigned bytes);
void rs_v2_retrace(void);
void rs_v2_invalidate(void);
int rs_v2_display(struct np2a_framebuffer *fb);
bool rs_v2_planes(struct np2a_rgb565 *frame);
bool rs_v2_save(struct TagStatFlagHandle *file);
bool rs_v2_load(struct TagStatFlagHandle *file, unsigned size, bool restore);
#endif
