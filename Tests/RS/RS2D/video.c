/* NP2A-RS fixed-framebuffer miniport for one laboratory adapter.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <ntdef.h>
#include <devioctl.h>
#include <winerror.h>
#include <miniport.h>
#include <video.h>
#include "lab.h"

enum { FB = 0xc0000000u, CTL = 0xefff0000u, CTL_SIZE = 4096 };
typedef struct {
    ULONG *control;
    PVOID screen, registers;
#ifdef RS_XPDM_LAB
    struct { ULONG process; PVOID addr; } shares[16];
#endif
} Adapter;

static const VIDEO_MODE_INFORMATION mode = {
    sizeof(VIDEO_MODE_INFORMATION), 0, XRES, YRES, STRIDE, 1, 32, 60, 271, 203, 8, 8, 8,
    0xff0000, 0x00ff00, 0x0000ff, VIDEO_MODE_LINEAR | VIDEO_MODE_GRAPHICS | VIDEO_MODE_COLOR |
    (VRAM == FB_SIZE ? VIDEO_MODE_NO_OFF_SCREEN : 0), XRES, YRES, 0
};

static VP_STATUS NTAPI find(PVOID extension, PVOID context, PWSTR arg,
                            PVIDEO_PORT_CONFIG_INFO config, PUCHAR again)
{
    Adapter *a = extension;
    *again = FALSE;
    if (!config || config->Length < SIZE_OF_NT4_VIDEO_PORT_CONFIG_INFO)
        return ERROR_INVALID_PARAMETER;
    VIDEO_ACCESS_RANGE r[2] = {0};
    r[0].RangeStart.LowPart = FB;
    r[0].RangeLength = VRAM;
    r[1].RangeStart.LowPart = CTL;
    r[1].RangeLength = CTL_SIZE;
    VP_STATUS result = VideoPortVerifyAccessRanges(a, 2, r);
    if (result != NO_ERROR) return result;
    a->control = VideoPortGetDeviceBase(a, r[1].RangeStart, CTL_SIZE, VIDEO_MEMORY_SPACE_MEMORY);
    if (!a->control) return ERROR_NOT_ENOUGH_MEMORY;
    ULONG id = VideoPortReadRegisterUlong(a->control);
    if (id != 0x3244504e || VideoPortReadRegisterUlong(a->control + 1) != 0x10003 ||
        VideoPortReadRegisterUlong(a->control + 11) != FB ||
        VideoPortReadRegisterUlong(a->control + 12) < VRAM) {
        VideoPortFreeDeviceBase(a, a->control);
        a->control = NULL;
        return ERROR_DEV_NOT_EXIST;
    }
    return NO_ERROR;
}

static BOOLEAN NTAPI init(PVOID extension) { return TRUE; }
static VP_STATUS NTAPI power(PVOID a, ULONG id, PVIDEO_POWER_MANAGEMENT state)
{
    return state && state->PowerState == VideoPowerOn ? NO_ERROR : ERROR_INVALID_FUNCTION;
}
static VP_STATUS NTAPI child(PVOID a, PVIDEO_CHILD_ENUM_INFO info, PVIDEO_CHILD_TYPE type,
                             PUCHAR data, PULONG id, PULONG unused)
{
    return VIDEO_ENUM_NO_MORE_DEVICES;
}

static VP_STATUS mapping(Adapter *a, PVOID *target, ULONG base, ULONG size)
{
    if (*target) return ERROR_BUSY;
    PHYSICAL_ADDRESS phys = {0};
    phys.LowPart = base;
    ULONG space = VIDEO_MEMORY_SPACE_MEMORY;
    PVOID result = NULL;
    ULONG length = size;
    VP_STATUS status = VideoPortMapMemory(a, phys, &length, &space, &result);
    if (status != NO_ERROR) return status;
    if (!result || length < size || space != VIDEO_MEMORY_SPACE_MEMORY) {
        if (result) VideoPortUnmapMemory(a, result, NULL);
        return ERROR_INVALID_PARAMETER;
    }
    *target = result;
    return NO_ERROR;
}

static VP_STATUS release(Adapter *a, PVOID *target, PVIDEO_MEMORY m)
{
    if (!*target || *target != m->RequestedVirtualAddress) return ERROR_INVALID_PARAMETER;
    VP_STATUS status = VideoPortUnmapMemory(a, *target, NULL);
    if (status == NO_ERROR) *target = NULL;
    return status;
}

static VP_STATUS control(Adapter *a, PVIDEO_REQUEST_PACKET p)
{
    ULONG length = p->InputBufferLength;
    PVOID in = p->InputBuffer;
    PVOID out = p->OutputBuffer;
    VP_STATUS status;
    if ((!in && length) || (!out && p->OutputBufferLength)) return ERROR_INVALID_PARAMETER;
    switch (p->IoControlCode) {
#ifdef RS_XPDM_LAB
#include "XPDM/video.inc"
#endif
    case IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES: {
        VIDEO_NUM_MODES *v = out;
        if (p->OutputBufferLength < sizeof(*v)) return ERROR_INSUFFICIENT_BUFFER;
        v->NumModes = 1;
        v->ModeInformationLength = sizeof(mode);
        p->StatusBlock->Information = sizeof(*v);
        return NO_ERROR;
    }
    case IOCTL_VIDEO_QUERY_AVAIL_MODES:
    case IOCTL_VIDEO_QUERY_CURRENT_MODE:
        if (p->OutputBufferLength < sizeof(mode)) return ERROR_INSUFFICIENT_BUFFER;
        VideoPortMoveMemory(out, (PVOID)&mode, sizeof(mode));
        p->StatusBlock->Information = sizeof(mode);
        return NO_ERROR;
    case IOCTL_VIDEO_SET_CURRENT_MODE:
        if (length < sizeof(VIDEO_MODE) ||
            (((PVIDEO_MODE)in)->RequestedMode & ~(VIDEO_MODE_MAP_MEM_LINEAR | VIDEO_MODE_NO_ZERO_MEMORY)))
            return ERROR_INVALID_PARAMETER;
        VideoPortWriteRegisterUlong(a->control+2, XRES);
        VideoPortWriteRegisterUlong(a->control+3, YRES);
        VideoPortWriteRegisterUlong(a->control+4, 32);
        VideoPortWriteRegisterUlong(a->control+5, STRIDE);
        VideoPortWriteRegisterUlong(a->control+6, 1);
        return VideoPortReadRegisterUlong(a->control+10) & 2 ? NO_ERROR : ERROR_DEV_NOT_EXIST;
    case IOCTL_VIDEO_RESET_DEVICE:
        VideoPortWriteRegisterUlong(a->control+6, 2);
        return NO_ERROR;
    case IOCTL_VIDEO_MAP_VIDEO_MEMORY: {
        VIDEO_MEMORY_INFORMATION *v = out;
        if (length < sizeof(VIDEO_MEMORY) || p->OutputBufferLength < sizeof(*v))
            return ERROR_INSUFFICIENT_BUFFER;
        if (((PVIDEO_MEMORY)in)->RequestedVirtualAddress) return ERROR_INVALID_PARAMETER;
        status = mapping(a, &a->screen, FB, VRAM);
        if (status != NO_ERROR) return status;
        v->VideoRamBase = v->FrameBufferBase = a->screen;
        v->VideoRamLength = v->FrameBufferLength = VRAM;
        p->StatusBlock->Information = sizeof(*v);
        return NO_ERROR;
    }
    case IOCTL_VIDEO_QUERY_PUBLIC_ACCESS_RANGES: {
        VIDEO_PUBLIC_ACCESS_RANGES *r = out;
        if (p->OutputBufferLength < sizeof(*r)) return ERROR_INSUFFICIENT_BUFFER;
        status = mapping(a, &a->registers, CTL, CTL_SIZE);
        if (status != NO_ERROR) return status;
        r->VirtualAddress = a->registers;
        r->InIoSpace = r->MappedInIoSpace = 0;
        p->StatusBlock->Information = sizeof(*r);
        return NO_ERROR;
    }
    case IOCTL_VIDEO_UNMAP_VIDEO_MEMORY:
    case IOCTL_VIDEO_FREE_PUBLIC_ACCESS_RANGES:
        if (length < sizeof(VIDEO_MEMORY)) return ERROR_INSUFFICIENT_BUFFER;
        return release(a, p->IoControlCode == IOCTL_VIDEO_UNMAP_VIDEO_MEMORY ?
                          &a->screen : &a->registers, in);
    default: return ERROR_INVALID_FUNCTION;
    }
}

static BOOLEAN NTAPI start(PVOID extension, PVIDEO_REQUEST_PACKET p)
{
    p->StatusBlock->Information = 0;
    p->StatusBlock->Status = control(extension, p);
    return TRUE;
}

ULONG NTAPI DriverEntry(PVOID a, PVOID b)
{
    if (!test_machine()) return ERROR_DEV_NOT_EXIST;
    VIDEO_HW_INITIALIZATION_DATA data = {0};
    data.HwInitDataSize = SIZE_OF_W2K_VIDEO_HW_INITIALIZATION_DATA;
    data.AdapterInterfaceType = Isa;
    data.HwDeviceExtensionSize = sizeof(Adapter);
    data.HwFindAdapter = find;
    data.HwInitialize = init;
    data.HwStartIO = start;
    data.HwGetPowerState = power;
    data.HwSetPowerState = power;
    data.HwGetVideoChildDescriptor = child;
    return VideoPortInitialize(a, b, &data, NULL);
}
