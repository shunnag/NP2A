/* Shared WDM bus and plug-and-play lifetime. No application MMIO
 * mapping. Check the virtual board identity before touching any register.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#ifndef RSV2_WDM_H
#define RSV2_WDM_H
#define WINDOW 0x1000000u
#define PRIMARY 0xd0000000u
#define SECONDARY (PRIMARY + WINDOW)
#define INIT 3u  /* PCI init writes and FIFO writes */
#define SELECT_SLAVE (1u << 10)
#define SLAVE (1u << 11)
#define SNOOP (1u << 23)
#define MASTER (1u << 8)

static const GUID standardBus = {
    0x496b8280,0x6f25,0x11d0,{0xbe,0xaf,0x08,0x00,0x2b,0xe2,0x09,0x2f}
};

typedef struct {
    PDEVICE_OBJECT lower;
    IO_REMOVE_LOCK remove;
    KMUTEX mutex;
    UNICODE_STRING path;
    BUS_INTERFACE_STANDARD bus;
    PULONG words;
    ULONG role, count;
    BOOLEAN live, configured;
#ifdef RSV2_TEST
    BOOLEAN wide, joined, showing;
    unsigned submitted, reads, frame;
#else
    PFILE_OBJECT owner;
    unsigned width, height, cursor;
    BOOLEAN uploaded;
#endif
} Board;

static NTSTATUS command(Board *, PIRP, PIO_STACK_LOCATION);
#ifndef RSV2_TEST
static void leave_display(Board *);
#endif

