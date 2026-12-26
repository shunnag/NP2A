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

/* Private leaf, provided only by the explicitly armed disposable core. */
static int driver_event(unsigned stage, unsigned detail)
{
    unsigned a = 0x52535632, b = 0x3257464d, c = stage, d = detail;
    __asm__ volatile("cpuid" : "+a"(a), "+b"(b), "+c"(c), "+d"(d) : : "memory");
    return a == 0x52535633 && b == 0x52535632;
}

#define RSV2_TEST
#define RSV2_INTERFACE v2LabInterface
#include "../../../Guest/Windows2000/Voodoo2/wdm.h"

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
    if (!b->live || !driver_event(6, code)) return STATUS_DEVICE_NOT_READY;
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
