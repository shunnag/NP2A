// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "idle.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    uint8_t code[1024], data[1024];
    unsigned miss, reads;
    bool readonly;
} Image;

static const uint8_t *borrow(const void *context, unsigned seg, uint32_t at, unsigned n, bool store)
{
    Image *m = (Image *)context;
    if (seg == RS_FS) at += 128;
    if (++m->reads == m->miss || at > 1024 - n || (store && m->readonly)) return NULL;
    return (seg == RS_CS ? m->code : m->data) + at;
}

static void word(Image *m, uint32_t at, uint32_t value)
{
    memcpy(m->data + at, &value, 4);
}

int main(void)
{
    Image m = {0};
    RSIdleView v = {.pc = 256, .flags = {RS_PF | RS_ZF, 0}, .context = &m, .borrow = borrow};
    v.reg[RS_SP] = 512;
    v.reg[RS_BX] = 24;
    v.reg[RS_CX] = 32;
    v.reg[RS_DX] = 71;
    v.reg[RS_DI] = 20;
    const uint8_t loop[] = {
        0x8d,0x4b,8, 0xff,0x11, 0xf3,0x90,                 // lea ecx,[ebx+8], call [ecx], pause
        0x90,0x90,0x90,0x90,0x90,0x90,0x90, 0xfb,0x90,  // sti + shadow
        0x90,0xfa, 0x83,0x3f,0, 0x74,0xe9, 0xf4          // cli, cmp [edi],0, je back
    };
    const uint8_t poll[] = {
        0x64,0x8b,0x15,4,0,0,0, 0x3b,0x51,4, 0x76,1, 0xf4,0xc3
    };
    memcpy(m.code + 240, loop, sizeof(loop));
    memcpy(m.code + 640, poll, sizeof(poll));
    word(&m, 32, 640);
    word(&m, 508, 245);
    word(&m, 132, 71);
    word(&m, 36, 71);
    assert(rs_idle_period(&v) == 59);
    // Miss any code page, input, saved return address or stack permission.
    unsigned reads = m.reads;
    for (m.miss = 1; m.miss <= reads; m.miss++) {
        m.reads = 0;
        assert(!rs_idle_period(&v));
    }
    m.miss = 0;
    m.readonly = true;
    assert(!rs_idle_period(&v));
    m.readonly = false;
    for (unsigned i = 0; i < 5; i++) {
        unsigned at = (unsigned[]){132, 20, 32, 36, 508}[i];
        m.data[at] ^= 1;
        assert(!rs_idle_period(&v));
        m.data[at] ^= 1;
    }
    v.flags.ov = 1;
    assert(!rs_idle_period(&v));
    v.flags.ov = 0;
    v.pci_entry = 256;
    assert(!rs_idle_period(&v));
    v.pci_entry = 0;
    // A BIOS entry, any effectful instruction, endless branch, second
    // shadow, unbalanced stack or changed load destination must decline.
    for (unsigned i = 0; i < 8; ++i) {
        m.code[255] = (uint8_t[]){0xfa,0xfb,0x9d,0xee,0xf4,0xcc,0x40,0xf3}[i];
        assert(!rs_idle_period(&v));
    }
    m.code[255] = 0x90;
    m.code[262] = 0xfe;
    assert(!rs_idle_period(&v));
    m.code[262] = 0xe9;
    assert(rs_idle_period(&v) == 59);
    for (unsigned i = 0; i < 256; ++i) {
        // Run mutations under ASan and UBSan, including alternative
        // instruction lengths, branches, SIB addressing and prefixes.
        for (unsigned j = 0; j < sizeof(loop) + sizeof(poll); j++) {
            unsigned pos = j < sizeof(loop) ? 240 + j : 640 + j - sizeof(loop);
            uint8_t old = m.code[pos];
            m.code[pos] = (uint8_t)i;
            (void)rs_idle_period(&v);
            m.code[pos] = old;
        }
    }
    puts("RS idle: fixed point, access misses, non-idempotent exits and code mutations OK");
}
