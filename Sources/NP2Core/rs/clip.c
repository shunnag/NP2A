// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Independent implementation of the byte interface used by NP21/W's
// Windows 2000 NPCLIP. The endpoint is an in-memory text buffer. Only
// explicit user commands can transfer text to or from macOS.
#include "clip.h"
#include <stdlib.h>
#include <string.h>

enum {
    INFO, MODE, FORMAT, SEQUENCE, READ_BEGIN = 0x10, READ_END, READ_ACK,
    WRITE_BEGIN = 0x20, WRITE_END, RESULT, ABORT = 0x7f
};
enum {
    OK, EMPTY, UNKNOWN = 0x81, STATE, LENGTH, ENCODING, SESSION, OUTDATED,
    NOMEM = 0x88, TRANSACTION = 0x8c
};
enum { IDLE, READING, READ_DONE, CONFIRMING, WRITING, WRITE_DONE };

static uint32_t word(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t dword(const uint8_t *p)
{
    return word(p) | (word(p + 2) << 16);
}

static bool well_formed(const uint8_t *p, uint32_t n)
{
    if (n & 1) return false;
    for (uint32_t i = 0; i < n; i += 2) {
        uint32_t first = word(p + i);
        if (!first || (first >= 0xdc00 && first < 0xe000)) return false;
        if (first >= 0xd800 && first < 0xdc00) {
            i += 2;
            if (i == n || word(p + i) - 0xdc00u >= 1024) return false;
        }
    }
    return true;
}

void rs_clip_reset(RSClip *c, bool enabled)
{
    // Even numbers indicate a fresh device with no format. A saved
    // Windows driver always holds an odd, negotiated ID, including
    // when the emulator starts over in another host process.
    uint32_t next = (c->session & ~1u) + 2;
    free(c->incoming);
    free(c->outgoing);
    free(c->writing);
    *c = (RSClip){.session = next ? next : 2, .enabled = enabled};
}

static void respond(RSClip *c, uint8_t status)
{
    c->error = status >= 0x80;
    c->cursor = 0;
    c->length = 1;
    c->reply[0] = status;
}

static void discard(RSClip *c, uint8_t status)
{
    free(c->writing);
    c->writing = NULL;
    c->phase = IDLE;
    c->need = c->count = 0;
    c->index = c->size = 0;
    respond(c, status);
}

// Every reply is the status byte plus at most three little-endian dwords.
static void append(RSClip *c, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        c->reply[c->length++] = (uint8_t)(value >> (8 * i));
}

static bool idle(const RSClip *c)
{
    return c->phase == IDLE && !c->need && c->cursor == c->length;
}

static bool advance(RSClip *c)
{
    if (++c->generation) return true;
    rs_clip_reset(c, true);
    return false;
}

bool rs_clip_send(RSClip *c, uint32_t session, const uint8_t *text, uint32_t bytes)
{
    if (!c->enabled || !c->limit || c->session != session || !text || !bytes ||
        bytes > c->limit || c->offered || !idle(c) || !well_formed(text, bytes)) return false;
    uint8_t *copy = malloc(bytes);
    if (!copy) return false;
    memcpy(copy, text, bytes);
    if (!advance(c)) {
        free(copy);
        return false;
    }
    c->outgoing = copy;
    c->offered = c->generation;
    c->outgoing_size = bytes;
    return true;
}

bool rs_clip_receive(RSClip *c, uint32_t session, uint32_t generation, uint8_t *text, uint32_t bytes)
{
    if (!c->enabled || c->session != session || !text || !bytes ||
        c->received != generation || bytes != c->incoming_size) return false;
    memcpy(text, c->incoming, bytes);
    free(c->incoming);
    c->incoming = NULL;
    c->incoming_size = c->received = 0;
    return true;
}

static void consumed(RSClip *c)
{
    free(c->outgoing);
    c->outgoing = NULL;
    c->offered = c->outgoing_size = 0;
}

static void execute(RSClip *c)
{
    const uint8_t *p = c->parameters;
    uint32_t id = dword(p + 4);
    c->need = 0;
    respond(c, OK);
    switch (c->command) {
    case INFO:
        append(c, 0x4c43504e); // NPCL
        append(c, 0x003f0101);
        append(c, RS_CLIP_MAX);
        return;
    case MODE:
        c->reply[c->length++] = 3;
        return;
    case SEQUENCE:
        append(c, c->session);
        append(c, c->generation);
        append(c, c->offered);
        return;
    }
    if (dword(p) != c->session) {
        discard(c, SESSION);
        return;
    }
    if (c->command == FORMAT) {
        uint32_t limit = dword(p + 7);
        if (p[4] != 1 || word(p + 5) != 1200) { discard(c, ENCODING); return; }
        if (limit < 2) { discard(c, LENGTH); return; }
        rs_clip_reset(c, true);
        c->session |= 1;
        c->limit = limit > RS_CLIP_MAX ? RS_CLIP_MAX : limit;
        respond(c, OK);
        append(c, c->session);
        c->reply[c->length++] = 1;
        c->reply[c->length++] = (uint8_t)(1200 & 255);
        c->reply[c->length++] = 1200 >> 8;
        append(c, c->limit);
        return;
    }
    if (!c->limit) { discard(c, STATE); return; }

    switch (c->command) {
    case READ_BEGIN:
        if (!c->offered) { respond(c, EMPTY); return; }
        append(c, c->offered);
        append(c, c->generation);
        append(c, c->outgoing_size);
        c->index = 0;
        c->phase = READING;
        break;
    case READ_END:
        if (id != c->offered) { discard(c, TRANSACTION); return; }
        c->phase = CONFIRMING;
        break;
    case READ_ACK:
        if (id != c->offered) { discard(c, TRANSACTION); return; }
        if (p[8] > 2) { discard(c, ENCODING); return; }
        if (p[8] != 2) consumed(c);
        c->phase = IDLE;
        break;
    case WRITE_BEGIN: {
        uint32_t n = dword(p + 12);
        if (id <= c->last_id) { discard(c, TRANSACTION); return; }
        if (dword(p + 8) != c->generation) { discard(c, OUTDATED); return; }
        if ((n & 1) || n > c->limit) { discard(c, LENGTH); return; }
        c->writing = n ? malloc(n) : NULL;
        if (n && !c->writing) { discard(c, NOMEM); return; }
        c->last_id = id;
        c->result = c->index = 0;
        c->size = n;
        c->phase = n ? WRITING : WRITE_DONE;
        break;
    }
    case WRITE_END:
        if (id != c->last_id) { discard(c, TRANSACTION); return; }
        if (!well_formed(c->writing, c->size)) { discard(c, ENCODING); return; }
        // The host cannot publish during a transaction. Commit the
        // complete message before reporting a synchronous success.
        if (!advance(c)) { respond(c, SESSION); return; }
        consumed(c);
        free(c->incoming);
        c->incoming = c->writing;
        c->incoming_size = c->size;
        c->received = c->size ? c->generation : 0;
        c->writing = NULL;
        c->result = id;
        c->result_generation = c->generation;
        c->phase = IDLE;
        break;
    case RESULT:
        if (!id || id != c->result) respond(c, TRANSACTION);
        else append(c, c->result_generation);
        break;
    }
}

static void command(RSClip *c, uint8_t op)
{
    if (op == ABORT) { discard(c, OK); return; }
    if (c->need || c->cursor != c->length || c->phase == READING || c->phase == WRITING ||
        ((c->phase == READ_DONE) != (op == READ_END)) ||
        ((c->phase == WRITE_DONE) != (op == WRITE_END)) ||
        (c->phase == CONFIRMING && op != READ_ACK && op != SEQUENCE) ||
        (op == READ_ACK && c->phase != CONFIRMING)) {
        discard(c, STATE);
        return;
    }
    c->command = op;
    c->count = 0;
    switch (op) {
    case INFO: case MODE: case SEQUENCE: execute(c); break;
    case FORMAT: c->need = 11; break;
    case READ_BEGIN: c->need = 4; break;
    case READ_END: case WRITE_END: case RESULT: c->need = 8; break;
    case READ_ACK: c->need = 9; break;
    case WRITE_BEGIN: c->need = 16; break;
    default: discard(c, UNKNOWN);
    }
}

void rs_clip_write(RSClip *c, bool data, uint8_t byte)
{
    if (!c->enabled) return;
    if (!data) command(c, byte);
    else if (c->cursor != c->length) discard(c, STATE);
    else if (c->need) {
        c->parameters[c->count++] = byte;
        if (c->count == c->need) execute(c);
    } else if (c->phase == WRITING) {
        c->writing[c->index++] = byte;
        if (c->index == c->size) c->phase = WRITE_DONE;
    } else discard(c, STATE);
}

uint8_t rs_clip_read(RSClip *c, bool data)
{
    if (!c->enabled) return 0xff;
    if (!data) {
        return 0x83 | (c->offered ? 4 : 0) | (c->limit && idle(c) ? 8 : 0) |
               (c->phase >= READING && c->phase <= CONFIRMING ? 16 : 0) |
               (c->phase >= WRITING ? 32 : 0) | (c->error ? 64 : 0);
    }
    if (c->cursor < c->length) return c->reply[c->cursor++];
    if (!c->need && c->phase == READING) {
        uint8_t b = c->outgoing[c->index++];
        if (c->index == c->outgoing_size) c->phase = READ_DONE;
        return b;
    }
    discard(c, STATE);
    c->length = 0;
    return 0xff;
}
