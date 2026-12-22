// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Synchronous npstor v1 for the NP21/W Windows 2000 miniport. The protocol
// is described by npstor/src, NP2kai/cbus/scsiio.h and the driver's README.
// Never advertise the v2 polling feature without an asynchronous backend.
#include "rs_storage.h"
#include "rs_guest.h"
#include "bits.h"
#include <dosio.h>
#include <pccore.h>
#include <io/iocore.h>
#include <fdd/sxsi.h>
#include <statsave.h>
#include <stddef.h>
#include <stdlib.h>

enum {
    ADDRESS_PORT = 0x7ea, COMMAND_PORT = 0x7eb,
    GOOD = 1, IO_ERROR = 4, RETRY = 5, INVALID = 6, NO_DISK = 8,
    SECTOR = 512, RETRY_BYTES = 20 * 1024 * 1024,
    PAGE_BYTES = 4096, CHUNK = 128 * 1024
};

typedef struct {
    uint32_t address, armed, written;
} Controller;

// x86 SCSI_REQUEST_BLOCK. Pointers in the guest ABI are linear addresses.
typedef struct {
    uint16_t length;
    uint8_t function, status, scsi_status, path, target, lun;
    uint8_t tag, action, cdb_length, sense_length;
    uint32_t flags, size, timeout, data, reserved[5];
    uint8_t cdb[16];
} Request;

_Static_assert(sizeof(Request) == 64 && offsetof(Request, cdb) == 48 &&
               offsetof(Request, data) == 24, "32-bit SRB ABI");
_Static_assert(CPU_PAGE_SIZE == PAGE_BYTES, "review page walker");

uint8_t rs_stor_requested;
bool rs_stor_active;
static Controller controller;

// Resolve all pages before I/O. A bad tail cannot partially write a disk,
// and even a DMA into the page tables cannot retarget a later copy. The
// guest processors are serialized; no mapping survives the OUT instruction.
static bool pages(uint8_t **map, uint32_t address, unsigned size, bool write)
{
    if (!address || !size || size - 1 > UINT32_MAX - address) return false;
    uint32_t last = (address + size - 1) / PAGE_BYTES;
    for (uint32_t p = address / PAGE_BYTES; p <= last; p++) {
        uint8_t *host = guest_page(NULL, p * PAGE_BYTES, write);
        if (!host) return false;
        *map++ = host;
    }
    return true;
}

static void copy_pages(uint8_t **map, unsigned offset, void *bytes, unsigned size, bool to_guest)
{
    uint8_t *buffer = bytes;
    while (size) {
        unsigned start = offset % PAGE_BYTES;
        unsigned n = MIN(size, PAGE_BYTES - start);
        uint8_t *host = map[offset / PAGE_BYTES] + start;
        if (to_guest) memcpy(host, buffer, n);
        else memcpy(buffer, host, n);
        buffer += n;
        offset += n;
        size -= n;
    }
}

// All SCSI metadata replies fit in at most two guest pages.
static unsigned reply(Request *r, void *buffer, unsigned length)
{
    uint8_t *out[2];
    length = MIN(length, r->size);
    if (length) {
        if (length > PAGE_BYTES || !pages(out, r->data, length, true)) return INVALID;
        copy_pages(out, r->data % PAGE_BYTES, buffer, length, true);
    }
    r->size = length;
    return GOOD;
}

static void be(uint8_t *out, uint32_t value, unsigned count)
{
    while (count) {
        out[--count] = (uint8_t)value;
        value >>= 8;
    }
}

