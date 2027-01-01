// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// WaveCyclic DMA reads on the emulation thread. This layer has no
// dependency on NT, the GPU, the playback queue or a host audio clock.
#ifndef NP2A_RS_MIX_H
#define NP2A_RS_MIX_H

#include "mixreg.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { MIX_PAGE = 4096, MIX_ONE = 65536 };

typedef struct {
    uint32_t state, physical, bytes, rate, format;
    uint32_t position, fraction, output_hz; // bytes + fraction/output_hz frames
    uint32_t gain[4]; // input-major 2x2 matrix, unity = 65536
} RSMixVoice;

// Serialized register image. Sample data stays in ordinary guest RAM.
typedef struct {
    uint32_t version, mute, master[2];
    RSMixVoice voice[MIX_SLOTS];
} RSMix;

_Static_assert(sizeof(RSMix) == (4 + 12 * MIX_SLOTS) * 4, "RS-Mix state layout");

static inline void rs_mix_reset(RSMix *m)
{
    *m = (RSMix){.version = MIX_SIGNATURE, .master = {MIX_ONE, MIX_ONE}};
}

static inline uint32_t rs_mix_gain(int32_t db)
{
    // KS volume is signed 16.16 dB. Keep all sample math integral.
    if (db >= 0) return MIX_ONE;
    if (db <= -96 * MIX_ONE) return 0;
    return (uint32_t)(MIX_ONE * pow(10., (double)db / (20 * MIX_ONE)) + 0.5);
}

static inline bool rs_mix_address(uint32_t physical)
{
    // Do not accept the first MiB, HMA, partial pages or wraparound.
    return physical >= 0x110000 && !(physical & (MIX_PAGE - 1)) &&
           physical <= UINT32_MAX - (MIX_BUFFER_MAX - 1);
}

static inline bool rs_mix_ready(const RSMixVoice *v)
{
    if (!rs_mix_address(v->physical) || v->format > 3 ||
        v->rate < MIX_MIN_HZ || v->rate > MIX_MAX_HZ ||
        !v->bytes || v->bytes > MIX_BUFFER_MAX) return false;
    unsigned mask = (v->format & MIX_16BIT ? 2u : 1u) * (v->format & MIX_STEREO ? 2u : 1u) - 1;
    return !(v->bytes & mask) && v->position < v->bytes && !(v->position & mask);
}

static inline bool rs_mix_valid(const RSMix *m)
{
    if (m->version != MIX_SIGNATURE || m->mute > 3 ||
        m->master[0] > MIX_ONE || m->master[1] > MIX_ONE) return false;
    for (unsigned i = 0; i < MIX_SLOTS; i++) {
        const RSMixVoice *v = m->voice + i;
        if (v->state > MIX_RUN || v->bytes > MIX_BUFFER_MAX ||
            v->format > 3 || (v->physical && !rs_mix_address(v->physical)) ||
            (v->rate && (v->rate < MIX_MIN_HZ || v->rate > MIX_MAX_HZ)) ||
            ((v->state == MIX_RUN || v->position || v->fraction) && !rs_mix_ready(v)) ||
            (v->fraction && v->fraction >= v->output_hz) ||
            (!v->state && (v->position || v->fraction || v->output_hz))) return false;
        for (unsigned j = 0; j < 4; j++) if (v->gain[j] > MIX_ONE) return false;
    }
    return true;
}

static inline uint64_t rs_mix_mask(const RSMix *m)
{
    uint64_t active = 0;
    for (unsigned i = 0; i < MIX_SLOTS; i++)
        if (m->voice[i].state == MIX_RUN) active |= UINT64_C(1) << i;
    return active;
}

// Only the ID, playback state and position have readback. Partial DWORDs
// and reserved offsets cannot start, reconfigure or acknowledge a voice.
static inline uint32_t rs_mix_read(const RSMix *m, unsigned off)
{
    if (off == MIX_ID) return MIX_SIGNATURE;
    if (off < MIX_VOICES || off >= MIX_LIMIT) return UINT32_MAX;
    const RSMixVoice *v = m->voice + (off - MIX_VOICES) / MIX_STRIDE;
    switch (off % MIX_STRIDE) {
    case MIX_PLAYHEAD: return v->position;
    case MIX_CTRL: return v->state;
    default: return UINT32_MAX;
    }
}

