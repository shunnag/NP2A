/* RS3D, an experimental Windows 2000 WDM driver for the NP2A-RS board.
 * A small typed triangle interface, not a display miniport. No firmware,
 * DMA, interrupts, mapped user pages or user-selected register addresses.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <ntddk.h>
#include "rs3d.h"
#define RSV2_INTERFACE rs3dInterface
static int driver_event(unsigned event, unsigned value)
{
    (void)event; (void)value;
    return 1;
}
#include "wdm.h"

enum {
    STATUS_REG = 0, COLOR_PATH = 0x104, FBZ = 0x110, LFB_MODE = 0x114,
    CLIP_X = 0x118, CLIP_Y = 0x11c, FILL = 0x124, SWAP = 0x128, ZA = 0x130,
    COLOR1 = 0x148, CMD_BASE = 0x1e0, CMD_BUMP = 0x1e4, CMD_READ = 0x1e8, CMD_MIN = 0x1ec,
    CMD_MAX = 0x1f0, CMD_DEPTH = 0x1f4, CMD_HOLES = 0x1f8, DIM = 0x20c,
    INIT0 = 0x210, INIT1 = 0x214, INIT2 = 0x218, INIT6 = 0x248, INIT7 = 0x24c,
    MANUAL = 0x700, FIFO = 0x200000, LFB = 0x400000, RING = 0x3c0000,
    OUTPUT = 0x1a000, RESET_BOTH = 6, VIDEO_RESET = 0x100, INTERLEAVE = 1 << 23,
    SYNC_PAIR = 3 << 9, SWAP_PENDING = 7 << 28
};

static void put(Board *b, ULONG reg, ULONG value)
{
    WRITE_REGISTER_ULONG(b->words + reg / 4, value);
}

static ULONG get(Board *b, ULONG reg)
{
    return READ_REGISTER_ULONG(b->words + reg / 4);
}

static void leave_display(Board *b)
{
    if (!b->configured) return;
    // Disconnect snooping before changing the pins on either board.
    if (select_board(b, INIT)) {
        put(b, INIT0, RESET_BOTH);
        put(b, INIT7, 0);
        put(b, INIT1, VIDEO_RESET);
        select_board(b, 0);
    }
    b->configured = FALSE;
    b->cursor = 0;
}

static NTSTATUS mode(Board *b, const RS3DMode *m)
{
    unsigned w = m->width, h = m->height, pair = b->count == 2;
    if (!((w == 640 && h == 480) || (w == 800 && h == 600) ||
          (pair && w == 1024 && h == 768))) return STATUS_INVALID_PARAMETER;
    if (b->configured) return STATUS_INVALID_DEVICE_STATE;
    if (!select_board(b, INIT | (b->role ? SLAVE : 0))) return STATUS_IO_DEVICE_ERROR;
    b->configured = TRUE;
    b->width = w;
    b->height = h;
    // Reserved space is measured in 4 KiB pages, including the padding
    // of the final tile. All three surfaces must fit below the ring.
    unsigned tiles = (w + 63) / 64;
    unsigned pages = tiles * (pair ? (h/2 + 32)/32 : (h + 31)/32);
    put(b, INIT0, RESET_BOTH);
    put(b, INIT7, 0);
    put(b, INIT1, VIDEO_RESET);
    put(b, DIM, (h << 16) | (w-1));
    put(b, INIT2, (pages << 11) | (pair ? SYNC_PAIR : 0));
    put(b, INIT6, b->role ? 0 : MASTER);
    put(b, INIT1, ((tiles & 15) << 4) | ((tiles >> 4) << 24) |
                  (pair ? INTERLEAVE : 0) | (b->role ? 0 : OUTPUT));
    put(b, INIT0, 0); // stay on the desktop until a frame has been submitted
    put(b, LFB_MODE, 0);
    put(b, CLIP_X, w);
    put(b, CLIP_Y, h);
    put(b, COLOR_PATH, 1u << 28);
    put(b, FBZ, 0x4631); // clipped back RGB + unsigned Z, less, update both
    put(b, ZA, 65535);
    put(b, CMD_BASE, (1023u << 16) | (RING >> 12));
    put(b, CMD_READ, RING);
    put(b, CMD_MIN, RING-4);
    put(b, CMD_MAX, RING-4);
    put(b, CMD_DEPTH, 0);
    put(b, CMD_HOLES, 0);
    put(b, INIT7, MANUAL);
    b->cursor = 0;
    if ((get(b, INIT7) & MANUAL) != MANUAL ||
        (b->role && !select_board(b, INIT | SLAVE | SNOOP | PRIMARY))) {
        leave_display(b);
        return STATUS_IO_DEVICE_ERROR;
    }
    return STATUS_SUCCESS;
}

static void emit(Board *b, ULONG value)
{
    put(b, FIFO + b->cursor++ * 4, value);
}

static void reg_packet(Board *b, unsigned reg, ULONG value)
{
    emit(b, (1u << 16) | (reg << 1) | 1);
    emit(b, value);
}

static BOOLEAN idle(Board *b)
{
    return !(get(b, STATUS_REG) & SWAP_PENDING) && !get(b, CMD_DEPTH) && !get(b, CMD_HOLES);
}

static NTSTATUS submit(Board *b, const RS3DScene *s, unsigned bytes)
{
    if (bytes < RS3D_BYTES(0) || s->triangles > RS3D_MAX_TRIANGLES ||
        bytes != RS3D_BYTES(s->triangles)) return STATUS_INVALID_PARAMETER;
    // For nonnegative IEEE binary32, unsigned comparisons give the same
    // order. Reject negative, NaN, infinity and off-screen coordinates.
    // Do not use floating point in the Windows 2000 kernel.
    ULONG xmax = b->width == 640 ? 0x44200000u : b->width == 800 ? 0x44480000u : 0x44800000u;
    ULONG ymax = b->height == 480 ? 0x43f00000u : b->height == 600 ? 0x44160000u : 0x44400000u;
    for (ULONG j = 0; j < s->triangles * 3; ++j) {
        const RS3DVertex *v = s->v+j;
        if (v->x > xmax || v->y > ymax || v->z > 0x477fff00u) return STATUS_INVALID_PARAMETER;
    }
    if (!idle(b)) return STATUS_DEVICE_BUSY;
    if (get(b, CMD_READ) != RING) return STATUS_IO_DEVICE_ERROR;
    // Publish the complete scene together. The card sees only valid
    // packets, and a host may rasterise an opaque batch in parallel.
    b->cursor = 0;
    reg_packet(b, COLOR1, s->background);
    reg_packet(b, FILL, 0);
    for (ULONG j = 0; j < s->triangles; ++j) {
        emit(b, (1u << 28) | (1u << 12) | (1u << 10) | (3u << 6) | 3);
        for (ULONG k = 0; k < 3; ++k) {
            const RS3DVertex *v = s->v + j*3+k;
            emit(b, v->x);
            emit(b, v->y);
            emit(b, v->color);
            emit(b, v->z);
        }
    }
    // Publish the flip with its drawing. The return jump retires at
    // retrace and makes the next frame start at the base again. Only the
    // driver emits control flow (4 + 13*512 + 2 + 1 dwords at most).
    reg_packet(b, SWAP, 1);
    emit(b, (RING << 4) | 0x18);
    put(b, CMD_BUMP, b->cursor);
    ULONG read = get(b, CMD_READ);
    if (read != RING && read != RING + 4*(b->cursor-1)) return STATUS_IO_DEVICE_ERROR;
    return STATUS_SUCCESS;
}

static NTSTATUS command(Board *b, PIRP irp, PIO_STACK_LOCATION sp)
{
    if (!b->live) return STATUS_DEVICE_NOT_READY;
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    ULONG in = sp->Parameters.DeviceIoControl.InputBufferLength;
    ULONG out = sp->Parameters.DeviceIoControl.OutputBufferLength;
    void *data = irp->AssociatedIrp.SystemBuffer;
    if ((in || out) && !data) return STATUS_INVALID_PARAMETER;
    if (code == RS3D_INFO && !in && out == sizeof(RS3DInfo)) {
        *(RS3DInfo *)data = (RS3DInfo){b->role, b->count};
        irp->IoStatus.Information = out;
        return STATUS_SUCCESS;
    }
    if (code == RS3D_MODE && in == sizeof(RS3DMode) && !out) return mode(b, data);
    if (code == RS3D_LEAVE && !in && !out) {
        leave_display(b);
        return STATUS_SUCCESS;
    }
    if (!b->configured || b->role) return STATUS_INVALID_DEVICE_STATE;
    if (code == RS3D_DRAW && !out && data) return submit(b, data, in);
    ULONG result;
    if (code == RS3D_READY && !in && out == sizeof result) {
        result = idle(b);
        if (result && b->cursor && !(get(b, INIT0) & 1)) {
            // Video switching is an init write, not part of the drawing FIFO.
            put(b, INIT0, 1);
            if (!(get(b, INIT0) & 1)) return STATUS_IO_DEVICE_ERROR;
        }
    } else if (code == RS3D_PIXEL && in == sizeof(RS3DPoint) && out == sizeof result) {
        RS3DPoint p = *(RS3DPoint *)data;
        if (p.x >= b->width || p.y >= b->height) return STATUS_INVALID_PARAMETER;
        if (!idle(b)) return STATUS_DEVICE_BUSY;
        ULONG pair = get(b, LFB + p.y*2048 + (p.x & ~1u)*2);
        result = (pair >> (16*(p.x & 1))) & 0xffff;
    } else return STATUS_INVALID_DEVICE_REQUEST;
    *(ULONG *)data = result;
    irp->IoStatus.Information = out;
    return STATUS_SUCCESS;
}
