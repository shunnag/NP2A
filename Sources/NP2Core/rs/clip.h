// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_CLIP_H
#define NP2A_RS_CLIP_H
#include <stdint.h>
#include <stdbool.h>

// NP21/W NPCLIP 1.1 wire protocol, Windows NT UTF-16LE subset.
// Zero-initialize once. Access only on the emulation thread, never from
// a platform clipboard observer. None of this structure is serialized.
enum { RS_CLIP_MAX = 1024 * 1024 };
typedef struct {
    uint32_t session, generation, limit;
    uint32_t offered, outgoing_size, incoming_size, received;
    uint32_t last_id, result, result_generation, size, index;
    uint8_t *outgoing, *incoming, *writing;
    uint8_t parameters[16], reply[13];
    uint8_t command, phase, need, count, cursor, length;
    bool enabled, error;
} RSClip;

void rs_clip_reset(RSClip *, bool enabled);
uint8_t rs_clip_read(RSClip *, bool data);
void rs_clip_write(RSClip *, bool data, uint8_t byte);

// A nonzero session and generation identify the exact text intended.
// Successful receipt consumes the guest's last complete update.
bool rs_clip_send(RSClip *, uint32_t session, const uint8_t *text, uint32_t bytes);
bool rs_clip_receive(RSClip *, uint32_t session, uint32_t generation, uint8_t *text, uint32_t bytes);

#if defined(NP2A_RS)
extern RSClip rs_clip;
extern uint8_t rs_clip_requested;
void rs_clip_bind(void);
#endif
#endif