static inline bool rs_mix_write(RSMix *m, uint64_t *active, unsigned off, uint32_t x)
{
    if ((off & 3) || off >= MIX_LIMIT) return false;
    if (off == MIX_MUTE) {
        m->mute = x & 3;
        return true;
    }
    if (off == MIX_MASTER_L || off == MIX_MASTER_R) {
        m->master[(off - MIX_MASTER_L) / 4] = rs_mix_gain((int32_t)x);
        return true;
    }
    if (off < MIX_VOICES) return false;
    unsigned index = (off - MIX_VOICES) / MIX_STRIDE, cmd = off % MIX_STRIDE;
    RSMixVoice *v = m->voice + index;
    uint64_t bit = UINT64_C(1) << index;
    if (cmd == MIX_CTRL) {
        if (x > MIX_RUN || (x == MIX_RUN && !rs_mix_ready(v))) return false;
        if (x == MIX_STOP) v->position = v->fraction = v->output_hz = 0;
        v->state = x;
        *active = x == MIX_RUN ? *active | bit : *active & ~bit;
        return true;
    }
    if (cmd == MIX_RATE) {
        if (x < MIX_MIN_HZ || x > MIX_MAX_HZ) return false;
        v->rate = x;
        return true;
    }
    if (cmd >= MIX_GAIN && cmd < MIX_GAIN + 16) {
        v->gain[(cmd - MIX_GAIN) / 4] = rs_mix_gain((int32_t)x);
        return true;
    }
    // Serial programming: configure the DMA window before starting it.
    if (v->state == MIX_RUN) return false;
    switch (cmd) {
    case MIX_PHYS:
        if (x && !rs_mix_address(x)) return false;
        v->physical = x;
        break;
    case MIX_BYTES:
        if (x > MIX_BUFFER_MAX) return false;
        v->bytes = x;
        break;
    case MIX_FORMAT:
        if (x > 3) return false;
        v->format = x;
        break;
    default: return false;
    }
    if (!rs_mix_ready(v)) v->position = v->fraction = v->output_hz = 0;
    return true;
}

typedef const uint8_t *(*RSMixPage)(void *context, uint32_t physical);

static inline int rs_mix_sample(const uint8_t *p, bool wide)
{
    if (!wide) return ((int)*p - 128) * 256;
    return (int16_t)(p[0] | (unsigned)p[1] << 8);
}

static inline int rs_mix_lerp(const uint8_t *a, const uint8_t *b, bool wide, uint32_t f, unsigned hz)
{
    int u = rs_mix_sample(a, wide);
    if (!f) return u;
    int v = rs_mix_sample(b, wide);
    uint64_t sum = (uint64_t)(u + 32768) * (hz - f) + (uint64_t)(v + 32768) * f;
    return (int)((sum + hz / 2) / hz) - 32768;
}

// Resolve fresh pages for each call. Even when the guest frees a page,
// disables a mapping or supplies a partial range, never reuse a stale
// host pointer. Each frame is 1, 2 or 4 bytes aligned within its page.
static inline void rs_mix_render(RSMix *m, uint64_t active, int32_t *out, unsigned n,
                                 unsigned hz, RSMixPage page, void *context)
{
    if (!hz || !n || !active) return;
    while (active) {
        unsigned k = (unsigned)__builtin_ctzll(active);
        active &= active - 1;
        if (k >= MIX_SLOTS) break;
        RSMixVoice *v = m->voice + k;
        if (v->state != MIX_RUN || !rs_mix_ready(v)) continue;
        const uint8_t *pages[MIX_BUFFER_MAX / MIX_PAGE];
        unsigned count = (v->bytes + MIX_PAGE - 1) / MIX_PAGE, j;
        for (j = 0; j < count; j++) {
            pages[j] = page(context, v->physical + j * MIX_PAGE);
            if (!pages[j]) break;
        }
        if (j != count) continue;
        bool wide = (v->format & MIX_16BIT) != 0, stereo = (v->format & MIX_STEREO) != 0;
        unsigned size = wide ? 2 : 1, stride = stereo ? size * 2 : size;
        // Preserve the exact rational step. Rounding a 1/3-frame step
        // down in fixed point puts GetPosition a frame behind at wrap.
        uint32_t pos = v->position, f = v->fraction;
        if (f && hz != v->output_hz) f = (uint32_t)((uint64_t)f * hz / v->output_hz);
        v->output_hz = hz;
        unsigned whole = v->rate / hz, remainder = v->rate % hz;
        for (unsigned i = 0; i < n; i++) {
            unsigned next = pos + stride;
            if (next == v->bytes) next = 0;
            const uint8_t *a = pages[pos / MIX_PAGE] + pos % MIX_PAGE;
            const uint8_t *b = pages[next / MIX_PAGE] + next % MIX_PAGE;
            int l = rs_mix_lerp(a, b, wide, f, hz);
            int r = stereo ? rs_mix_lerp(a + size, b + size, wide, f, hz) : 0;
            for (unsigned ch = 0; ch < 2; ch++) {
                if (m->mute & (1u << ch)) continue;
                int64_t s = (int64_t)l * v->gain[ch] + (int64_t)r * v->gain[ch + 2];
                int32_t *dst = out + 2 * (size_t)i + ch;
                s = (int64_t)*dst + ((s * m->master[ch] + INT64_C(0x80000000)) >> 32);
                *dst = s < INT32_MIN ? INT32_MIN : s > INT32_MAX ? INT32_MAX : (int32_t)s;
            }
            uint64_t phase = (uint64_t)f + remainder;
            pos += (whole + (phase >= hz)) * stride;
            if (pos >= v->bytes) pos %= v->bytes;
            f = (uint32_t)(phase >= hz ? phase - hz : phase);
        }
        v->position = pos;
        v->fraction = f;
    }
}
#endif
