// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Keep a single publication in flight. The decoder updates registers
// synchronously. Metal fills the hidden back and depth pages in scratch
// storage while the guest runs. Finish before any observable dependency.
#ifndef RS_V2_BUMP_H
#define RS_V2_BUMP_H

static V2Work *v2_work;
static bool v2_unavailable;
static unsigned v2_submitted;

static bool v2_complete_frame(const V2Card *c, unsigned cards, unsigned words)
{
    V2Surface s;
    const uint32_t mode = 1 | V2_RGB | V2_BACK | V2_TEST_Z | V2_WRITE_Z;
    const uint32_t variable = V2_LT | V2_EQ | V2_GT | V2_STIPPLE_ENABLE | V2_STIPPLE_PATTERN;
    uint32_t fbz = c->reg[V2_FBZ/4];
    if ((fbz & V2_STIPPLE_ENABLE) && !(fbz & V2_STIPPLE_PATTERN)) return false;
    const uint32_t fifo = V2_EN | V2_OFFSCREEN | V2_MANUAL;
    uint32_t path = c->reg[V2_COLOR_PATH/4];
    if (path != V2_CLAMP && path != (V2_CLAMP | V2_TEX_COLOR) &&
        path != (V2_CLAMP | V2_MUL_RGB) && path != (V2_CLAMP | V2_MUL_TEX)) return false;
    return (c->reg[V2_INIT7/4] & fifo) == fifo && c->fifo.stored == words &&
           !c->pending && !c->reg[V2_CMD_DEPTH/4] && v2_surface(c, &s) &&
           s.step == cards && s.height <= 768 && s.width * s.height >= 640*480 &&
           s.words <= V2_WORDS / 3 && c->fifo.base >= 6 * s.words && (fbz & ~variable) == mode &&
           c->reg[V2_CLIP_X/4] == s.width && c->reg[V2_CLIP_Y/4] == s.height &&
           !c->reg[V2_ALPHA/4] && !c->reg[V2_FOG/4];
}

// Build both specialized pipelines when an enabled board is reset. The
// first frame then has no synchronous shader compilation on the audio clock.
static void v2_prepare(void)
{
    const char *flag = getenv("NP2A_RS_VOODOO2_METAL");
    v2_unavailable = (flag && !strcmp(flag, "0")) || !rs_v2_metal_available();
}

static bool v2_batch(unsigned hit, unsigned words)
{
    unsigned cards = hit == 3 ? 2 : 1;
    if (v2_submitted || v2_unavailable || (hit != 1 && hit != 3) || words < 512 ||
        (cards == 2 && (rs_v2_count != 2 || !v2_linked(v2_chip, v2_chip+1)))) return false;
    for (unsigned i = 0; i < cards; ++i)
        if (!v2_complete_frame(v2_chip+i, cards, words)) return false;
    if (!v2_work && !(v2_work = malloc(sizeof *v2_work))) {
        v2_unavailable = true;
        return false;
    }
    V2Work *w = v2_work;
    // The decoder may only change setup, counters, FIFO metadata and
    // registers while collecting. v2_issue rejects all memory writes.
    for (unsigned i = 0; i < cards; ++i)
        memcpy(w->saved[i], v2_chip+i, sizeof w->saved[i]);
    v2_collect = w;
    w->expected = 0;
    for (unsigned i = 0; i < cards; ++i) {
        w->cleared = false;
        w->count = 0;
        if (!v2_fifo_control(v2_chip+i, V2_CMD_BUMP, words) ||
            (v2_chip[i].fifo.stored && !v2_chip[i].pending) ||
            v2_chip[i].pending != v2_chip->pending ||
            !w->cleared || w->count < 32 || (i && w->count != w->expected)) goto retry;
        w->expected = w->count;
    }
    v2_collect = NULL;
    if (!rs_v2_metal_submit(&w->surface, w->tris, w->count, w->texels, w->colors)) goto retry;
    v2_submitted = words;
    return true;
retry:
    v2_collect = NULL;
    for (unsigned i = 0; i < cards; ++i)
        memcpy(v2_chip+i, w->saved[i], sizeof w->saved[i]);
    return false;
}

static void v2_finish(void)
{
#ifdef RS8_METAL
    rs8_flush();
#endif
    if (!v2_submitted) return;
    V2Work *w = v2_work;
    unsigned words = v2_submitted, cards = w->surface.step;
    v2_submitted = 0;
    RSv2Result result;
    if (!rs_v2_metal_finish(cards, w->count, &result)) {
        // No CPU writes, retrace, remap or save may pass this fence.
        // The original FIFO words and the framebuffer are still intact.
        v2_unavailable = true;
        for (unsigned i = 0; i < cards; ++i) {
            memcpy(v2_chip+i, w->saved[i], sizeof w->saved[i]);
            (void)v2_fifo_control(v2_chip+i, V2_CMD_BUMP, words);
        }
        return;
    }
    for (unsigned i = 0; i < cards; ++i) {
        V2Card *c = v2_chip+i;
        V2Surface s;
        (void)v2_surface(c, &s);
        unsigned rows = (s.height + cards-1-i) / cards;
        unsigned start = i * ((s.height+1)/2) * s.stride;
        unsigned back = c->front ^ 1;
        uint16_t *rgb = c->frame + back*s.words, *z = c->frame + 2*s.words;
        // Never overwrite tile padding, even when the active rows in
        // both planes happen to be contiguous in the Metal buffers.
        unsigned span = s.width == s.stride ? s.width * rows : s.width;
        for (unsigned off = 0; off < rows*s.stride; off += span == s.width ? s.stride : span) {
            memcpy(rgb + off, result.color + start + off, span * 2);
            memcpy(z + off, result.depth + start + off, span * 2);
        }
        unsigned in = result.drawn[i] + result.rejected[i] + result.masked[i];
        v2_count_pixels(c, in, result.rejected[i], rows * s.width + result.drawn[i]);
        // The fixed-mode batch cannot modify fbzMode or stipple. When
        // masking is off, rotate once for every covered triangle sample.
        if (!(c->reg[V2_FBZ/4] & V2_STIPPLE_PATTERN))
            c->reg[V2_STIPPLE/4] = v2_stipple_advance(c->reg[V2_STIPPLE/4], in);
        c->fragments += (uint64_t)rows * s.width + result.drawn[i];
        c->rejected += result.rejected[i];
        c->generation[back] += 1 + result.written[i];
    }
}
#endif