// The NEC98 disk class driver derives the partition geometry from MODE
// SENSE(6). It expects pages 1, 3, 4 in that order with these exact sizes.
static unsigned geometry(Request *r, SXSIDEV disk)
{
    uint8_t info[64] = {0};
    unsigned page = r->cdb[2] & 63;
    if (page != 63 && page != 1 && page != 3 && page != 4) return INVALID;
    unsigned n = 4;
    if (!(r->cdb[1] & 8)) {
        info[3] = 8;
        be(info + n + 1, MIN(disk->totals, 0xffffff), 3);
        be(info + n + 5, SECTOR, 3);
        n += 8;
    }
    if (page == 63 || page == 1) {
        info[n] = 1;
        info[n + 1] = 6;
        n += 8;
    }
    if (page == 63 || page == 3) {
        info[n] = 3;
        info[n + 1] = 22;
        be(info + n + 10, disk->sectors, 2);
        be(info + n + 12, SECTOR, 2);
        be(info + n + 14, 1, 2);
        n += 24;
    }
    if (page == 63 || page == 4) {
        info[n] = 4;
        info[n + 1] = 18;
        be(info + n + 2, disk->cylinders, 3);
        info[n + 5] = disk->surfaces;
        n += 20;
    }
    info[0] = (uint8_t)(n - 1);
    return reply(r, info, MIN(n, r->cdb[4]));
}

static unsigned transfer(Request *r, uint8_t unit, uint32_t lba, unsigned bytes, bool retry)
{
    // Bound scratch memory independently of the guest transfer length.
    static uint8_t bounce[CHUNK];
    uint8_t *small[CHUNK / PAGE_BYTES + 1];
    unsigned start = r->data % PAGE_BYTES;
    unsigned count = (start + bytes + PAGE_BYTES - 1) / PAGE_BYTES;
    bool writing = r->cdb[0] == 0x2a || r->cdb[0] == 0x0a;
    if (!bytes) {
        r->size = 0;
        return GOOD;
    }
    if (bytes > r->size) return INVALID;
    uint8_t **map = count <= NELEMENTS(small) ? small : malloc(count * sizeof(*map));
    if (!map) return IO_ERROR;
    unsigned result = INVALID;
    if (!pages(map, r->data, bytes, !writing)) goto done;
    // Windows 2000 EBD workaround from npstor: a BUSY request must
    // remain entirely unexecuted so that the miniport can resubmit it.
    if (writing && retry && bytes <= RETRY_BYTES && controller.written > RETRY_BYTES - bytes) {
        controller.written = 0;
        result = RETRY;
        goto done;
    }
    result = IO_ERROR;
    for (unsigned i = 0; i < bytes; ) {
        unsigned n = MIN(bytes - i, CHUNK);
        if (writing) {
            copy_pages(map, start + i, bounce, n, false);
            if (sxsi_write(unit, lba + i / SECTOR, bounce, n)) goto done;
        } else {
            if (sxsi_read(unit, lba + i / SECTOR, bounce, n)) goto done;
            copy_pages(map, start + i, bounce, n, true);
        }
        i += n;
    }
    if (writing && retry) controller.written = MIN(RETRY_BYTES, controller.written + bytes);
    r->size = bytes;
    result = GOOD;
done:
    if (map != small) free(map);
    return result;
}

static unsigned execute(Request *r, bool retry)
{
    if (r->path || r->lun || r->target >= 4) return NO_DISK;
    uint8_t unit = SXSIDRV_SCSI + r->target;
    SXSIDEV disk = sxsi_getptr(unit);
    if (!disk || !(disk->flag & SXSIFLAG_READY) || disk->devtype != SXSIDEV_HDD ||
        disk->size != SECTOR || !disk->surfaces || disk->surfaces > 15 ||
        !disk->sectors || !disk->cylinders || disk->totals <= 0 ||
        (uint64_t)disk->totals > UINT32_MAX) return NO_DISK;
    const uint8_t *cmd = r->cdb;
    if (r->function || r->cdb_length > 16 || r->cdb_length < (cmd[0] < 32 ? 6 : 10))
        return INVALID;
    switch (cmd[0]) {
    case 0x00: // TEST UNIT READY
    case 0x1e: // PREVENT/ALLOW MEDIUM REMOVAL (fixed disk)
        r->size = 0;
        return GOOD;
    case 0x12: { // INQUIRY
        if (cmd[1] & 1) return INVALID;
        uint8_t data[96] = {0, 0, 4, 2, 31};
        memcpy(data + 8, "NP2     FASTSTORAGE     1.00", 28);
        return reply(r, data, MIN(sizeof(data), cmd[4]));
    }
    case 0x1a:
        return geometry(r, disk);
    case 0x25: { // READ CAPACITY
        uint8_t data[8];
        if (r->size < sizeof(data)) return INVALID;
        be(data, disk->totals - 1, 4);
        be(data + 4, SECTOR, 4);
        return reply(r, data, sizeof(data));
    }
    case 0x08: case 0x0a: // READ/WRITE(6)
    case 0x28: case 0x2a: // READ/WRITE(10)
    case 0x2b: case 0x2f: { // SEEK, VERIFY
        bool six = cmd[0] < 32;
        uint32_t lba = six ? cmd[1] & 31u : (cmd[2] << 8) | cmd[3];
        lba = (lba << 16) | (cmd[six ? 2 : 4] << 8) | cmd[six ? 3 : 5];
        unsigned n = six ? (cmd[4] ? cmd[4] : 256) : (cmd[7] << 8) | cmd[8];
        if (cmd[0] == 0x2b) n = 1;
        if ((uint64_t)lba + n > disk->totals) return INVALID;
        if (cmd[0] == 0x2b || cmd[0] == 0x2f) {
            if (cmd[0] == 0x2f && (cmd[1] & 2)) return INVALID;
            r->size = 0;
            return GOOD;
        }
        return transfer(r, unit, lba, n * SECTOR, retry);
    }
    default:
        return INVALID;
    }
}

