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

#include "board.h"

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
    if (code == RS3D_MODE && in == sizeof(RS3DMode) && !out) return mode(b, data, FALSE);
    if (code == RS3D_LEAVE && !in && !out) {
        leave_display(b);
        return STATUS_SUCCESS;
    }
    if (!b->configured || b->role) return STATUS_INVALID_DEVICE_STATE;
    if (code == RS3D_DRAW && !out && data) return submit(b, data, in, FALSE);
    if (code == RS3D_TEXTURE && in == sizeof(RS3DTexture) && !out) return upload(b, data);
    if (code == RS3D_TEXDRAW && !out && data) return submit_tex(b, data, in, FALSE);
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
