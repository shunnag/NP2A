/* Only appended to the integration test build of rs/storage.c.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>

#define CHECK_STOR(expr) do { if (!(expr)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); return 0; } } while (0)

static void command_address(uint32_t value)
{
    for (unsigned i = 0; i < 4; i++)
        iocore_out8(ADDRESS_PORT, (uint8_t)(value >> (i * 8)));
}

// All three objects cross page boundaries. Use the controller's real ports.
static unsigned issue(Request *r, uint32_t cmd)
{
    uint32_t args[] = {1, cmd, 0x80403fe0u};
    r->status = 0xaa;
    memcpy(mem + 0x62ffc, args, sizeof(args));
    memcpy(mem + 0x63fe0, r, sizeof(*r));
    command_address(0x80402ffc);
    iocore_out8(COMMAND_PORT, 0x98);
    iocore_out8(COMMAND_PORT, 1);
    memcpy(r, mem + 0x63fe0, sizeof(*r));
    return r->status;
}

__attribute__((visibility("default"))) int storage_test(int phase)
{
    if (phase < 0) return !rs_stor_active;
    CHECK_STOR(rs_stor_active && iocore_inp8(ADDRESS_PORT) == 98 && iocore_inp8(COMMAND_PORT) == 21);
    if (phase == 1) {
        CHECK_STOR(controller.address == 0x12345678 && controller.armed);
        CHECK_STOR(controller.written == 512);
        iocore_out8(COMMAND_PORT, 0);
        CHECK_STOR(!controller.armed);
        return 1;
    }
    __typeof__(CPU_STATSAVE) saved = CPU_STATSAVE;
    const uint32_t mask = CPU_ADRSMASK;
    uint8_t copy[PAGE_BYTES * 7];
    memcpy(copy, mem + 0x60000, sizeof(copy));
    memset(mem + 0x60000, 0, sizeof(copy));
    CPU_CR3 = 0x60000;
    CPU_CR4 = CPU_STAT_VM86 = CPU_STAT_CPL = CPU_STAT_USER_MODE = 0;
    CPU_STAT_PAGING = 1;
    CPU_ADRSMASK = UINT32_MAX;
    const unsigned va = 0x80400000;
    memp_write32(0x60000 + (va >> 22) * 4, 0x61003);
    for (unsigned i = 2; i <= 6; i++) memp_write32(0x61000 + i * 4, 0x60003 + i * PAGE_BYTES);
    memp_write32(0x62ffc, UINT32_MAX);
    memp_write32(0x63000, UINT32_MAX);
    command_address(va + 0x2ffc);
    iocore_out8(COMMAND_PORT, 1);
    CHECK_STOR(memp_read32(0x63000) == UINT32_MAX);
    iocore_out8(COMMAND_PORT, 0x98);
    iocore_out8(COMMAND_PORT, 1);
    CHECK_STOR(memp_read32(0x63000) == 0);
    Request r = {.length = sizeof(r), .cdb_length = 6, .data = va + 0x5ff0, .size = 96};
    uint8_t *data = mem + 0x65ff0;
    r.cdb[0] = 0x12;
    r.cdb[4] = 96;
    CHECK_STOR(issue(&r, 0) == GOOD && !memcmp(data + 8, "NP2     FASTSTORAGE     1.00", 28));
    r.lun = 1;
    CHECK_STOR(issue(&r, 0) == NO_DISK);
    r.lun = 0;
    for (unsigned t = 1; t <= 255; t++) {
        r.target = t;
        CHECK_STOR(issue(&r, 0) == NO_DISK);
    }
    r.target = 0;
    r.cdb[0] = 0x1a;
    r.cdb[2] = 63;
    CHECK_STOR(issue(&r, 0) == GOOD && r.size == 64 && data[0] == 63 && data[3] == 8);
    CHECK_STOR(data[12] == 1 && data[20] == 3 && data[31] == 32 && data[32] == 2);
    CHECK_STOR(data[44] == 4 && data[48] == 8 && data[49] == 8);
    r.cdb[1] = 8;
    r.cdb[4] = 12;
    data[12] = 0xa5;
    CHECK_STOR(issue(&r, 0) == GOOD && r.size == 12 && data[0] == 55 && !data[3] && data[12] == 0xa5);
    memset(r.cdb, 0, sizeof(r.cdb));
    r.cdb_length = 10;
    r.cdb[0] = 0x25;
    CHECK_STOR(issue(&r, 0) == GOOD && r.size == 8 && !memcmp(data, "\0\0\7\xff\0\0\2\0", 8));
    r.cdb[0] = 0x2a;
    r.cdb[5] = 7;
    r.cdb[8] = 2;
    r.size = 1024;
    for (unsigned i = 0; i < 1024; i++) data[i] = (uint8_t)(i * 3 + 7);
    CHECK_STOR(issue(&r, 1) == GOOD && controller.written == 0);
    memset(data, 0xcc, 1024);
    memp_write32(0x61018, 0);
    CHECK_STOR(issue(&r, 0) == INVALID);
    r.cdb[0] = 0x28;
    memp_write32(0x61018, 0x66001);
    CHECK_STOR(issue(&r, 0) == INVALID && data[0] == 0xcc);
    memp_write32(0x61018, 0x66003);
    CHECK_STOR(issue(&r, 0) == GOOD);
    for (unsigned i = 0; i < 1024; i++) CHECK_STOR(data[i] == (uint8_t)(i * 3 + 7));
    r.cdb[0] = 0x2a;
    r.cdb[4] = 8;
    CHECK_STOR(issue(&r, 0) == INVALID);
    r.cdb[4] = 0;
    r.size = 1023;
    CHECK_STOR(issue(&r, 0) == INVALID);
    r.size = 1024;
    r.data = 0xfffffff0u;
    CHECK_STOR(issue(&r, 0) == INVALID);
    r.data = va + 0x5ff0;
    CPU_STAT_CPL = 3;
    CHECK_STOR(issue(&r, 0) == 0xaa);
    CPU_STAT_CPL = 0;
    CHECK_STOR(issue(&r, 2) == 0xaa);
    r.cdb[0] = 0x0a;
    r.cdb_length = 6;
    r.cdb[3] = 7;
    r.cdb[4] = 1;
    data[0] = 0xba;
    controller.written = RETRY_BYTES;
    CHECK_STOR(issue(&r, 0) == RETRY && controller.written == 0);
    r.cdb[0] = 8;
    CHECK_STOR(issue(&r, 0) == GOOD && data[0] == 7);
    r.cdb[0] = 0x0a;
    data[0] = 0xbc;
    CHECK_STOR(issue(&r, 0) == GOOD && controller.written == 512);
    r.cdb[0] = 8;
    data[0] = 0;
    CHECK_STOR(issue(&r, 0) == GOOD && data[0] == 0xbc);
    // Exercise READ(6)'s count of zero (256 sectors), a 257-sector
    // transfer crossing the scratch buffer, and the exact disk boundary.
    // Alias these logical pages deliberately to keep the fixture small.
    for (unsigned i = 6; i < 40; ++i) memp_write32(0x61000 + i * 4, 0x66003);
    memset(mem + 0x66000, 0x54, PAGE_BYTES);
    memset(r.cdb, 0, sizeof(r.cdb));
    r.data = va + 0x6000;
    r.size = 257 * SECTOR;
    r.cdb_length = 10;
    r.cdb[0] = 0x2a;
    r.cdb[4] = 6;
    r.cdb[5] = 255;
    r.cdb[7] = 1;
    r.cdb[8] = 1;
    CHECK_STOR(issue(&r, 1) == GOOD);
    r.cdb[8]++;
    r.size += SECTOR;
    CHECK_STOR(issue(&r, 1) == INVALID);
    memset(mem + 0x66000, 0, PAGE_BYTES);
    memset(r.cdb, 0, sizeof(r.cdb));
    r.cdb_length = 6;
    r.cdb[0] = 8;
    r.cdb[2] = 7;
    CHECK_STOR(issue(&r, 0) == GOOD && r.size == 256 * SECTOR);
    for (unsigned i = 0; i < PAGE_BYTES; i++) CHECK_STOR(mem[0x66000 + i] == 0x54);
    command_address(0x12345678);
    iocore_out8(COMMAND_PORT, 0x98);
    memcpy(mem + 0x60000, copy, sizeof(copy));
    CPU_STATSAVE = saved;
    CPU_ADRSMASK = mask;
    return 1;
}
