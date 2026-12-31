// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Host-side observations only. Never alter the guest clock or report the
// scanout refresh rate as 3D frame rate. Used on the serial emulation queue.
#pragma once
#include "../boost.h"
#include "../file_timing.h"
#include "../runtime.h"
#include <inttypes.h>
#include <time.h>

typedef struct {
    uint64_t frame, last_draw, last_end, submit, copy, flush;
    uint64_t calls, left, outside;
    uint64_t thread, thread_start, trace;
    RSFileTimes files;
    uint64_t entered, prior_frame, guest, between;
    bool in_call;
    RS8MetalTiming metal;
    uint32_t source;
    bool pending;
} RS8Timing;
static RS8Timing rs8_time;

// Sample only within a single core invocation. Its owner is stable
// until the matching leave, even if a later call uses a new thread.
static uint64_t rs8_thread_now(void)
{
#if defined(__APPLE__)
    return clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
#else
    struct timespec ts;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts)) return 0;
    return (uint64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
#endif
}

static uint64_t rs8_thread_total(const RS8Timing *t)
{
    if (!t->in_call || !t->thread_start) return t->thread;
    uint64_t current = rs8_thread_now();
    return current >= t->thread_start ? t->thread + current - t->thread_start : t->thread;
}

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
        t->thread = rs8_thread_total(t);
        t->in_call = false;
        t->left = rs_boost_time();
        return;
    }
    if (event == ND2_CORE_ENTER) {
        if (t->left) t->outside += rs_boost_time() - t->left;
        t->left = 0;
        t->entered = np2a_emulated_time_ns();
        t->prior_frame = t->frame;
        t->thread_start = rs8_thread_now();
        t->in_call = true;
        rs_file_times = &t->files;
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
            " pixel_shaders=%" PRIu64 " two_phase=%" PRIu64 " shader_depth=%" PRIu64 " six_samplers=%" PRIu64
            " vs20_draws=%" PRIu64 " ps20_draws=%" PRIu64
            " commands=%" PRIu64 " measured=%" PRIu64 " encoding_ns=%" PRIu64
            " waiting_ns=%" PRIu64 " gpu_ns=%" PRIu64
            " core_frames=%" PRIu64 " outside_ns=%" PRIu64
            " guest_ns=%" PRIu64 " between_guest_ns=%" PRIu64 " thread_ns=%" PRIu64
            " seek_ns=%" PRIu64 " read_ns=%" PRIu64 " write_ns=%" PRIu64 " trace_ns=%" PRIu64
            " pending_maps=%" PRIu64 " first_pending_ns=%" PRIu64 " first_map_ns=%" PRIu64 "\n",
            ++t->frame, now, w, h, d->state.active == ND2_RGB565 ? 16u : 32u,
            event == ND2_DISPLAY_FLIP ? 1u : 0u, s->ends, s->draws, s->batches, s->metal,
            s->direct, s->refused, s->replays, t->submit, t->copy, t->flush, rs_runtime.scalar,
            rs_runtime.runs, rs_runtime.assists, rs_runtime.decoded, rs_runtime.links,
            s->indexed, s->object_draws, s->points,
            s->pixel_shaders, s->two_phase, s->shader_depth, s->six_samplers, s->vs20_draws, s->ps20_draws,
            t->metal.commands, t->metal.measured,
            t->metal.encoding, t->metal.waiting, t->metal.gpu, t->calls, outside, t->guest, t->between,
            rs8_thread_total(t), t->files.seek, t->files.read, t->files.write, t->trace,
            t->metal.pending_maps, t->metal.first_pending, t->metal.first_map);
    // Synchronous timing output belongs to the interval starting here.
    t->trace += rs_boost_time() - now;
    if (event == ND2_DISPLAY_FLIP) {
        d->render_id = t->frame;
        d->render_ends = s->ends;
    }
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
