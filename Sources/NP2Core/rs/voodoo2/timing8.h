// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Host-side observations only. Never alter the guest clock or report the
// scanout refresh rate as 3D frame rate. Used on the serial emulation queue.
#pragma once
#include "../boost.h"
#include "../runtime.h"
#include <inttypes.h>

typedef struct {
    uint64_t frame, last_draw, last_end, submit, copy, flush;
    uint64_t calls, left, outside;
    uint64_t entered, prior_frame, guest, between;
    bool in_call;
    RS8MetalTiming metal;
    uint32_t source;
    bool pending;
} RS8Timing;
static RS8Timing rs8_time;

static void rs8_display_event(ND2 *d, unsigned event, uint32_t source)
{
    RS8Timing *t = &rs8_time;
    const RS8Stats *s = &rs8_stats;
    d->render_id = 0;
    // Only the host can send these markers. Attribute the gap between
    // core calls (publishing, pacing, scripted input, pauses, etc.) to
    // the next presentation. Never subtract it from the frame time.
    if (event == ND2_CORE_LEAVE) {
        // The board clock advances at frame end. Charge only complete
        // calls. Neither call containing an endpoint belongs to the
        // time strictly between two observed presentations.
        uint64_t end = np2a_emulated_time_ns();
        if (t->in_call && end >= t->entered) {
            uint64_t duration = end - t->entered;
            t->guest += duration;
            if (t->frame == t->prior_frame) t->between += duration;
        }
        t->in_call = false;
        t->left = rs_boost_time();
        return;
    }
    if (event == ND2_CORE_ENTER) {
        if (t->left) t->outside += rs_boost_time() - t->left;
        t->left = 0;
        t->entered = np2a_emulated_time_ns();
        t->prior_frame = t->frame;
        t->in_call = true;
        ++t->calls;
        return;
    }
    if (event == ND2_DISPLAY_MODE) {
        if (t->frame)
            fprintf(stderr, "RS-GPU mode_after=%" PRIu64 " refused=%" PRIu64 "\n",
                    t->frame, s->refused);
        t->last_draw = s->draws;
        t->last_end = s->ends;
        t->pending = false;
        return;
    }
    if (event == ND2_DISPLAY_RENDER) {
        // Multiple scenes can target one backbuffer. A second readback
        // or page flip alone cannot produce another rendered frame.
        t->pending = s->ends != t->last_end && s->draws != t->last_draw;
        t->source = source;
        t->last_end = s->ends;
        t->last_draw = s->draws;
        return;
    }
    if (!t->pending || t->source != source) return;
    t->pending = false;
    unsigned w, h;
    if (!nd2_geometry(d, &w, &h)) return;
    uint64_t now = rs_boost_time();
    uint64_t outside = t->outside + (t->left ? now - t->left : 0);
    fprintf(stderr, "RS-GPU frame=%" PRIu64 " ns=%" PRIu64 " width=%u height=%u bpp=%u flip=%u"
            " ends=%" PRIu64 " draws=%" PRIu64 " batches=%" PRIu64 " metal=%" PRIu64
            " direct=%" PRIu64 " refused=%" PRIu64 " replays=%" PRIu64
            " submit_ns=%" PRIu64 " copy_ns=%" PRIu64 " flush_ns=%" PRIu64 " scalar=%" PRIu64 " runs=%" PRIu64
            " assists=%" PRIu64 " decoded=%" PRIu64 " links=%" PRIu64
            " indexed=%" PRIu64 " object_draws=%" PRIu64 " points=%" PRIu64
            " commands=%" PRIu64 " measured=%" PRIu64 " encoding_ns=%" PRIu64
            " waiting_ns=%" PRIu64 " gpu_ns=%" PRIu64
            " core_frames=%" PRIu64 " outside_ns=%" PRIu64
            " guest_ns=%" PRIu64 " between_guest_ns=%" PRIu64 "\n",
            ++t->frame, now, w, h, d->state.active == ND2_RGB565 ? 16u : 32u,
            event == ND2_DISPLAY_FLIP ? 1u : 0u, s->ends, s->draws, s->batches, s->metal,
            s->direct, s->refused, s->replays, t->submit, t->copy, t->flush, rs_runtime.scalar,
            rs_runtime.runs, rs_runtime.assists, rs_runtime.decoded, rs_runtime.links,
            s->indexed, s->object_draws, s->points, t->metal.commands, t->metal.measured,
            t->metal.encoding, t->metal.waiting, t->metal.gpu, t->calls, outside, t->guest, t->between);
    if (event == ND2_DISPLAY_FLIP) d->render_id = t->frame;
}

static void rs8_begin_timing(ND2 *d)
{
    rs8_time = (RS8Timing){0};
    const char *timing = getenv("NP2A_RS_GPU_TIMING");
    bool enabled = timing && !strcmp(timing, "1");
    rs8_metal_measure(enabled ? &rs8_time.metal : NULL);
    if (enabled) d->display_event = rs8_display_event;
    else if (d->display_event == rs8_display_event) d->display_event = NULL;
}
