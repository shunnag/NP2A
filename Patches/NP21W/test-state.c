/* Small in-memory test fixture for the proposed NP21/W patch.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t UINT8;
typedef uint16_t UINT16, OEMCHAR;
typedef uint32_t UINT32, uint32_t_, UINT;
#define SUPPORT_PC9821
#define SUPPORT_PCI
#include "pci.inc"

typedef struct { struct { size_t size; } hdr; uint8_t data[sizeof(_PCIDEV)]; } State, *STFLAGH;
typedef struct { void *arg1; size_t arg2; } SFENTRY;
static _PCIDEV pcidev;
static State file;
static int fail_alloc;
#define STATFLAG_FAILURE (-1)
#define _MALLOC(n, label) (fail_alloc ? NULL : malloc(n))
#define _MFREE(p) free(p)
#define min(a,b) ((a) < (b) ? (a) : (b))

static int statflag_write(STFLAGH f, const void *data, size_t size)
{
    assert(size <= sizeof(f->data));
    memcpy(f->data, data, size);
    f->hdr.size = size;
    return 0;
}
static int statflag_read(STFLAGH f, void *data, size_t size)
{
    assert(size <= f->hdr.size);
    memcpy(data, f->data, size);
    return 0;
}
#include "common.inc"

typedef struct {
    uint8_t cirrus_bltbuf[8192], *cirrus_srcptr, *cirrus_srcptr_end;
} Transfer;
#include "cursor.inc"

static void callback(UINT32 a, UINT8 b, UINT8 c, UINT8 d, UINT32 e)
{
    (void)a; (void)b; (void)c; (void)d; (void)e;
    abort();
}

int main(void)
{
    SFENTRY pci = {&pcidev, sizeof(pcidev)};
    pcidev.enable = 1;
    for (unsigned i = 0; i < PCI_DEVICES_MAX; ++i) {
        pcidev.devices[i].regwfn = callback;
        pcidev.devices[i].cfgreg8[7] = (UINT8)(i + 1);
    }
    fail_alloc = 1;
    assert(flagsave_common(&file, &pci) == STATFLAG_FAILURE && !file.hdr.size);
    fail_alloc = 0;
    assert(flagsave_common(&file, &pci) == 0 && file.hdr.size == sizeof(pcidev));
    for (unsigned i = 0; i < PCI_DEVICES_MAX; ++i) {
        assert(pcidev.devices[i].regwfn == callback);
        pcidev.devices[i].regwfn = NULL;
    }
    assert(!memcmp(file.data, &pcidev, sizeof(pcidev)));
    /* Simulate the old writer with pointers in every slot. */
    for (unsigned i = 0; i < PCI_DEVICES_MAX; ++i) pcidev.devices[i].regwfn = callback;
    memcpy(file.data, &pcidev, sizeof(pcidev));
    memset(&pcidev, 0, sizeof(pcidev));
    assert(!flagload_common(&file, &pci) && pcidev.enable);
    for (unsigned i = 0; i < PCI_DEVICES_MAX; ++i) {
        assert(!pcidev.devices[i].regwfn && pcidev.devices[i].cfgreg8[7] == i + 1);
    }
    UINT32 other = 42;
    SFENTRY nonpci = {&other, sizeof(other)};
    assert(!flagsave_common(&file, &nonpci) && file.hdr.size == 4);
    other = 0;
    assert(!flagload_common(&file, &nonpci) && other == 42);
    Transfer t = {0};
    uint32_t cursor[2];
    save_cursor(&t, (UINT8 *)cursor);
    assert(!cursor[0] && !cursor[1]);
    for (unsigned i = 0; i <= sizeof(t.cirrus_bltbuf); ++i) {
        t.cirrus_srcptr = t.cirrus_bltbuf + i;
        t.cirrus_srcptr_end = t.cirrus_bltbuf + sizeof(t.cirrus_bltbuf);
        save_cursor(&t, (UINT8 *)cursor);
        assert(cursor[0] == i && cursor[1] == sizeof(t.cirrus_bltbuf));
        t.cirrus_srcptr = t.cirrus_srcptr_end = NULL;
        load_cursor(&t, (UINT8 *)cursor);
        assert(t.cirrus_srcptr == t.cirrus_bltbuf + i);
        assert(t.cirrus_srcptr_end == t.cirrus_bltbuf + sizeof(t.cirrus_bltbuf));
    }
    const uint32_t bad[][2] = {{6, 5}, {0, 8193}, {UINT32_MAX, UINT32_MAX}};
    for (unsigned i = 0; i < sizeof(bad)/sizeof(*bad); ++i) {
        memcpy(cursor, bad[i], sizeof(cursor));
        load_cursor(&t, (UINT8 *)cursor);
        assert(t.cirrus_srcptr == t.cirrus_bltbuf && t.cirrus_srcptr_end == t.cirrus_bltbuf);
    }
    puts("NP21/W: 32 PCI slots, old and new records, non-PCI state and 8193 Cirrus offsets OK");
    return 0;
}
