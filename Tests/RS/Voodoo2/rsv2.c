/* RSV2. Experimental Windows 2000 function driver for two RS lab devices.
 * There is no general MMIO, configuration, command or mapping interface.
 * Only fixed scenes are allowed. Never install this on real boards.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <ntddk.h>
#include "probe.h"

typedef struct { ULONG offset, value; } Write;
static void orbit_word(void *, unsigned, unsigned);
#ifdef V2_GLIDE
#define ORBIT_VERIFY
#include "motion.h"
#include "list.h"
#else
#define ORBIT_EMIT orbit_word
#include "motion.h"
#endif
#include "commands.inc"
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
    ULONG role;
    BOOLEAN live, configured, wide, joined, showing;
    unsigned submitted, reads, frame;
} Board;

/* Private leaf, provided only by the explicitly armed disposable core. */
static int lab(unsigned stage, unsigned detail)
{
    unsigned a = 0x52535632, b = 0x3257464d, c = stage, d = detail;
    __asm__ volatile("cpuid" : "+a"(a), "+b"(b), "+c"(c), "+d"(d) : : "memory");
    return a == 0x52535633 && b == 0x52535632;
}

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

static void stop(Board *b)
{
    if (b->live) IoSetDeviceInterfaceState(&b->path, FALSE);
    b->live = b->configured = FALSE;
    b->wide = b->joined = b->showing = FALSE;
    b->submitted = b->reads = b->frame = 0;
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
           pci(b, 0x40, &actual) && actual == value;
}

