// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "clip.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

static RSClip c;
static void command(uint8_t v) { rs_clip_write(&c, false, v); }
static void put(uint8_t v) { rs_clip_write(&c, true, v); }
static uint8_t get(void) { return rs_clip_read(&c, true); }
static uint8_t status(void) { return rs_clip_read(&c, false); }

static void send(uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i) put((uint8_t)(v >> (8 * i)));
}

static uint32_t read32(void)
{
    uint32_t v = 0;
    for (unsigned i = 0; i < 4; ++i) v |= (uint32_t)get() << (8 * i);
    return v;
}

static void negotiate(uint8_t format, uint32_t limit)
{
    command(2);
    send(c.session);
    put(format);
    put(0xb0);
    put(4);
    send(limit);
}

static void format(void)
{
    uint32_t old = c.session;
    negotiate(2, 512);
    assert(get() == 0x84 && c.session == old && (status() & 64));
    negotiate(1, 0);
    assert(get() == 0x83 && c.session == old);
    negotiate(1, 0xffffffff);
    assert(get() == 0 && read32() == c.session && c.session && old != c.session);
    assert(c.session & 1);
    assert(get() == 1 && get() == 0xb0 && get() == 4);
    assert(read32() == RS_CLIP_MAX && status() == 0x8b);
}

static void transfer(uint8_t op, uint32_t id)
{
    command(op);
    send(c.session);
    send(id);
}

static void begin(uint32_t id, uint32_t size)
{
    transfer(0x20, id);
    send(c.generation);
    send(size);
}

// Two lines of Japanese and a non-BMP character. No terminator on the wire.
static const uint8_t text[] = { 0xe5, 0x65, 13, 0, 10, 0, 0x3c, 0xd8, 0x00, 0xdf };
static void outbound(void)
{
    command(0x10);
    send(c.session);
    assert(get() == 1);
    assert(!rs_clip_send(&c, c.session - 1, text, sizeof(text)));
    assert(!rs_clip_send(&c, c.session, text, sizeof(text) - 2));
    assert(!rs_clip_send(&c, c.session, text, sizeof(text) - 1));
    assert(rs_clip_send(&c, c.session, text, sizeof(text)));
    assert(status() == 0x8f);
    for (int retry = 2; retry >= 0; --retry) {
        command(0x10);
        send(c.session);
        assert(get() == 0 && read32() == 1 && read32() == 1 && read32() == sizeof(text));
        assert(status() == 0x97);
        assert(!rs_clip_send(&c, c.session, text, sizeof(text)));
        for (unsigned i = 0; i < sizeof(text); ++i) assert(get() == text[i]);
        transfer(0x11, 1);
        assert(get() == 0);
        command(3);
        assert(!get() && read32() == c.session && read32() == 1 && read32() == 1);
        transfer(0x12, 1);
        put(retry ? 2 : 0);
        assert(get() == 0);
    }
    assert(status() == 0x8b && !c.outgoing);
}

static void inbound(void)
{
    begin(1, RS_CLIP_MAX + 2);
    assert(get() == 0x83);
    begin(1, 1);
    assert(get() == 0x83);
    transfer(0x20, 1);
    send(0);
    send(6);
    assert(get() == 0x86);
    begin(1, sizeof(text));
    assert(get() == 0 && status() == 0xa3);
    assert(!rs_clip_send(&c, c.session, text, sizeof(text)));
    for (unsigned i = 0; i < sizeof(text); ++i) put(text[i]);
    transfer(0x21, 1);
    assert(!get() && status() == 0x8b);
    transfer(0x22, 1);
    assert(!get() && read32() == 2);
    begin(1, 8);
    assert(get() == 0x8c);
    begin(2, 2);
    assert(get() == 0);
    put(0);
    put(0);
    transfer(0x21, 2);
    assert(get() == 0x84);
    begin(3, 2);
    assert(!get());
    put(1);
    put(0xdc);
    transfer(0x21, 3);
    assert(get() == 0x84);
    uint8_t b[sizeof(text)];
    assert(!rs_clip_receive(&c, c.session - 1, 2, b, sizeof(b)));
    assert(!rs_clip_receive(&c, c.session, 1, b, sizeof(b)));
    assert(!rs_clip_receive(&c, c.session, 2, b, sizeof(b) - 2));
    assert(rs_clip_receive(&c, c.session, 2, b, sizeof(b)) && !memcmp(b, text, sizeof(b)));
    assert(!rs_clip_receive(&c, c.session, 2, b, sizeof(b)));
    begin(4, 0);
    assert(!get());
    transfer(0x21, 4);
    assert(!get() && c.generation == 3 && !c.incoming);
}

int main(void)
{
    command(0);
    assert(get() == 0xff && status() == 0xff);
    rs_clip_reset(&c, true);
    assert(!(c.session & 1));
    command(0);
    assert(!get() && read32() == 0x4c43504e && read32() == 0x003f0101 && read32() == RS_CLIP_MAX);
    command(1);
    assert(!get() && get() == 3);
    command(0x36);
    assert(get() == 0x81); // No DOS device
    format();
    outbound();
    inbound();
    command(0x10);
    send(c.session - 1);
    assert(get() == 0x85);
    begin(5, RS_CLIP_MAX);
    assert(!get());
    for (unsigned i = 0; i < RS_CLIP_MAX; ++i) put((i & 1) ? 0 : 'A');
    transfer(0x21, 5);
    assert(!get() && c.incoming_size == RS_CLIP_MAX);
    begin(6, 8);
    assert(!get());
    put(1);
    command(0x7f);
    assert(!get() && !c.writing && c.incoming);
    command(2);
    put(1);
    command(0);
    assert(get() == 0x82);
    assert(get() == 0xff && (status() & 64));
    c.generation = UINT32_MAX;
    assert(!rs_clip_send(&c, c.session, text, sizeof(text)));
    assert(!c.limit && !c.incoming);
    format();
    assert(rs_clip_send(&c, c.session, text, sizeof(text)));
    begin(1, 32);
    rs_clip_reset(&c, false);
    assert(!c.incoming && !c.outgoing && !c.writing && !c.limit && status() == 0xff);
    c.session = UINT32_MAX;
    rs_clip_reset(&c, true);
    assert(c.session && !(c.session & 1));
    puts("NPCLIP Windows NT UTF-16 transfers, transaction limits and disposal OK");
}
