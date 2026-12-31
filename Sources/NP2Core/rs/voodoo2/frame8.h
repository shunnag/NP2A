// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Retain one whole render pass. The GPU uses only immutable host snapshots
// and scratch. No callback thread reads guest memory or updates the device.
#pragma once

static struct {
    ND2Fence fence;
    CopyRequest copies[2];
    unsigned count;
    RS8Passes passes;
    XpdmSamples samples;
    unsigned high;
    bool submit_failed;
} rs8_frame;

static void rs8_commit_pass(bool ok)
{
    RS8Queue *a = &rs8_queue;
    if (a->mesh_bytes) rs8_mesh_result(a, ok);
    else rs8_triangle_result(a, ok, NULL, NULL); // integrated device has no PCI counters
}

static void rs8_commit_frame(bool ok)
{
    RS8Queue *a = &rs8_queue;
    rs8_commit_pass(ok);
    // A read, save, or blocking status check can cut polling short.
    // Finish exactly the remaining samples, using normal replay on error.
    while (rs8_frame.passes.mask) {
        rs8_select_pass(a, &rs8_frame.passes);
        rs8_pass(a, NULL);
    }
    *a = (RS8Queue){0};
}

static bool rs8_submit_pass(RS8Queue *a)
{
    a->region.features |= RS8_RENDER;
    rs8_plane(a, false);
    return rs8_metal_submit(a->mesh_bytes ? rs8_mesh_draws : NULL, a->materials, &a->region);
}

// Sample passes share one immutable texture set and one projection
// arena. Only the bus owner can advance to the next pass, after Metal
// has released the previous one. Retain the last pass for the fence.
static bool rs8_samples_busy(void)
{
    if (rs8_metal_busy()) return true;
    if (!rs8_frame.passes.mask || rs8_frame.submit_failed) return false;
    uint64_t start = rs8_owner->display_event ? rs_boost_time() : 0;
    rs8_commit_pass(rs8_metal_complete());
    rs8_select_pass(&rs8_queue, &rs8_frame.passes);
    rs8_frame.submit_failed = !rs8_submit_pass(&rs8_queue);
    if (rs8_owner->display_event) rs8_time.submit += rs_boost_time() - start;
    // If submission failed, the fence observes a failed completion
    // and replays this sample before processing any remaining ones.
    return !rs8_frame.submit_failed;
}

static bool rs8_submit_end(ND2 *d)
{
    RS8Queue *a = &rs8_queue;
    // Resolve the Glide samples before reading a lockable page.
    if (a->aa & RS8_GLIDE_SS) return false;
    if (!d->gpu || d->gpu_finish != rs8_flush || !nd2_paged(d->state.active) ||
        !rs8_pending() || a->chip || rs8_owner ||
        a->width > 1024 || a->height > RS8_ROWS ||
        (!a->mesh_bytes && !rs8_metal_triangles(&a->region))) return false;

    rs8_frame.passes.mask = 0;
    if (a->aa) {
        rs8_frame.passes = rs8_passes(a);
        if (!rs8_frame.passes.mask || rs8_sample_count(a->aa) != d->gpu_samples ||
            d->gpu_samples > d->gpu_capacity) return false;
        rs8_select_pass(a, &rs8_frame.passes);
    }
    if (!rs8_submit_pass(a)) {
        rs8_commit_frame(false);
        return true;
    }
    rs8_frame.fence = (ND2Fence){.busy = a->aa ? rs8_samples_busy : rs8_metal_busy};
    rs8_frame.count = rs8_frame.high = 0;
    rs8_frame.submit_failed = false;
    rs8_owner = d;
    d->fence = &rs8_frame.fence;
    return true;
}

static bool rs8_may_defer_samples(const ND2 *d, uint32_t op)
{
    return op == XPDM_STORE && d == rs8_owner && rs8_queue.aa && d->fence &&
           !d->fence->image && !rs8_frame.count;
}

static void rs8_defer_samples(ND2 *d, XpdmSamples m, unsigned high)
{
    rs8_frame.samples = m;
    rs8_frame.high = high;
    d->fence->image = true;
    d->fence->base = m.target.base;
    // Count only the samples still queued behind the submitted one.
    // A masked draw can have a single pass even with four allocated.
    d->fence->extra_passes = (uint8_t)__builtin_popcount(rs8_frame.passes.mask);
}

// Both requests have already passed the normal bounds, format, visibility
// and pitch checks. Snapshot packets by value. Respect ordering for every
// other command, including an extra copy or a different-sized surface.
static bool rs8_defer_copy(ND2 *d, CopyRequest q, bool image)
{
    ND2Fence *f = d->fence;
    if (d == rs8_owner && !rs8_queue.aa && !f->flipped &&
        ((!rs8_frame.count && image) || (rs8_frame.count == 1 && q.code == XPDM_Z))) {
        if (image) {
            f->image = true;
            f->base = q.base;
        }
        rs8_frame.copies[rs8_frame.count++] = q;
        return true;
    }
    nd2_sync(d);
    return false;
}

// The next consumer fences before accessing the planes, the arenas or any
// pending destination. Even an already completed command may need replay.
// Report a frame only when both the actual pixels and a flip are available.
static void rs8_finish_frame(void)
{
    ND2 *d = rs8_owner;
    ND2Fence f = *d->fence;
    uint64_t start = d->display_event ? rs_boost_time() : 0;
    rs8_commit_frame(!rs8_frame.submit_failed && rs8_metal_complete());
    uint64_t ready = d->display_event ? rs_boost_time() : 0;
    if (rs8_frame.high) rs8_transfer_samples(d, rs8_frame.samples, rs8_frame.high);
    for (unsigned i = 0; i < rs8_frame.count; ++i) {
        CopyRequest q = rs8_frame.copies[i];
        rs8_write_image(d, q);
        unsigned end = q.base + q.pitch * q.height;
        if (d->written < end) d->written = end;
        d->texture_epoch = 0;
    }
    d->fence = NULL;
    rs8_owner = NULL;
    if (f.flipped) {
        d->composited = false;
        d->dirty = true;
    }
    if (d->display_event) {
        rs8_time.submit += ready - start;
        rs8_time.copy += rs_boost_time() - ready;
        if (f.image) d->display_event(d, ND2_DISPLAY_RENDER, f.base);
        if (f.flipped) d->display_event(d, ND2_DISPLAY_FLIP, f.base);
    }
    if (f.flipped) nd2_present_flip(d);
}
