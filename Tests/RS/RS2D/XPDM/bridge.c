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

typedef struct {
    HANDLE handle[2];
    ULONG count;
} Pair;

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
ULONG check_cards(void)
{
    if (!test_machine()) return 0;
    Pair pair = {0};
    if (!start_cards(&pair)) return 0;
    ULONG n = pair.count;
    stop_cards(&pair);
    return n;
}

// Deliberately simple reference path on an unextended NPDISP host.
// Only read the same completed frame. Never repeat an accepted draw.
static int read_rows(HANDLE device, const Render *q, UCHAR *pixels)
{
    RS3DMode region = {q->draw.width, q->draw.height};
    ULONG bytes = region.width * region.height * sizeof(USHORT);
    USHORT *buffer = ExAllocatePoolWithTag(PagedPool, bytes, 0x33445253);
    if (!buffer) return 0;
    NTSTATUS s = call(device, READ_BACK, &region, sizeof region, buffer, bytes);
    if (NT_SUCCESS(s)) {
        for (ULONG y = 0; y < region.height; y++) {
            ULONG *row = (ULONG *)(pixels + q->base + y * q->pitch);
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

ULONG show_frame(const Render *q, ULONG size, UCHAR *pixels, ULONG *control)
{
    if (!test_machine() || !pixels || !control || !q || size < RENDER_BYTES(0) ||
        q->draw.scene.triangles > RS3D_MAX_TRIANGLES || size != RENDER_BYTES(q->draw.scene.triangles) ||
        !window_valid(q->base, q->draw.width, q->draw.height, q->pitch))
        return 0;
    ULONG w = q->draw.width, h = q->draw.height;
    Pair pair = {0};
    if (!start_cards(&pair)) return 0;
    RS3DMode m = {640, 480};
    if (w > 640 || h > 480) m = (RS3DMode){800, 600};
    if (w > 800 || h > 600) m = (RS3DMode){1024, 768};
    ULONG ok = 0;
    for (ULONG i = 0; i < pair.count; i++) {
        if (!NT_SUCCESS(call(pair.handle[i], RS3D_MODE, &m, sizeof m, NULL, 0))) goto out;
    }
    if (!NT_SUCCESS(call(pair.handle[0], DRAW_BACK, &q->draw, size - 8, NULL, 0))) goto out;
    xpdm_report(XP_SUBMIT, q->draw.scene.triangles);
    // Optional guest-to-guest copy between adapters. Never refer to a
    // virtual address supplied by the application. The packet is on the
    // miniport's stack and the host consumes it synchronously.
    ULONG packet[] = {0x10000, 32, 0x32565352, pair.count, q->base, q->pitch, w, h};
    WRITE_REGISTER_ULONG(control + 13, (ULONG)packet);
    WRITE_REGISTER_ULONG(control + 14, packet[2]);
    ULONG result = READ_REGISTER_ULONG(control + 15);
    xpdm_report(XP_TRANSFER, result);
    ok = result == 1 || read_rows(pair.handle[0], q, pixels);
    if (ok) xpdm_report(XP_VISIBLE, q->base);
out:
    stop_cards(&pair);
    return ok;
}