static NTSTATUS NTAPI arrived(PDEVICE_OBJECT device, PIRP irp, PVOID event)
{
    (void)device;
    (void)irp;
    KeSetEvent((PKEVENT)event, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS wait_lower(Board *b, PIRP irp)
{
    KEVENT event;
    KeInitializeEvent(&event, NotificationEvent, FALSE);
    IoSetCompletionRoutine(irp, arrived, &event, TRUE, TRUE, TRUE);
    NTSTATUS status = IoCallDriver(b->lower, irp);
    if (status == STATUS_PENDING) KeWaitForSingleObject(&event, Executive, KernelMode, FALSE, NULL);
    return irp->IoStatus.Status;
}

static NTSTATUS query_bus(Board *b)
{
    PIRP irp = IoAllocateIrp(b->lower->StackSize, FALSE);
    if (!irp) return STATUS_INSUFFICIENT_RESOURCES;
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_PNP;
    sp->MinorFunction = IRP_MN_QUERY_INTERFACE;
    sp->Parameters.QueryInterface.InterfaceType = &standardBus;
    sp->Parameters.QueryInterface.Size = sizeof b->bus;
    sp->Parameters.QueryInterface.Version = 1;
    sp->Parameters.QueryInterface.Interface = (PINTERFACE)&b->bus;
    sp->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    NTSTATUS status = wait_lower(b, irp);
    IoFreeIrp(irp);
    return status;
}

static void stop(Board *b, BOOLEAN available)
{
    if (b->live) IoSetDeviceInterfaceState(&b->path, FALSE);
#ifdef RSV2_TEST
    (void)available;
    b->wide = b->joined = b->showing = FALSE;
    b->submitted = b->reads = b->frame = 0;
#else
    if (available && b->live && b->configured) leave_display(b);
    b->owner = NULL;
#endif
    b->live = b->configured = FALSE;
    if (b->words) MmUnmapIoSpace(b->words, WINDOW);
    b->words = NULL;
    if (b->bus.InterfaceDereference) b->bus.InterfaceDereference(b->bus.Context);
    b->bus.InterfaceDereference = NULL;
}

static int pci(Board *b, ULONG offset, ULONG *value)
{
    return b->bus.GetBusData(b->bus.Context, PCI_WHICHSPACE_CONFIG, value, offset, 4) == 4;
}

static int select_board(Board *b, ULONG value)
{
    ULONG actual;
    return b->bus.SetBusData(b->bus.Context, PCI_WHICHSPACE_CONFIG, &value, 0x40, 4) == 4 &&
           pci(b, 0x40, &actual) && actual == (value | 0x4000);
}

static NTSTATUS start(Board *b, PCM_RESOURCE_LIST list)
{
    if (!driver_event(2, list ? list->Count : 0) || !list || list->Count != 1 || b->live)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    NTSTATUS status = query_bus(b);
    if (!NT_SUCCESS(status)) {
        driver_event(3, status);
        return status;
    }
    ULONG id, base, command;
    if (!b->bus.GetBusData || !b->bus.SetBusData || !pci(b, 0, &id) || id != 0x0002121a ||
        !pci(b, 4, &command) || !(command & 2) || !pci(b, 16, &base) ||
        (base != (PRIMARY | 8) && base != (SECONDARY | 8))) return STATUS_NO_SUCH_DEVICE;
    base &= 0xff000000u;
    b->role = base == SECONDARY;
    ULONG subsystem, magic, board;
    if (!pci(b, 0x2c, &subsystem) || subsystem != 0x5253121a ||
        !pci(b, 0xf8, &magic) || magic != 0x4132504e ||
        !pci(b, 0xfc, &board) || (board & 0xffffff) != 0x53522d ||
        ((board >> 24) & 15) != b->role) return STATUS_NO_SUCH_DEVICE;
    b->count = board >> 28;
    if (b->count < 1 || b->count > 2 || b->role >= b->count) return STATUS_NO_SUCH_DEVICE;
    driver_event(4, base);
    PCM_PARTIAL_RESOURCE_LIST r = &list->List[0].PartialResourceList;
    for (ULONG i = 0; i < r->Count; ++i) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR m = &r->PartialDescriptors[i];
        if (m->Type == CmResourceTypeMemory && m->u.Memory.Start.QuadPart == base &&
            m->u.Memory.Length == WINDOW) {
            b->words = MmMapIoSpace(m->u.Memory.Start, WINDOW, MmNonCached);
            break;
        }
    }
    if (!b->words) return STATUS_INSUFFICIENT_RESOURCES;
    status = IoSetDeviceInterfaceState(&b->path, TRUE);
    if (NT_SUCCESS(status)) b->live = TRUE;
    return status;
}

static NTSTATUS finish(PIRP irp, NTSTATUS status)
{
    irp->IoStatus.Status = status;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

static NTSTATUS NTAPI dispatch(PDEVICE_OBJECT dev, PIRP irp)
{
    Board *b = dev->DeviceExtension;
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    UCHAR major = sp->MajorFunction, minor = sp->MinorFunction;
    if (major == IRP_MJ_POWER) PoStartNextPowerIrp(irp);
    NTSTATUS status = IoAcquireRemoveLock(&b->remove, irp);
    if (!NT_SUCCESS(status)) {
        irp->IoStatus.Information = 0;
        return finish(irp, status);
    }
    if (major == IRP_MJ_PNP && minor == IRP_MN_START_DEVICE) {
        IoCopyCurrentIrpStackLocationToNext(irp);
        status = wait_lower(b, irp);
        if (NT_SUCCESS(status)) {
            KeWaitForSingleObject(&b->mutex, Executive, KernelMode, FALSE, NULL);
            status = start(b, sp->Parameters.StartDevice.AllocatedResourcesTranslated);
            if (!NT_SUCCESS(status)) stop(b, FALSE);
            KeReleaseMutex(&b->mutex, FALSE);
        }
        driver_event(5, status);
    } else if (major == IRP_MJ_DEVICE_CONTROL) {
        irp->IoStatus.Information = 0;
        if (KeGetCurrentIrql() != PASSIVE_LEVEL) status = STATUS_INVALID_DEVICE_STATE;
        else {
            KeWaitForSingleObject(&b->mutex, Executive, KernelMode, FALSE, NULL);
#ifndef RSV2_TEST
            if (!b->owner || b->owner != sp->FileObject) status = STATUS_ACCESS_DENIED;
            else
#endif
                status = command(b, irp, sp);
            KeReleaseMutex(&b->mutex, FALSE);
        }
    } else if (major == IRP_MJ_CREATE || major == IRP_MJ_CLOSE || major == IRP_MJ_CLEANUP) {
        irp->IoStatus.Information = 0;
        KeWaitForSingleObject(&b->mutex, Executive, KernelMode, FALSE, NULL);
        status = major == IRP_MJ_CREATE && !b->live ? STATUS_DEVICE_NOT_READY : STATUS_SUCCESS;
#ifndef RSV2_TEST
        if (major == IRP_MJ_CREATE && NT_SUCCESS(status)) {
            if (b->owner) status = STATUS_SHARING_VIOLATION;
            else b->owner = sp->FileObject;
        } else if (major != IRP_MJ_CREATE && b->owner == sp->FileObject) {
            if (b->live && b->configured) leave_display(b);
            b->owner = NULL;
        }
#endif
        KeReleaseMutex(&b->mutex, FALSE);
    } else {
        if (major == IRP_MJ_PNP) {
            if (minor == IRP_MN_REMOVE_DEVICE || minor == IRP_MN_STOP_DEVICE ||
                minor == IRP_MN_SURPRISE_REMOVAL) {
                KeWaitForSingleObject(&b->mutex, Executive, KernelMode, FALSE, NULL);
                stop(b, minor == IRP_MN_STOP_DEVICE);
                KeReleaseMutex(&b->mutex, FALSE);
                irp->IoStatus.Status = STATUS_SUCCESS;
            }
            if (minor == IRP_MN_QUERY_STOP_DEVICE || minor == IRP_MN_CANCEL_STOP_DEVICE ||
                minor == IRP_MN_QUERY_REMOVE_DEVICE || minor == IRP_MN_CANCEL_REMOVE_DEVICE)
                irp->IoStatus.Status = STATUS_SUCCESS;
        }
        IoSkipCurrentIrpStackLocation(irp);
        status = major == IRP_MJ_POWER ? PoCallDriver(b->lower, irp) : IoCallDriver(b->lower, irp);
        if (major == IRP_MJ_PNP && minor == IRP_MN_REMOVE_DEVICE) {
            IoReleaseRemoveLockAndWait(&b->remove, irp);
            IoDetachDevice(b->lower);
            RtlFreeUnicodeString(&b->path);
            IoDeleteDevice(dev);
        } else IoReleaseRemoveLock(&b->remove, irp);
        return status;
    }
    IoReleaseRemoveLock(&b->remove, irp);
    return finish(irp, status);
}

static NTSTATUS NTAPI attach(PDRIVER_OBJECT driver, PDEVICE_OBJECT physical)
{
    PDEVICE_OBJECT dev;
    NTSTATUS status = IoCreateDevice(driver, sizeof(Board), NULL, FILE_DEVICE_UNKNOWN,
                                     FILE_DEVICE_SECURE_OPEN, FALSE, &dev);
    if (!NT_SUCCESS(status)) return status;
    Board *b = dev->DeviceExtension;
    IoInitializeRemoveLock(&b->remove, 0x32565352, 0, 0);
    KeInitializeMutex(&b->mutex, 0);
    status = IoRegisterDeviceInterface(physical, &RSV2_INTERFACE, NULL, &b->path);
    if (NT_SUCCESS(status)) {
        b->lower = IoAttachDeviceToDeviceStack(dev, physical);
        if (b->lower) {
            dev->Flags |= DO_POWER_PAGABLE;
            dev->Flags &= ~DO_DEVICE_INITIALIZING;
            driver_event(1, 0);
            return STATUS_SUCCESS;
        }
        RtlFreeUnicodeString(&b->path);
        status = STATUS_NO_SUCH_DEVICE;
    }
    IoDeleteDevice(dev);
    return status;
}

static VOID NTAPI unload(PDRIVER_OBJECT driver) { (void)driver; }

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    (void)path;
    if (!driver_event(0, 0)) return STATUS_NO_SUCH_DEVICE;
    for (unsigned i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; ++i) driver->MajorFunction[i] = dispatch;
    driver->DriverExtension->AddDevice = attach;
    driver->DriverUnload = unload;
    return STATUS_SUCCESS;
}

#endif
