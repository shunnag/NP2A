/* Test-only WDM owner for the non-display PCI adapter. The existing
 * RS3D INF still matches only the virtual NP2A-RS subsystem.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <ntddk.h>
#include "../lab.h"
#define RSV2_INTERFACE xpdmInterface
static int driver_event(unsigned event, unsigned value)
{
    (void)value;
    return event != 0 || test_machine();
}
#include "wdm.h"
#include "board.h"

// D3DCMPFUNC 1..8 maps to fbzMode's LT/EQ/GT bits 0..7. The
// virtual pair shares the same command FIFO. Always drain the state
// change before issuing the full clear, also on the CPU-only path.
static NTSTATUS select_depth(Board *b, const Window3D *job)
{
    ULONG fbz = 0x4611u | ((job->zFunc - 1u) << 5);
    if (get(b, FBZ) == fbz && get(b, ZA) == job->clearZ) return STATUS_SUCCESS;
    if (!idle(b) || get(b, CMD_READ) != RING) return STATUS_DEVICE_BUSY;
    b->cursor = 0;
    reg_packet(b, FBZ, fbz);
    reg_packet(b, ZA, job->clearZ);
    return apply_registers(b);
}
// The private texture+diffuse format carries all seven dwords for
// packet 3. Only the driver supplies format bits and FIFO control flow.
static NTSTATUS submit_lit(Board *b, const LitScene *s)
{
    if (!b->uploaded) return STATUS_INVALID_DEVICE_STATE;
    for (ULONG i = 0; i < 3 * s->triangles; ++i) {
        const LitVertex *v = s->v + i;
        if (!position_ok(b, v->x, v->y, v->z) || !texcoord_ok(v->rw, v->s, v->t))
            return STATUS_INVALID_PARAMETER;
    }
    NTSTATUS status = begin_frame(b, s->background, TEXTURE_RGB | (1u << 10) | (1u << 13));
    if (!NT_SUCCESS(status)) return status;
    _Static_assert(sizeof(LitVertex) == 7 * sizeof(ULONG), "packed RGB + ST vertex");
    ULONG format = (1u << 28) | (1u << 15) | (1u << 14) | (1u << 12) | (1u << 10);
    triangle_list(b, s->v, s->triangles, format, 21);
    return publish(b, FALSE);
}

static NTSTATUS command(Board *b, PIRP irp, PIO_STACK_LOCATION sp)
{
    if (!b->live || irp->RequestorMode != KernelMode) return STATUS_DEVICE_NOT_READY;
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    ULONG in = sp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG out = sp->Parameters.DeviceIoControl.OutputBufferLength;
    void *data = irp->AssociatedIrp.SystemBuffer;
    if (!data) return STATUS_INVALID_PARAMETER;
    if (code == RS3D_INFO && !in && out == sizeof(RS3DInfo)) {
        *(RS3DInfo *)data = (RS3DInfo){b->role, b->count};
        irp->IoStatus.Information = out;
        return STATUS_SUCCESS;
    }
    if (code == RS3D_MODE && in == sizeof(RS3DMode) && !out) return mode(b, data, TRUE);
    if (!b->configured || b->role) return STATUS_INVALID_DEVICE_STATE;
    if (code == RS3D_TEXTURE && in == sizeof(RS3DTexture) && !out) return upload(b, data);
    if ((code == DRAW_BACK || code == DRAW_TEX) && in >= WINDOW_BYTES(0) && !out) {
        const Window3D *job = data;
        ULONG n = job->scene.triangles;
        if (!job->width || job->width > b->width || !job->height || job->height > b->height ||
            !valid_depth(job) || n > RS3D_MAX_TRIANGLES || job->modulate > 1 ||
            (job->modulate && code != DRAW_TEX) ||
            in != (job->modulate      ? LIT_BYTES(n)
                   : code == DRAW_TEX ? MAPPED_BYTES(n)
                                      : WINDOW_BYTES(n)))
            return STATUS_INVALID_PARAMETER;
        NTSTATUS status = select_depth(b, job);
        if (!NT_SUCCESS(status)) return status;
        if (job->modulate)
            status = submit_lit(b, &job->lit);
        else if (code == DRAW_TEX)
            status = submit_tex(b, &job->mapped, in - WINDOW_HEADER, TRUE);
        else
            status = submit(b, &job->scene, in - WINDOW_HEADER, TRUE);
        if (!NT_SUCCESS(status)) return status;
        if (!idle(b)) return STATUS_DEVICE_BUSY;
        if (get(b, LFB_MODE) != 64) return STATUS_DEVICE_CONFIGURATION_ERROR;
        return STATUS_SUCCESS;
    }
    if ((code == READ_BACK || code == READ_DEPTH) && in == sizeof(RS3DMode)) {
        const RS3DMode *m = data;
        ULONG w = m->width, h = m->height;
        if (!w || w > b->width || !h || h > b->height || out != 2 * w * h || !idle(b) ||
            get(b, LFB_MODE) != 64)
            return STATUS_INVALID_PARAMETER;
        if (code == READ_DEPTH) {
            // The LFB selector is a draw register. Change it through
            // a drained FIFO and leave the snooping board in step.
            if (get(b, CMD_READ) != RING) return STATUS_DEVICE_BUSY;
            b->cursor = 0;
            reg_packet(b, LFB_MODE, 128);
            emit(b, (RING << 4) | 0x18);
            put(b, CMD_BUMP, b->cursor);
            if (!idle(b) || get(b, CMD_READ) != RING || get(b, LFB_MODE) != 128)
                return STATUS_IO_DEVICE_ERROR;
        }
        USHORT *dst = data;
        for (ULONG y = 0; y < h; y++)
            for (ULONG x = 0; x < w; x += 2) {
                ULONG v = get(b, LFB + y * 2048 + x * 2);
                *dst++ = (USHORT)v;
                if (x + 1 < w) *dst++ = (USHORT)(v >> 16);
            }
        if (code == READ_DEPTH) {
            // The same context can draw another frame after a PCI read.
            b->cursor = 0;
            reg_packet(b, LFB_MODE, 64);
            if (!NT_SUCCESS(apply_registers(b)) || get(b, LFB_MODE) != 64) return STATUS_IO_DEVICE_ERROR;
        }
        irp->IoStatus.Information = out;
        return STATUS_SUCCESS;
    }

    return STATUS_INVALID_DEVICE_REQUEST;
}
