/* Link the display miniport to devices started by the PnP manager.
 * Access the WDM driver's private interface only from HwVidStartIO.
 * No alternate mappings, physical addresses or firmware in this driver.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <ntifs.h>
#include "../lab.h"

// NT5 gives us a fresh process handle on unmap. Resolve its ID while
// the handle is valid, and use the new handle for VideoPortUnmapMemory.
ULONG process_id(HANDLE h)
{
    PROCESS_BASIC_INFORMATION b;
    NTSTATUS s = ZwQueryInformationProcess(h, ProcessBasicInformation, &b, sizeof b, NULL);

    return NT_SUCCESS(s) ? (ULONG)b.UniqueProcessId : 0;
}

static NTSTATUS call(HANDLE card, ULONG code, const void *in, ULONG n, void *out, ULONG m)
{
    IO_STATUS_BLOCK ios = {0};
    NTSTATUS s = ZwDeviceIoControlFile(card, NULL, NULL, NULL, &ios, code, (PVOID)in, n, out, m);
    if (s == STATUS_PENDING) s = ZwWaitForSingleObject(card, FALSE, NULL);
    if (NT_SUCCESS(s)) s = ios.Status;
    if (NT_SUCCESS(s) && ios.Information != m) s = STATUS_DATA_ERROR;
    return s;
}
static void stop_cards(Pair *p)
{
    for (int i = 1; i >= 0; --i)
        if (p->handle[i]) {
            ZwClose(p->handle[i]);
            p->handle[i] = NULL;
        }
    p->count = 0;
    p->mode = (RS3DMode){0, 0};
}

// HwVidStartIO owns the pair. Close the slave before the master, as
// for a one-off query, and never retain process handles or guest pointers.
void finish_cards(Pair *p)
{
    if (!p->count) return;
    ULONG n = p->count;
    stop_cards(p);
    xpdm_report(XP_END, n);
}
static int start_cards(Pair *p)
{
    PWSTR list = NULL;
    NTSTATUS status;
    ULONG found = 0;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return 0;
    status = IoGetDeviceInterfaces(&xpdmInterface, NULL, 0, &list);

    if (!NT_SUCCESS(status)) return 0;
    for (PWSTR w = list; w && *w;) {
        UNICODE_STRING name;
        RtlInitUnicodeString(&name, w);
        OBJECT_ATTRIBUTES attr;
        InitializeObjectAttributes(&attr, &name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
        IO_STATUS_BLOCK ios;
        HANDLE h = NULL;
        status = ZwOpenFile(&h, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &attr, &ios,
                            FILE_SHARE_READ | FILE_SHARE_WRITE,
                            FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);

        if (!NT_SUCCESS(status)) break;
        RS3DInfo i;
        status = call(h, RS3D_INFO, NULL, 0, &i, sizeof i);

        if (!NT_SUCCESS(status) || i.count < 1 || i.count > 2 || i.role >= i.count || p->handle[i.role] ||
            (p->count && p->count != i.count)) {
            ZwClose(h);
            status = STATUS_DEVICE_CONFIGURATION_ERROR;
            break;
        }
        p->handle[i.role] = h;
        p->count = i.count;
        found++;
        w += name.Length / sizeof(WCHAR) + 1;
    }
    if (list) ExFreePool(list);

    if (!NT_SUCCESS(status) || !found || p->count != found) {
        stop_cards(p);
        return 0;
    }
    return 1;
}
ULONG check_cards(const Pair *open)
{
    if (!test_machine() || KeGetCurrentIrql() != PASSIVE_LEVEL) return 0;
    // The WDM file objects are exclusive. Recheck their live status
    // through the current handles instead of opening a second pair.
    if (open->count) {
        for (ULONG i = 0; i < open->count; ++i) {
            RS3DInfo info;
            if (!NT_SUCCESS(call(open->handle[i], RS3D_INFO, NULL, 0, &info, sizeof info)) ||
                info.role != i || info.count != open->count)
                return 0;
        }
        return open->count;
    }
    Pair pair = {0};
    if (!start_cards(&pair)) return 0;
    ULONG n = pair.count;
    stop_cards(&pair);
    return n;
}

// Deliberately simple reference path on an unextended NPDISP host.
// Only read the same completed frame. Never repeat an accepted draw.
static int read_rows(HANDLE device, const CopyRequest *q, UCHAR *pixels)
{
    RS3DMode region = {q->width, q->height};
    ULONG bytes = region.width * region.height * sizeof(USHORT);
    USHORT *buffer = ExAllocatePoolWithTag(PagedPool, bytes, 0x33445253);
    if (!buffer) return 0;
    NTSTATUS s =
        call(device, q->code == XPDM_Z ? READ_DEPTH : READ_BACK, &region, sizeof region, buffer, bytes);
    if (NT_SUCCESS(s)) {
        for (ULONG y = 0; y < region.height; y++) {
            ULONG *row = (ULONG *)(pixels + q->base + y * q->pitch);
            if (q->code != XPDM_COPY) {
                RtlCopyMemory(row, buffer + y * region.width, region.width * 2);
                continue;
            }
            for (ULONG x = 0; x < region.width; x++) {
                ULONG v = buffer[y * region.width + x];
                ULONG r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
                row[x] = ((r << 19) | ((r >> 2) << 16) | (g << 10) | ((g >> 4) << 8) | (b << 3) | (b >> 2));
            }
        }
    }
    ExFreePool(buffer);
    return NT_SUCCESS(s);
}

// Try a synchronous copy between adapters. Use register reads if
// this test host has no copy extension.
static int copy_buffer(const Pair *pair, ULONG *control, UCHAR *pixels, const Render *q, BOOL z)
{
    CopyRequest packet = {
        XPDM_VERSION,  sizeof(packet),         z ? XPDM_Z : q->rgb565 ? XPDM_565 : XPDM_COPY,
        pair->count,   z ? q->depth : q->base, z ? q->zPitch : q->pitch,
        q->draw.width, q->draw.height};
    WRITE_REGISTER_ULONG(control + 13, (ULONG)&packet);
    WRITE_REGISTER_ULONG(control + 14, packet.code);
    ULONG result = READ_REGISTER_ULONG(control + 15);
    xpdm_report(z ? XP_ZTRANSFER : XP_TRANSFER, result);
    return result == 1 || (result == 3 && read_rows(pair->handle[0], &packet, pixels));
}

ULONG begin_cards(Pair *pair, ULONG w, ULONG h)
{
    if (!test_machine() || !w || !h || w > XRES || h > YRES) return 0;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return 0;
    RS3DMode m = {640, 480};
    if (w > 640 || h > 480) m = (RS3DMode){800, 600};
    if (w > 800 || h > 600) m = (RS3DMode){1024, 768};
    if (pair->mode.width != m.width || pair->mode.height != m.height) finish_cards(pair);
    if (!pair->count) {
        if (!start_cards(pair)) return 0;
        xpdm_report(XP_BEGIN, pair->count);
        for (ULONG i = 0; i < pair->count; ++i)
            if (!NT_SUCCESS(call(pair->handle[i], RS3D_MODE, &m, sizeof m, NULL, 0))) return 0;
        pair->mode = m;
    }
    return 1;
}

ULONG show_frame(Pair *pair, const Render *q, ULONG size, UCHAR *pixels, ULONG *control)
{
    if (!test_machine() || !pixels || !control || !q || size < RENDER_HEADER + WINDOW_BYTES(0) ||
        !valid_depth(&q->draw) || size != render_bytes(q) || (q->image && !image_valid(q, q->image)) ||
        !targets_valid(q->base, q->draw.width, q->draw.height, q->pitch, q->depth, q->zPitch, q->rgb565))
        return 0;
    ULONG w = q->draw.width, h = q->draw.height;
    if (READ_REGISTER_ULONG(control + 4) != (q->rgb565 ? 16u : 32u)) return 0;
    {
        ULONG bytes = q->rgb565 ? 2 : 4;
        ULONG sw = READ_REGISTER_ULONG(control + 2), sh = READ_REGISTER_ULONG(control + 3);
        ULONG scan = READ_REGISTER_ULONG(control + 17);
        if (!xpdm_hidden(q->rgb565 ? XPDM_565 : XPDM_COPY, q->base, q->pitch, w, h, sw, sh, scan, bytes) ||
            (q->depth && !xpdm_hidden(XPDM_Z, q->depth, q->zPitch, w, h, sw, sh, scan, bytes)))
            return 0;
    }
    if (!begin_cards(pair, w, h)) return 0;
    if (q->image) {
        if (!NT_SUCCESS(call(pair->handle[0], RS3D_TEXTURE, pixels + q->image, sizeof(RS3DTexture), NULL, 0)))
            return 0;
        xpdm_report(XP_TEXTURE, q->image);
    }
    if (!NT_SUCCESS(
            call(pair->handle[0], q->image ? DRAW_TEX : DRAW_BACK, &q->draw, size - RENDER_HEADER, NULL, 0)))
        return 0;
    xpdm_report(XP_SUBMIT, q->draw.scene.triangles);
    ULONG ok = copy_buffer(pair, control, pixels, q, FALSE) &&
               (!q->depth || copy_buffer(pair, control, pixels, q, TRUE));
    if (ok) xpdm_report(XP_VISIBLE, q->base);
    return ok;
}
