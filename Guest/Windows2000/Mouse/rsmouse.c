/* RSMOUSE. Windows 2000 x86 mouse class upper filter for NP2A-RS.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 *
 * Attach to the existing emulated bus mouse. The only communication with
 * the emulator is a fixed pointer query on the NP2 system port. The driver
 * creates no named devices, accepts no private requests and uses no timer.
 */
#include <ntddk.h>
#include <ntddmou.h>
#include "packet.h"

typedef struct {
    PDEVICE_OBJECT lower;
    IO_REMOVE_LOCK remove;
} RS_DEVICE;

static KSPIN_LOCK portLock;
static BOOLEAN compact;
#define COMMAND ((PUCHAR)0x07ef)
#define PARAMETER ((PUCHAR)0x07ed)
#define REPLY_SIZE 16

/* Caller holds portLock, including while reading the result. */
static unsigned query(const char *name, unsigned char *reply)
{
    unsigned i;
    while (*name) WRITE_PORT_UCHAR(COMMAND, (UCHAR)*name++);
    for (i = 0; i < REPLY_SIZE; i++) {
        reply[i] = READ_PORT_UCHAR(COMMAND);
        if (!reply[i]) return i;
    }
    return 0;
}

static BOOLEAN detect(void)
{
    KIRQL prev;
    unsigned n;
    unsigned char reply[REPLY_SIZE];
    RS_POINTER sample;
    BOOLEAN present;
    KeAcquireSpinLock(&portLock, &prev);
    n = query("NP2", reply);
    present = n == 3 && reply[0] == 'N' && reply[1] == 'P' && reply[2] == '2';
    if (present) {
        n = query("mw1", reply);
        compact = (n == 1 && reply[0] == 'R') || rs_pointer_v1(reply, n, &sample);
    }
    KeReleaseSpinLock(&portLock, prev);
    return present;
}

static void pointer(PMOUSE_INPUT_DATA packets, ULONG count)
{
    KIRQL prev;
    unsigned n;
    unsigned char reply[REPLY_SIZE];
    RS_POINTER sample;
    KeAcquireSpinLock(&portLock, &prev);
    if (!compact) WRITE_PORT_UCHAR(PARAMETER, 0);
    n = query(compact ? "mw1" : "getmpos", reply);
    KeReleaseSpinLock(&portLock, prev);
    if (compact ? rs_pointer_v1(reply, n, &sample) : rs_pointer_v0(reply, n, &sample))
        rs_apply_pointer(packets, count, &sample);
}

static NTSTATUS NTAPI completed(PDEVICE_OBJECT device, PIRP irp, PVOID context)
{
    RS_DEVICE *ext = (RS_DEVICE *)context;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    PVOID data = irp->AssociatedIrp.SystemBuffer;
    ULONG_PTR bytes = irp->IoStatus.Information;
    (void)device;
    if (NT_SUCCESS(irp->IoStatus.Status) && data && bytes) {
        if (sp->MajorFunction == IRP_MJ_READ &&
            bytes <= sp->Parameters.Read.Length && !(bytes % sizeof(MOUSE_INPUT_DATA))) {
            pointer((PMOUSE_INPUT_DATA)data, (ULONG)(bytes / sizeof(MOUSE_INPUT_DATA)));
        } else if (sp->MajorFunction == IRP_MJ_DEVICE_CONTROL && compact &&
                   sp->Parameters.DeviceIoControl.IoControlCode == IOCTL_MOUSE_QUERY_ATTRIBUTES &&
                   sp->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(MOUSE_ATTRIBUTES) &&
                   bytes >= sizeof(MOUSE_ATTRIBUTES)) {
            ((PMOUSE_ATTRIBUTES)data)->MouseIdentifier |= WHEELMOUSE_I8042_HARDWARE;
        }
    }
    if (irp->PendingReturned) IoMarkIrpPending(irp);
    IoReleaseRemoveLock(&ext->remove, irp);
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI dispatch(PDEVICE_OBJECT device, PIRP irp)
{
    RS_DEVICE *ext = (RS_DEVICE *)device->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    UCHAR major = sp->MajorFunction;
    NTSTATUS status = IoAcquireRemoveLock(&ext->remove, irp);
    if (major == IRP_MJ_POWER) PoStartNextPowerIrp(irp);
    if (!NT_SUCCESS(status)) {
        irp->IoStatus.Information = 0;
        irp->IoStatus.Status = status;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return status;
    }
    if (major == IRP_MJ_PNP && sp->MinorFunction == IRP_MN_REMOVE_DEVICE) {
        IoSkipCurrentIrpStackLocation(irp);
        status = IoCallDriver(ext->lower, irp);
        IoReleaseRemoveLockAndWait(&ext->remove, irp);
        IoDetachDevice(ext->lower);
        IoDeleteDevice(device);
        return status;
    }
    if ((major == IRP_MJ_READ && (device->Flags & DO_BUFFERED_IO)) ||
        (major == IRP_MJ_DEVICE_CONTROL &&
         sp->Parameters.DeviceIoControl.IoControlCode == IOCTL_MOUSE_QUERY_ATTRIBUTES)) {
        IoCopyCurrentIrpStackLocationToNext(irp);
        IoSetCompletionRoutine(irp, completed, ext, TRUE, TRUE, TRUE);
        return IoCallDriver(ext->lower, irp);
    }
    IoSkipCurrentIrpStackLocation(irp);
    status = major == IRP_MJ_POWER ? PoCallDriver(ext->lower, irp) : IoCallDriver(ext->lower, irp);
    IoReleaseRemoveLock(&ext->remove, irp);
    return status;
}

static NTSTATUS NTAPI attach(PDRIVER_OBJECT driver, PDEVICE_OBJECT physical)
{
    RS_DEVICE *ext;
    PDEVICE_OBJECT device;
    NTSTATUS status = IoCreateDevice(driver, sizeof(RS_DEVICE), NULL, FILE_DEVICE_MOUSE,
                                     0, FALSE, &device);
    if (!NT_SUCCESS(status)) return status;
    ext = (RS_DEVICE *)device->DeviceExtension;
    IoInitializeRemoveLock(&ext->remove, 0x52534d31, 0, 0);
    ext->lower = IoAttachDeviceToDeviceStack(device, physical);
    if (!ext->lower) {
        IoDeleteDevice(device);
        return STATUS_NO_SUCH_DEVICE;
    }
    device->Flags |= ext->lower->Flags & (DO_BUFFERED_IO | DO_DIRECT_IO | DO_POWER_PAGABLE);
    device->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

static VOID NTAPI unload(PDRIVER_OBJECT driver)
{
    /* Each device detaches during its own remove IRP. */
    (void)driver;
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    unsigned i;
    (void)path;
    KeInitializeSpinLock(&portLock);
    if (!detect()) return STATUS_NO_SUCH_DEVICE;
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; ++i) driver->MajorFunction[i] = dispatch;
    driver->DriverExtension->AddDevice = attach;
    driver->DriverUnload = unload;
    return STATUS_SUCCESS;
}