static void invoke(void)
{
    uint32_t args[3];
    uint8_t *map[2];
    if (!pages(map, controller.address, sizeof(args), false)) return;
    copy_pages(map, controller.address % PAGE_BYTES, args, sizeof(args), false);
    if (args[0] == UINT32_MAX) {
        if (pages(map, controller.address + 4, 4, true)) {
            uint32_t features = 0;
            copy_pages(map, (controller.address + 4) % PAGE_BYTES, &features, 4, true);
        }
        return;
    }
    if (args[0] != 1 || args[1] > 1 || !pages(map, args[2], sizeof(Request), true)) return;
    Request r;
    copy_pages(map, args[2] % PAGE_BYTES, &r, sizeof(r), false);
    if (r.length < sizeof(r)) return;
    r.scsi_status = 0;
    r.status = (uint8_t)execute(&r, !args[1]);
    copy_pages(map, args[2] % PAGE_BYTES, &r, sizeof(r), true);
}

static void IOOUTCALL storage_out(UINT port, UINT value)
{
    value &= 0xff;
    if (port == ADDRESS_PORT) {
        controller.address = (controller.address >> 8) | ((uint32_t)value << 24);
    } else {
        bool start = controller.armed && value == 1;
        controller.armed = value == 0x98;
        if (start) invoke();
    }
}

static UINT IOINPCALL storage_in(UINT port)
{
    return port == ADDRESS_PORT ? 98 : 21;
}

void rs_stor_reset(void)
{
    memset(&controller, 0, sizeof(controller));
    rs_stor_active = rs_stor_requested && (pccore.hddif & PCHDD_SCSI);
}

void rs_stor_bind(void)
{
    if (!rs_stor_active) return;
    iocore_attachinp(ADDRESS_PORT, storage_in);
    iocore_attachinp(COMMAND_PORT, storage_in);
    iocore_attachout(ADDRESS_PORT, storage_out);
    iocore_attachout(COMMAND_PORT, storage_out);
}

static uint32_t checksum(const Controller *state)
{
    uint32_t crc = rs_crc32c(UINT32_MAX, state->address, 4);
    crc = rs_crc32c(crc, state->armed, 4);
    return ~rs_crc32c(crc, state->written, 4);
}

bool rs_stor_save(STFLAGH file)
{
    uint32_t crc = checksum(&controller);
    return rs_stor_active && !statflag_write(file, &controller, sizeof(controller))
           && !statflag_write(file, &crc, sizeof(crc));
}

bool rs_stor_load(STFLAGH file, unsigned size, bool restore)
{
    Controller next;
    uint32_t crc;
    if (!rs_stor_active || size != sizeof(next) + sizeof(crc) ||
        statflag_read(file, &next, sizeof(next)) || statflag_read(file, &crc, sizeof(crc)) ||
        checksum(&next) != crc || next.armed > 1 || next.written > RETRY_BYTES) return false;
    if (restore) controller = next;
    return true;
}
