/* NP2A-RS linear framebuffer miniport for Windows 2000.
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
    ULONG screenRefs, regRefs, current, available;
#ifdef RS_XPDM_DDI9
    ULONG videoBytes;
#endif
#ifdef RS_XPDM_LAB
    struct { ULONG process; PVOID addr; } shares[16];
#ifndef RS_XPDM_GPU
    Pair cards;
#endif
#endif
} Adapter;

#ifdef RS_XPDM_DDI9
#define adapter_bytes(a) ((a)->videoBytes)
#else
#define adapter_bytes(a) VRAM
#endif

// Keep index zero and the off-screen heap stable across mode changes.
#define LINEAR_FLAGS (VIDEO_MODE_LINEAR | VIDEO_MODE_GRAPHICS | VIDEO_MODE_COLOR)
static const VIDEO_MODE_INFORMATION modes[] = {
    {sizeof(VIDEO_MODE_INFORMATION), 0, XRES, YRES, STRIDE, 1, 32, 60, 271, 203, 8, 8, 8,
     0xff0000, 0x00ff00, 0x0000ff, LINEAR_FLAGS | (VRAM == FB_SIZE ? VIDEO_MODE_NO_OFF_SCREEN : 0),
     XRES, YRES, 0},
#ifdef RS_XPDM_LAB
#define RGB565_MODE(i,w,h) {sizeof(VIDEO_MODE_INFORMATION), i, w, h, 2*(w), 1, 16, 60, 271, 203, 5, 6, 5, \
                            0xf800, 0x07e0, 0x001f, LINEAR_FLAGS, w, h, 0}
    RGB565_MODE(1,640,480), RGB565_MODE(2,800,600), RGB565_MODE(3,1024,768),
#define XRGB_MODE(i,w,h) {sizeof(VIDEO_MODE_INFORMATION), i, w, h, 4*(w), 1, 32, 60, 271, 203, 8, 8, 8, \
                           0xff0000, 0x00ff00, 0x0000ff, LINEAR_FLAGS, w, h, 0}
    XRGB_MODE(4,640,480), XRGB_MODE(5,800,600),
#ifdef RS_XPDM_GPU
#define GAME_MODE(i,id,w,h,ht,vt) RGB565_MODE(6 + 2*(i),w,h), XRGB_MODE(7 + 2*(i),w,h),
    ND2_EXTRA_MODES(GAME_MODE)
#undef GAME_MODE
#endif
#undef XRGB_MODE
#undef RGB565_MODE
#endif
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
    // NT 5.0 reads these per-adapter values through the video port.
    // Size is in bytes (Win32_VideoController.AdapterRAM). Report the
    // memory visible to DirectDraw, never the sum of attached PCI cards.
    ULONG memory = VRAM;
#ifdef RS_XPDM_DDI9
    // The larger aperture is optional. Reclaim both resources together.
    // A failed extension must leave the ordinary adapter usable.
    if (VideoPortReadRegisterUlong(a->control + 12) >= ND2_TEXTURE_END &&
        nd2_features6(VideoPortReadRegisterUlong(a->control + ND2_GPU_FEATURES6 / 4), ND2_TEXTURE_HEAP)) {
        r[0].RangeLength = ND2_TEXTURE_END;
        if (VideoPortVerifyAccessRanges(a, 2, r) == NO_ERROR) memory = ND2_TEXTURE_END;
        else {
            r[0].RangeLength = VRAM;
            result = VideoPortVerifyAccessRanges(a, 2, r);
            if (result != NO_ERROR) {
                VideoPortFreeDeviceBase(a, a->control);
                a->control = NULL;
                return result;
            }
        }
    }
    a->videoBytes = memory;
#endif
    VideoPortSetRegistryParameters(a, L"HardwareInformation.MemorySize", &memory, sizeof(memory));
#define IDENTIFY(field, name) VideoPortSetRegistryParameters(a, L"HardwareInformation." field, name, sizeof(name))
    IDENTIFY(L"DacType", L"Digital");
#ifdef RS_XPDM_GPU
    IDENTIFY(L"ChipType", L"RS-GPU");
    IDENTIFY(L"AdapterString", L"NP2A-RS RS-GPU");
#else
    IDENTIFY(L"ChipType", L"NPDISP");
    IDENTIFY(L"AdapterString", L"NP2A-RS NPDISP");
#endif
    IDENTIFY(L"BiosString", L"No video BIOS");
#undef IDENTIFY
    a->available = 1;
#ifdef RS_XPDM_LAB
    if (VideoPortReadRegisterUlong(a->control+18) == 0x565)
        a->available = VideoPortReadRegisterUlong(a->control+19) == 0x888 ? 6 : 4;
#ifdef RS_XPDM_GPU
    if (a->available == 6 &&
        nd2_features2(VideoPortReadRegisterUlong(a->control + ND2_GPU_FEATURES2 / 4), ND2_GAME_MODES))
        a->available = sizeof(modes) / sizeof(modes[0]);
#endif
#endif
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
    // GDI may enable the replacement PDEV before the old one releases
    // its mappings. The two PDEVs always describe the same physical RAM.
    ULONG *refs = target == &a->screen ? &a->screenRefs : &a->regRefs;
    if (*target) {
        if (!*refs || *refs >= 16) return ERROR_BUSY;
        ++*refs;
        return NO_ERROR;
    }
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
    *refs = 1;
    return NO_ERROR;
}

static VP_STATUS release(Adapter *a, PVOID *target, PVIDEO_MEMORY m)
{
    if (!*target || *target != m->RequestedVirtualAddress) return ERROR_INVALID_PARAMETER;
    ULONG *refs = target == &a->screen ? &a->screenRefs : &a->regRefs;
    if (*refs > 1) {
        --*refs;
        return NO_ERROR;
    }
#if defined(RS_XPDM_LAB) && !defined(RS_XPDM_GPU)
    if (target == &a->screen) finish_cards(&a->cards);
#endif
    VP_STATUS status = VideoPortUnmapMemory(a, *target, NULL);
    if (status == NO_ERROR) {
        *target = NULL;
        *refs = 0;
    }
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
        v->NumModes = a->available;
        v->ModeInformationLength = sizeof(modes[0]);
        p->StatusBlock->Information = sizeof(*v);
        return NO_ERROR;
    }
    case IOCTL_VIDEO_QUERY_AVAIL_MODES:
    case IOCTL_VIDEO_QUERY_CURRENT_MODE: {
        BOOLEAN current = p->IoControlCode == IOCTL_VIDEO_QUERY_CURRENT_MODE;
        ULONG size = (current ? 1 : a->available) * sizeof(modes[0]);
        if (p->OutputBufferLength < size) return ERROR_INSUFFICIENT_BUFFER;
        VideoPortMoveMemory(out, (PVOID)&modes[current ? a->current : 0], size);
#ifdef RS_XPDM_GPU
        // EnablePDEV runs before the display DLL can map registers.
        // Describe the optional DAC on this adapter, not globally.
        ULONG features = VideoPortReadRegisterUlong(a->control + ND2_GPU_FEATURES / 4);
        if (nd2_features(features, ND2_DISPLAY_RAMP))
            for (unsigned i = 0; i < size / sizeof(modes[0]); ++i)
                ((PVIDEO_MODE_INFORMATION)out)[i].DriverSpecificAttributeFlags |= ND2_DISPLAY_RAMP;
#ifdef RS_XPDM_DDI9
        if ((!current || !a->current) &&
            nd2_features7(VideoPortReadRegisterUlong(a->control + ND2_GPU_FEATURES7 / 4), ND2_OVAL_ROWS))
            ((PVIDEO_MODE_INFORMATION)out)[0].DriverSpecificAttributeFlags |= ND2_OVAL_ROWS;
#endif
#endif
        p->StatusBlock->Information = size;
        return NO_ERROR;
    }
    case IOCTL_VIDEO_SET_CURRENT_MODE: {
        if (length < sizeof(VIDEO_MODE)) return ERROR_INVALID_PARAMETER;
        ULONG index = ((PVIDEO_MODE)in)->RequestedMode & ~(VIDEO_MODE_MAP_MEM_LINEAR | VIDEO_MODE_NO_ZERO_MEMORY);
        if (index >= a->available) return ERROR_INVALID_PARAMETER;
#if defined(RS_XPDM_LAB) && !defined(RS_XPDM_GPU)
        finish_cards(&a->cards);
#endif
        const VIDEO_MODE_INFORMATION *m = &modes[index];
        VideoPortWriteRegisterUlong(a->control+2, m->VisScreenWidth);
        VideoPortWriteRegisterUlong(a->control+3, m->VisScreenHeight);
        VideoPortWriteRegisterUlong(a->control+4, m->BitsPerPlane);
        VideoPortWriteRegisterUlong(a->control+5, m->ScreenStride);
        ULONG kind = m->BitsPerPlane == 16 ? 0x565 : 1;
#ifdef RS_XPDM_LAB
        if (kind == 1 && VideoPortReadRegisterUlong(a->control+19) == 0x888) kind = 0x888;
#endif
        VideoPortWriteRegisterUlong(a->control+6, kind);
        if (!(VideoPortReadRegisterUlong(a->control+10) & 2) ||
            VideoPortReadRegisterUlong(a->control+2) != m->VisScreenWidth ||
            VideoPortReadRegisterUlong(a->control+3) != m->VisScreenHeight ||
            VideoPortReadRegisterUlong(a->control+4) != m->BitsPerPlane ||
            VideoPortReadRegisterUlong(a->control+5) != m->ScreenStride)
            return ERROR_DEV_NOT_EXIST;
        a->current = index;
        return NO_ERROR;
    }
    case IOCTL_VIDEO_RESET_DEVICE:
#if defined(RS_XPDM_LAB) && !defined(RS_XPDM_GPU)
        finish_cards(&a->cards);
#endif
        VideoPortWriteRegisterUlong(a->control+6, 2);
        return NO_ERROR;
    case IOCTL_VIDEO_MAP_VIDEO_MEMORY: {
        VIDEO_MEMORY_INFORMATION *v = out;
        if (length < sizeof(VIDEO_MEMORY) || p->OutputBufferLength < sizeof(*v))
            return ERROR_INSUFFICIENT_BUFFER;
        if (((PVIDEO_MEMORY)in)->RequestedVirtualAddress) return ERROR_INVALID_PARAMETER;
        status = mapping(a, &a->screen, FB, adapter_bytes(a));
#ifdef RS_XPDM_DDI9
        // A fragmented NT5 kernel may have enough PTEs for only the
        // original heap. Never shrink a live screen or shared mapping.
        if (status != NO_ERROR && !a->screen && a->videoBytes > VRAM) {
            for (unsigned i = 0; i < 16; ++i) if (a->shares[i].addr) return status;
            status = mapping(a, &a->screen, FB, VRAM);
            if (status == NO_ERROR) {
                a->videoBytes = VRAM;
                VideoPortSetRegistryParameters(a, L"HardwareInformation.MemorySize",
                                               &a->videoBytes, sizeof(a->videoBytes));
            }
        }
#endif
        if (status != NO_ERROR) return status;
        v->VideoRamBase = v->FrameBufferBase = a->screen;
        v->VideoRamLength = v->FrameBufferLength = adapter_bytes(a);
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
