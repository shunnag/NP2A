// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#include "mix.h"
#include <assert.h>
#include <stdio.h>

enum { BASE = 0x200000, FRAMES = 49157 };
// Discontinuous host pages with guard bytes. Reads across a physical
// boundary must fetch from the other page, including interpolation.
typedef struct {
    uint8_t data[MIX_BUFFER_MAX / MIX_PAGE][MIX_PAGE + 16];
    unsigned count, calls;
} RAM;
static RAM ram;
static RSMix card;
static uint64_t active;
static int32_t output[2 * FRAMES], split[2 * FRAMES];

static const uint8_t *resolve(void *opaque, uint32_t addr)
{
    RAM *r = opaque;
    assert(!(addr & (MIX_PAGE - 1)));
    r->calls++;
    unsigned index = (addr - BASE) / MIX_PAGE;
    return index < r->count ? r->data[index] : NULL;
}

static void reset(void)
{
    rs_mix_reset(&card);
    active = 0;
    ram.count = MIX_BUFFER_MAX / MIX_PAGE;
    ram.calls = 0;
    memset(ram.data, 0xde, sizeof ram.data);
    memset(output, 0, sizeof output);
    assert(rs_mix_valid(&card));
    assert(!rs_mix_mask(&card));
    assert(rs_mix_read(&card, MIX_ID) == MIX_SIGNATURE);
}

static void reg(unsigned cmd, uint32_t x)
{
    assert(rs_mix_write(&card, &active, cmd, x));
    assert(rs_mix_valid(&card));
    assert(rs_mix_mask(&card) == active);
}

static void reject(unsigned cmd, uint32_t x)
{
    RSMix copy = card;
    uint64_t old = active;
    assert(!rs_mix_write(&card, &active, cmd, x));
    assert(old == active && !memcmp(&card, &copy, sizeof card));
}

static unsigned run(unsigned slot, unsigned format, unsigned size, unsigned rate)
{
    unsigned b = MIX_VOICES + slot * MIX_STRIDE;
    reg(b + MIX_PHYS, BASE);
    reg(b + MIX_FORMAT, format);
    reg(b + MIX_BYTES, size);
    reg(b + MIX_RATE, rate);
    reg(b + MIX_GAIN, 0);
    reg(b + MIX_GAIN + (format & MIX_STEREO ? 12 : 4), 0);
    reg(b + MIX_CTRL, MIX_RUN);
    return b;
}

static void render(unsigned n, unsigned hz)
{
    rs_mix_render(&card, active, output, n, hz, resolve, &ram);
    assert(rs_mix_valid(&card));
}

static void bounds(void)
{
    reset();
    unsigned b = MIX_VOICES;
    reject(0, 1);
    reject(MIX_ID, 1);
    reject(MIX_LIMIT, 0);
    reject(UINT32_MAX, 0);
    reject(b + MIX_CTRL, MIX_RUN);
    reject(b + MIX_RATE, MIX_MIN_HZ - 1);
    reject(b + MIX_RATE, MIX_MAX_HZ + 1);
    reject(b + MIX_FORMAT, 4);
    reject(b + MIX_BYTES, MIX_BUFFER_MAX + 1);
    reject(b + MIX_PHYS, BASE + 1);
    reject(b + MIX_PHYS, 0x10f000);
    reject(b + MIX_PHYS, 0xffff1000);
    reject(b + MIX_PLAYHEAD, 0);
    reject(b + MIX_GAIN + 1, 0);
    reject(b + MIX_GAIN + 16, 0);
    assert(rs_mix_read(&card, b + 1) == UINT32_MAX && rs_mix_read(&card, MIX_LIMIT) == UINT32_MAX);
    reg(b + MIX_PHYS, BASE);
    reg(b + MIX_BYTES, 2);
    reg(b + MIX_RATE, 44100);
    reg(b + MIX_FORMAT, 3);
    reject(b + MIX_CTRL, MIX_RUN);
    reg(b + MIX_BYTES, MIX_BUFFER_MAX);
    reg(b + MIX_CTRL, MIX_RUN);
    reject(b + MIX_PHYS, 0);
    reject(b + MIX_BYTES, 0);
    reject(b + MIX_FORMAT, 0);
    reject(b + MIX_CTRL, 4);
    ram.count--;
    output[1] = 321;
    render(2, 44100);
    assert(ram.calls == MIX_BUFFER_MAX / MIX_PAGE && !rs_mix_read(&card, b + MIX_PLAYHEAD));
    assert(output[1] == 321);
    ram.count++;
    render(2, 44100);
    assert(rs_mix_read(&card, b + MIX_PLAYHEAD) == 8);
    ram.count = 0;
    render(1, 44100);
    assert(rs_mix_read(&card, b + MIX_PLAYHEAD) == 8);
    reg(b + MIX_CTRL, MIX_PAUSE);
    reg(b + MIX_PHYS, 0);
    reject(b + MIX_CTRL, MIX_RUN);
    assert(!rs_mix_read(&card, b + MIX_PLAYHEAD));
    reg(b + MIX_CTRL, MIX_STOP);
}

static void put16(unsigned offset, int16_t v)
{
    uint8_t *p = &ram.data[offset / MIX_PAGE][offset % MIX_PAGE];
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)((uint16_t)v >> 8);
}