static NTSTATUS start(Board *b, PCM_RESOURCE_LIST list)
{
    if (!lab(2, list ? list->Count : 0) || !list || list->Count != 1 || b->live)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    NTSTATUS status = query_bus(b);
    if (!NT_SUCCESS(status)) {
        lab(3, status);
        return status;
    }
    ULONG id, base, command;
    if (!b->bus.GetBusData || !b->bus.SetBusData || !pci(b, 0, &id) || id != 0x0002121a ||
        !pci(b, 4, &command) || !(command & 2) || !pci(b, 16, &base) ||
        (base != (PRIMARY | 8) && base != (SECONDARY | 8))) return STATUS_NO_SUCH_DEVICE;
    base &= 0xff000000u;
    b->role = base == SECONDARY;
    lab(4, base);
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

static void send(Board *b, const Write *words, unsigned n)
{
    for (unsigned j = 0; j < n; ++j)
        WRITE_REGISTER_ULONG(b->words + words[j].offset / 4, words[j].value);
}

static void orbit_word(void *context, unsigned index, unsigned value)
{
    Board *b = context;
    WRITE_REGISTER_ULONG(b->words + ORBIT_BASE / 4 + index, value);
}

static BOOLEAN drained(Board *b, ULONG after)
{
    return READ_REGISTER_ULONG(b->words + 0x1e8/4) == after &&
           !READ_REGISTER_ULONG(b->words + 0x1f4/4) && !READ_REGISTER_ULONG(b->words + 0x1f8/4);
}

static NTSTATUS command(Board *b, PIRP irp, PIO_STACK_LOCATION sp)
{
    ULONG code = sp->Parameters.DeviceIoControl.IoControlCode;
    ULONG n = sp->Parameters.DeviceIoControl.OutputBufferLength;
    if (!b->live || !lab(6, code)) return STATUS_DEVICE_NOT_READY;
    ULONG input = sp->Parameters.DeviceIoControl.InputBufferLength;
#ifdef V2_GLIDE
    if (code == V2_NEXT) {
        /* METHOD_BUFFERED. Validate the entire private copy under the
           board mutex before touching any register. No arbitrary writes. */
        if (b->role || !b->showing || n || b->frame >= ORBIT_FRAMES ||
            !v2_expected_list(orbit[b->frame], irp->AssociatedIrp.SystemBuffer, input, V2_GLIDE == 3))
            return STATUS_INVALID_PARAMETER;
    } else if (input) return STATUS_INVALID_PARAMETER;
    if (code == V2_POINTS) {
        if (b->role || !b->showing || b->frame >= ORBIT_FRAMES ||
            n != sizeof orbit[0] || !irp->AssociatedIrp.SystemBuffer) return STATUS_INVALID_PARAMETER;
        RtlCopyMemory(irp->AssociatedIrp.SystemBuffer, orbit[b->frame], n);
        irp->IoStatus.Information = n;
        return STATUS_SUCCESS;
    }
#else
    if (input) return STATUS_INVALID_PARAMETER;
#endif
    if (code == V2_TEST_ID || code == V2_READY) {
        if (n != sizeof(ULONG) || !irp->AssociatedIrp.SystemBuffer) return STATUS_INVALID_PARAMETER;
        if (code == V2_READY && !b->submitted) return STATUS_DEVICE_NOT_READY;
        *(ULONG *)irp->AssociatedIrp.SystemBuffer =
            code == V2_TEST_ID ? b->role : READ_REGISTER_ULONG(b->words);
        irp->IoStatus.Information = sizeof(ULONG);
        return STATUS_SUCCESS;
    }
    if (code == V2_SETUP && !n && !b->configured) {
        if (!select_board(b, INIT | (b->role ? SLAVE : 0))) return STATUS_IO_DEVICE_ERROR;
        send(b, setupWords, RTL_NUMBER_OF(setupWords));
        WRITE_REGISTER_ULONG(b->words + 0x248/4, b->role ? 0 : MASTER);
        if (b->role && !select_board(b, INIT | SLAVE | SNOOP | PRIMARY)) return STATUS_IO_DEVICE_ERROR;
        b->configured = TRUE;
        return STATUS_SUCCESS;
    }
    if (!b->configured) return STATUS_DEVICE_NOT_READY;
    if (code == V2_WIDE && !n && b->reads == 3 && !b->wide) {
        /* Detach the secondary first so that the primary can drive
           the video output without enabling the secondary pins. */
        if (b->role) {
            if (!select_board(b, INIT | SLAVE)) return STATUS_IO_DEVICE_ERROR;
            send(b, secondaryMode, RTL_NUMBER_OF(secondaryMode));
        } else {
            send(b, primaryMode, RTL_NUMBER_OF(primaryMode));
        }
        b->wide = TRUE;
        return STATUS_SUCCESS;
    }
    if (code == V2_JOIN && !n && b->role && b->wide && !b->joined) {
        if (!select_board(b, INIT | SLAVE | SNOOP | PRIMARY)) return STATUS_IO_DEVICE_ERROR;
        b->joined = TRUE;
        return STATUS_SUCCESS;
    }
    if (code == V2_NEXT && !n && !b->role && b->showing && b->frame < ORBIT_FRAMES) {
        /* Only the next pose in sequence. No FPU in kernel mode. */
        if ((READ_REGISTER_ULONG(b->words) & 0x70000c00u) != ((b->frame & 1) << 10) ||
            !drained(b, b->frame ? AFTER_ORBIT : AFTER_WIDE)) return STATUS_DEVICE_NOT_READY;
        send(b, orbitPrefix, RTL_NUMBER_OF(orbitPrefix));
#ifdef V2_GLIDE
        PULONG list = irp->AssociatedIrp.SystemBuffer;
        unsigned next = ORBIT_INDEX;
#ifdef V2_WORDS
        for (unsigned j = 0; j < SUBMIT_WORDS; ++j) orbit_word(b, next++, list[j]);
#else
        /* A single contiguous window. Publish depth only after all
           vertices and the swap packet have reached both boards. */
        WRITE_REGISTER_BUFFER_ULONG(b->words + ORBIT_BASE/4 + next, list, SUBMIT_WORDS);
        next += SUBMIT_WORDS;
#endif
        ++b->frame;
#else
        unsigned next = orbit_emit(b, orbit[b->frame++], ORBIT_INDEX);
#endif
        orbit_word(b, next++, ORBIT_SWAP);
        orbit_word(b, next++, 1);
        WRITE_REGISTER_ULONG(b->words + ORBIT_BUMP / 4, next);
        WRITE_REGISTER_ULONG(b->words + ORBIT_INIT / 4, 0);
        return STATUS_SUCCESS;
    }
    if ((code == V2_SHOW || code == V2_HIDE) && !n && !b->role && b->submitted == 4 &&
        b->showing != (code == V2_SHOW)) {
        if (READ_REGISTER_ULONG(b->words) & 0x70000c00u) return STATUS_DEVICE_NOT_READY;
        if (!drained(b, b->frame ? AFTER_ORBIT : AFTER_WIDE)) return STATUS_DEVICE_NOT_READY;
        b->showing = (code == V2_SHOW);
        WRITE_REGISTER_ULONG(b->words + OUTPUT_REG / 4, b->showing ? SELECT_3D : 0);
        return STATUS_SUCCESS;
    }
    if (code == V2_PAINT && !n && !b->role && b->submitted == b->reads) {
        /* A, B, A, 1024x768. No arbitrary registers or values from user mode. */
        switch (b->submitted) {
        case 0: send(b, paintWords, RTL_NUMBER_OF(paintWords)); break;
        case 1: send(b, depthWords, RTL_NUMBER_OF(depthWords)); break;
        case 2: send(b, restoreWords, RTL_NUMBER_OF(restoreWords)); break;
        case 3:
            if (!b->wide) return STATUS_DEVICE_NOT_READY;
            send(b, wideWords, RTL_NUMBER_OF(wideWords));
            break;
        default: return STATUS_INVALID_DEVICE_REQUEST;
        }
        ++b->submitted;
        return STATUS_SUCCESS;
    }
    if (code != V2_READ_ROWS || n != V2_HALF_BYTES || !irp->MdlAddress ||
        MmGetMdlByteCount(irp->MdlAddress) < n) return STATUS_INVALID_DEVICE_REQUEST;
    if (b->reads >= 3 || (!b->role && b->reads == b->submitted)) return STATUS_DEVICE_NOT_READY;
    PULONG dst = MmGetSystemAddressForMdlSafe(irp->MdlAddress, NormalPagePriority);
    if (!dst) return STATUS_INSUFFICIENT_RESOURCES;
    /* Read each board's own BAR after the synchronized swap. Disable
     * snooping before selecting the secondary to avoid two bus drivers. */
    if (b->role && !select_board(b, INIT | SLAVE | SELECT_SLAVE)) return STATUS_IO_DEVICE_ERROR;
    ULONG expected = (1 - (b->reads & 1)) << 10;
    BOOLEAN ready = (READ_REGISTER_ULONG(b->words) & 0x70000c00) == expected;
    if (b->reads == 1) {
        /* The second scene went through the off-screen FIFO on both
           boards. No missing words, incomplete packet or lost wrap. */
        ready = ready && drained(b, AFTER_FIFO);
    }
    if (ready) {
        for (unsigned y = b->role; y < V2_HEIGHT; y += 2) {
            PULONG row = b->words + (0x400000 + y*2048)/4;
#ifdef V2_WORDS
            for (unsigned x = 0; x < V2_WIDTH/2; x++) *dst++ = READ_REGISTER_ULONG(row + x);
#else
            /* Each card owns alternate scan lines. Exclude stride padding. */
            READ_REGISTER_BUFFER_ULONG(row, dst, V2_WIDTH/2);
            dst += V2_WIDTH/2;
#endif
        }
    }
    /* Rejoin the primary write stream before the next draw or retry. */
    if (b->role && !select_board(b, INIT | SLAVE | SNOOP | PRIMARY)) return STATUS_IO_DEVICE_ERROR;
    if (!ready) return STATUS_DEVICE_NOT_READY;
    ++b->reads;
    irp->IoStatus.Information = n;
    return STATUS_SUCCESS;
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
            if (!NT_SUCCESS(status)) stop(b);
            KeReleaseMutex(&b->mutex, FALSE);
        }
        lab(5, status);
    } else if (major == IRP_MJ_DEVICE_CONTROL) {
        irp->IoStatus.Information = 0;
        if (KeGetCurrentIrql() != PASSIVE_LEVEL) status = STATUS_INVALID_DEVICE_STATE;
        else {
            KeWaitForSingleObject(&b->mutex, Executive, KernelMode, FALSE, NULL);
            status = command(b, irp, sp);
            KeReleaseMutex(&b->mutex, FALSE);
        }
    } else if (major == IRP_MJ_CREATE || major == IRP_MJ_CLOSE || major == IRP_MJ_CLEANUP) {
        irp->IoStatus.Information = 0;
        status = major == IRP_MJ_CREATE && !b->live ? STATUS_DEVICE_NOT_READY : STATUS_SUCCESS;
    } else {
        if (major == IRP_MJ_PNP) {
            if (minor == IRP_MN_REMOVE_DEVICE || minor == IRP_MN_STOP_DEVICE ||
                minor == IRP_MN_SURPRISE_REMOVAL) {
                KeWaitForSingleObject(&b->mutex, Executive, KernelMode, FALSE, NULL);
                stop(b);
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
    status = IoRegisterDeviceInterface(physical, &v2LabInterface, NULL, &b->path);
    if (NT_SUCCESS(status)) {
        b->lower = IoAttachDeviceToDeviceStack(dev, physical);
        if (b->lower) {
            dev->Flags |= DO_POWER_PAGABLE;
            dev->Flags &= ~DO_DEVICE_INITIALIZING;
            lab(1, 0);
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
    if (!lab(0, 0)) return STATUS_NO_SUCH_DEVICE;
    for (unsigned i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; ++i) driver->MajorFunction[i] = dispatch;
    driver->DriverExtension->AddDevice = attach;
    driver->DriverUnload = unload;
    return STATUS_SUCCESS;
}
