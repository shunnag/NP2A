// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Retain one whole render pass. The GPU uses only immutable host snapshots
// and scratch. No callback thread reads guest memory or updates the device.
#pragma once

static struct {
    ND2Fence fence;
    CopyRequest copies[2];
    unsigned count;
} rs8_frame;

static void rs8_commit_frame(bool ok)
{
    RS8Queue *a = &rs8_queue;
    if (a->mesh_bytes) rs8_mesh_result(a, ok);
    else rs8_triangle_result(a, ok, NULL, NULL); // integrated device has no PCI counters
    *a = (RS8Queue){0};
}

static bool rs8_submit_end(ND2 *d)
{
    RS8Queue *a = &rs8_queue;
    if (!d->gpu || d->gpu_finish != rs8_flush || !nd2_paged(d->state.active) ||
        !rs8_pending() || a->chip || a->aa || rs8_owner ||
        (!a->mesh_bytes && !rs8_metal_triangles(&a->region))) return false;

    a->region.features |= RS8_RENDER;
    rs8_plane(a, false);
    if (!rs8_metal_submit(a->mesh_bytes ? rs8_mesh_draws : NULL, a->materials, &a->region)) {
        rs8_commit_frame(false);
        return true;
    }
    rs8_frame.fence = (ND2Fence){.busy = rs8_metal_busy};
    rs8_frame.count = 0;
    rs8_owner = d;
    d->fence = &rs8_frame.fence;
    return true;
}

// Both requests have already passed the normal bounds, format, visibility
// and pitch checks. Snapshot packets by value. Respect ordering for every
// other command, including an extra copy or a different-sized surface.
static bool rs8_defer_copy(ND2 *d, CopyRequest q, bool image)
{
    ND2Fence *f = d->fence;
    if (d == rs8_owner && !f->flipped &&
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
    rs8_commit_frame(rs8_metal_complete());
    uint64_t ready = d->display_event ? rs_boost_time() : 0;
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