static void samples(void)
{
    reset();
    unsigned b = run(47, MIX_16BIT | MIX_STEREO, MIX_PAGE + 4, 22050);
    assert(active == UINT64_C(1) << 47);
    put16(0, -2048);
    put16(2, 2048);
    put16(MIX_PAGE - 4, -32768);
    put16(MIX_PAGE - 2, 32767);
    put16(MIX_PAGE, 8192);
    put16(MIX_PAGE + 2, -4096);
    render(2051, 44100);
    const int32_t want[] = {-32768, 32767, -12288, 14336, 8192, -4096, 3072, -1024, -2048, 2048};
    assert(!memcmp(output + 2 * 2046, want, sizeof want));
    reg(b + MIX_CTRL, MIX_PAUSE);
    unsigned calls = ram.calls;
    render(25, 44100);
    assert(ram.calls == calls && !card.voice[47].position && card.voice[47].fraction == 22050);
    reg(b + MIX_CTRL, MIX_RUN);
    reg(b + MIX_RATE, 48000);
    render(1, 48000);
    assert(card.voice[47].position == 4 && card.voice[47].fraction == 24000);
    reg(b + MIX_CTRL, MIX_STOP);
    assert(!active && !card.voice[47].position && !card.voice[47].fraction);

    reset();
    ram.data[0][0] = 0;
    ram.data[0][1] = 255;
    ram.data[0][2] = 128;
    b = run(0, 0, 3, 11025);
    render(4, 33075);
    assert(output[0] == -32768 && output[1] == -32768);
    assert(output[2] == -11008 && output[4] == 10752 && output[6] == 32512);
    reg(MIX_MUTE, 1);
    render(2, 33075);
    assert(output[0] == -32768 && output[1] == -11093);
    reg(MIX_MUTE, 0);
    reg(b + MIX_CTRL, MIX_STOP);
    reg(b + MIX_GAIN, (uint32_t)(-6 * MIX_ONE));
    reg(MIX_MASTER_R, (uint32_t)(-96 * MIX_ONE));
    reg(b + MIX_CTRL, MIX_RUN);
    output[0] = output[1] = 0;
    render(1, 11025);
    assert(output[0] == -16423 && output[1] == 0);
    assert(rs_mix_gain(INT32_MAX) == MIX_ONE && !rs_mix_gain(INT32_MIN));

    reset();
    put16(0, 1000);
    put16(2, -4000);
    b = run(0, 3, 4, 44100);
    reg(b + MIX_GAIN + 4, 0);
    reg(b + MIX_GAIN + 8, 0);
    reg(b + MIX_GAIN + 12, (uint32_t)INT32_MIN);
    render(1, 44100);
    assert(output[0] == -3000 && output[1] == 1000);
    reset();
    ram.data[0][0] = 255;
    ram.data[0][1] = 0;
    for (unsigned i = 0; i < MIX_SLOTS; i++) run(i, MIX_STEREO, 2, 100000);
    output[2] = INT32_MAX - 1;
    output[3] = INT32_MIN + 1;
    render(2, 8000);
    assert(output[0] == 32512 * MIX_SLOTS && output[1] == -32768 * MIX_SLOTS);
    assert(output[2] == INT32_MAX && output[3] == INT32_MIN);
}

static void deterministic(void)
{
    const unsigned in[] = {100, 11025, 14700, 15425, 22050, 44100, 48000, 100000};
    const unsigned out[] = {8000, 44100, 48000, 96000};
    unsigned cases = 0;
    for (unsigned f = 0; f < 4; ++f) {
        unsigned step = (1 + (f & MIX_16BIT)) * (1 + !!(f & MIX_STEREO));
        for (unsigned i = 0; i < sizeof in / sizeof *in; ++i)
        for (unsigned j = 0; j < sizeof out / sizeof *out; ++j) {
            reset();
            for (unsigned k = 0; k < MIX_BUFFER_MAX; k++)
                ram.data[k / MIX_PAGE][k % MIX_PAGE] = (uint8_t)((k * 119 + k / 17) >> 1);
            run(2, f, 4111 * step, in[i]);
            RSMix saved = card;
            render(FRAMES, out[j]);
            uint64_t total = (uint64_t)FRAMES * in[i];
            assert(card.voice[2].position == (total / out[j]) % 4111 * step);
            assert(card.voice[2].fraction == total % out[j]);
            memset(split, 0, sizeof split);
            for (unsigned at = 0, n; at < FRAMES; at += n) {
                n = (at + 31) % 329 + 1;
                if (n > FRAMES - at) n = FRAMES - at;
                rs_mix_render(&saved, rs_mix_mask(&saved), split + 2 * at, n, out[j], resolve, &ram);
            }
            assert(!memcmp(&saved, &card, sizeof card));
            assert(!memcmp(split, output, sizeof split));
            cases++;
        }
    }
    printf("RS-Mix: %u format/rate combinations, %u stereo frames, split/resume identical\n",
           cases, cases * FRAMES);
}

int main(void)
{
    bounds();
    samples();
    deterministic();
    puts("RS-Mix: 48 voices, cross-page DMA, gains, pause, mute and invalid registers OK");
    return 0;
}
