/* Real packet commands in the test build, using only generated images.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(CPUCORE_IA32)
#include <stdio.h>
#include <cbus/ideio.h>
#include <cbus/atapicmd.h>

#define CD_REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "ATAPI line %d: %s failed\n", __LINE__, #expr); return 0; \
} } while (0)

static void cd_packet(IDEDRV d, unsigned type, unsigned fields, unsigned lba, unsigned count)
{
    d->cmd = 0xa0;
    d->status = IDESTAT_BSY;
    memset(d->buf, 0, 12);
    d->buf[0] = 0xbe;
    d->buf[1] = type << 2;
    d->buf[2] = lba >> 24;
    d->buf[3] = lba >> 16;
    d->buf[4] = lba >> 8;
    d->buf[5] = lba;
    d->buf[8] = count;
    d->buf[9] = fields;
    atapicmd_a0(d);
}

static int cd_result(IDEDRV d, const UINT8 *expected, unsigned size, unsigned next, unsigned remaining)
{
    CD_REQUIRE((d->status & (IDESTAT_BSY | IDESTAT_CHK | IDESTAT_DRQ)) == IDESTAT_DRQ);
    CD_REQUIRE(!d->error && !d->sk && d->bufdir == IDEDIR_IN && !d->bufpos);
    CD_REQUIRE(d->bufsize == size && d->cy == size);
    CD_REQUIRE(d->sector == next && d->nsectors == remaining);
    CD_REQUIRE(d->buftc == (remaining ? IDETC_ATAPIREAD : IDETC_TRANSFEREND));
    for (unsigned i = 0; i < size; ++i) {
        if (d->buf[i] != expected[i]) {
            fprintf(stderr, "LBA %u byte %u expected %02x received %02x\n",
                    next - 1, i, expected[i], d->buf[i]);
            return 0;
        }
    }
    return 1;
}

static int cd_failed(IDEDRV d, UINT8 key, UINT16 asc)
{
    return (d->status & (IDESTAT_CHK | IDESTAT_DRQ | IDESTAT_BSY)) == IDESTAT_CHK &&
           d->sk == key && d->asc == asc && !d->nsectors && !d->bufsize;
}

static void cd_msf(IDEDRV d, unsigned start, unsigned end)
{
    memset(d->buf, 0, 12);
    d->buf[0] = 0xb9;
    d->buf[4] = start / 75;
    d->buf[5] = start % 75;
    d->buf[7] = end / 75;
    d->buf[8] = end % 75;
    d->buf[9] = 0xf8;
    atapicmd_a0(d);
}

__attribute__((visibility("default"))) int check_atapi(const char *dir)
{
    char path[1024];
    UINT8 raw[24][2352];
    snprintf(path, sizeof(path), "%s/test.bin", dir);
    FILE *f = fopen(path, "rb");
    CD_REQUIRE(f && fread(raw, sizeof(raw), 1, f) == 1 && !fclose(f));
    _IDEDRV d = {0};
    d.sxsidrv = 2;
    d.ctrl = IDECTRL_NIEN;
    d.media = IDEIO_MEDIA_LOADED | IDEIO_MEDIA_COMBINE;
    UINT8 previous = sxsi_getdevtype(d.sxsidrv);
    UINT8 old_ecc = np2cfg.usecdecc;
    np2cfg.usecdecc = 0;
    CD_REQUIRE(!sxsi_getfilename(d.sxsidrv));
    CD_REQUIRE(sxsi_setdevtype(d.sxsidrv, SXSIDEV_CDROM) == SUCCESS);
    snprintf(path, sizeof(path), "%s/test.cue", dir);
    CD_REQUIRE(sxsi_devopen(d.sxsidrv, path) == SUCCESS);
    cd_packet(&d, 2, 0x10, 1, 1);
    CD_REQUIRE(cd_result(&d, raw[1] + 16, 2048, 2, 0));
    cd_packet(&d, 0, 0xf8, 1, 3);
    CD_REQUIRE(cd_result(&d, raw[1], 2352, 2, 2));
    atapi_dataread(&d);
    CD_REQUIRE(cd_result(&d, raw[2], 2352, 3, 1));
    atapi_dataread(&d);
    CD_REQUIRE(cd_result(&d, raw[3], 2352, 4, 0));
    cd_packet(&d, 2, 0xa0, 12, 2);
    CD_REQUIRE(cd_result(&d, raw[12], 16, 13, 1));
    atapi_dataread(&d);
    CD_REQUIRE(cd_result(&d, raw[13], 16, 14, 0));
    cd_packet(&d, 2, 0x60, 7, 1);
    CD_REQUIRE(cd_result(&d, raw[7] + 12, 4, 8, 0));
    cd_packet(&d, 2, 0x18, 8, 1);
    CD_REQUIRE(cd_result(&d, raw[8] + 16, 2336, 9, 0));
    cd_packet(&d, 3, 0x10, 17, 1);
    CD_REQUIRE(cd_result(&d, raw[17] + 16, 2336, 18, 0));
    cd_packet(&d, 4, 0x40, 18, 1);
    CD_REQUIRE(cd_result(&d, raw[18] + 16, 8, 19, 0));
    cd_packet(&d, 4, 0x10, 18, 1);
    CD_REQUIRE(cd_result(&d, raw[18] + 24, 2048, 19, 0));
    cd_packet(&d, 4, 0x18, 18, 1);
    CD_REQUIRE(cd_result(&d, raw[18] + 24, 2328, 19, 0));
    cd_packet(&d, 5, 0x10, 19, 1);
    CD_REQUIRE(cd_result(&d, raw[19] + 24, 2328, 20, 0));
    cd_packet(&d, 0, 0xf8, 19, 2);
    CD_REQUIRE(cd_result(&d, raw[19], 2352, 20, 1));
    atapi_dataread(&d);
    CD_REQUIRE(cd_result(&d, raw[20], 2352, 21, 0));
    cd_packet(&d, 1, 0x10, 21, 2);
    CD_REQUIRE(cd_result(&d, raw[21], 2352, 22, 1));
    atapi_dataread(&d);
    CD_REQUIRE(cd_result(&d, raw[22], 2352, 23, 0));
    cd_msf(&d, 151, 153);
    CD_REQUIRE(cd_result(&d, raw[1], 2352, 2, 1));
    atapi_dataread(&d);
    CD_REQUIRE(cd_result(&d, raw[2], 2352, 3, 0));
    d.damsfbcd = 1;
    cd_msf(&d, 150 + 0x12, 150 + 0x13);
    CD_REQUIRE(cd_result(&d, raw[12], 2352, 13, 0));
    d.damsfbcd = 0;
    cd_msf(&d, 149, 150);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_ILLEGAL_REQUEST, 0x21));
    cd_msf(&d, 150, 150);
    CD_REQUIRE(!(d.status & (IDESTAT_DRQ | IDESTAT_CHK | IDESTAT_BSY)));
    cd_packet(&d, 2, 0, 0, 1);
    CD_REQUIRE(!(d.status & (IDESTAT_DRQ | IDESTAT_CHK | IDESTAT_BSY)));
    cd_packet(&d, 6, 0x10, 1, 1);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_ILLEGAL_REQUEST, 0x24));
    cd_packet(&d, 2, 0x10, 21, 1);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_ILLEGAL_REQUEST, 0x64));
    cd_packet(&d, 0, 0xf8, 23, 2);
    CD_REQUIRE(cd_result(&d, raw[23], 2352, 24, 1));
    atapi_dataread(&d);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_ILLEGAL_REQUEST, 0x21));
    cd_packet(&d, 0, 0xf8, 0xffffffffu, 1);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_ILLEGAL_REQUEST, 0x21));
    np2cfg.usecdecc = 1;
    cd_packet(&d, 2, 0x10, 1, 2);
    CD_REQUIRE(cd_result(&d, raw[1] + 16, 2048, 2, 1));
    atapi_dataread(&d);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_MEDIUM_ERROR, 0x11));
    cd_packet(&d, 4, 0xf8, 18, 1);
    CD_REQUIRE(cd_result(&d, raw[18], 2352, 19, 0));
    /* P alone, Q alone and a byte outside the EDC. Errors must
       terminate a transfer even when only user data was requested. */
    cd_packet(&d, 2, 0x10, 3, 3);
    CD_REQUIRE(cd_result(&d, raw[3] + 16, 2048, 4, 2));
    atapi_dataread(&d);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_MEDIUM_ERROR, 0x11));
    for (unsigned lba = 4; lba <= 8; ++lba) {
        cd_packet(&d, 2, 0xf8, lba, 1);
        CD_REQUIRE(cd_failed(&d, ATAPI_SK_MEDIUM_ERROR, 0x11));
    }
    cd_msf(&d, 156, 157);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_MEDIUM_ERROR, 0x11));
    cd_packet(&d, 2, 0x10, 9, 1);
    CD_REQUIRE(cd_result(&d, raw[9] + 16, 2048, 10, 0));
    /* These formats do not have the Mode 1 / XA Form 1 parity. */
    cd_packet(&d, 3, 0xf8, 17, 1);
    CD_REQUIRE(cd_result(&d, raw[17], 2352, 18, 0));
    cd_packet(&d, 5, 0xf8, 19, 1);
    CD_REQUIRE(cd_result(&d, raw[19], 2352, 20, 0));
    cd_packet(&d, 1, 0xf8, 21, 1);
    CD_REQUIRE(cd_result(&d, raw[21], 2352, 22, 0));
    np2cfg.usecdecc = 0;
    for (unsigned lba = 4; lba <= 8; ++lba) {
        cd_packet(&d, 2, 0xf8, lba, 1);
        CD_REQUIRE(cd_result(&d, raw[lba], 2352, lba + 1, 0));
    }
    cd_packet(&d, 2, 0x12, 1, 1); /* C2 pointers unavailable */
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_ILLEGAL_REQUEST, 0x24));
    cd_packet(&d, 2, 0x90, 1, 1); /* sync cannot skip the header */
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_ILLEGAL_REQUEST, 0x24));
    cd_packet(&d, 2, 0x40, 1, 1); /* no XA subheader */
    CD_REQUIRE(!(d.status & (IDESTAT_DRQ | IDESTAT_CHK | IDESTAT_BSY)));
    cd_packet(&d, 2, 0xf8, 4, 2);
    CD_REQUIRE(cd_result(&d, raw[4], 2352, 5, 1));
    /* A new READ(10) interrupts this packet and must use 2048 bytes. */
    memset(d.buf, 0, 12);
    d.buf[0] = 0x28;
    d.buf[5] = 3;
    d.buf[8] = 1;
    atapicmd_a0(&d);
    CD_REQUIRE(cd_result(&d, raw[3] + 16, 2048, 4, 0));
    cd_packet(&d, 0, 0xf8, 1, 2);
    sxsi_devclose(d.sxsidrv);
    atapi_dataread(&d);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_NOT_READY, 0x3a));
    /* A raw image without a CUE still needs a track covering its last
       sector. Use a bad in-memory offset to simulate an actual short read. */
    snprintf(path, sizeof(path), "%s/test.bin", dir);
    CD_REQUIRE(sxsi_devopen(d.sxsidrv, path) == SUCCESS);
    cd_packet(&d, 2, 0xf8, 23, 1);
    CD_REQUIRE(cd_result(&d, raw[23], 2352, 24, 0));
    np2cfg.usecdecc = 1;
    cd_packet(&d, 4, 0x10, 22, 1);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_MEDIUM_ERROR, 0x11));
    np2cfg.usecdecc = 0;
    cd_packet(&d, 4, 0x10, 22, 1);
    CD_REQUIRE(cd_result(&d, raw[22] + 24, 2048, 23, 0));
    UINT count = 0;
    CDTRK t = sxsicd_gettrk(sxsi_getptr(d.sxsidrv), &count);
    CD_REQUIRE(count == 1 && t && !t->start_offset);
    t->start_offset = sizeof(raw);
    cd_packet(&d, 2, 0xf8, 0, 1);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_ILLEGAL_REQUEST, 0x21));
    t->start_offset = 0;
    sxsi_devclose(d.sxsidrv);
    snprintf(path, sizeof(path), "%s/test.iso", dir);
    CD_REQUIRE(sxsi_devopen(d.sxsidrv, path) == SUCCESS);
    d.media = IDEIO_MEDIA_LOADED | IDEIO_MEDIA_DATA;
    np2cfg.usecdecc = 1;
    cd_packet(&d, 0, 0x10, 22, 2);
    CD_REQUIRE(cd_result(&d, raw[22] + 16, 2048, 23, 1));
    atapi_dataread(&d);
    CD_REQUIRE(cd_result(&d, raw[23] + 16, 2048, 24, 0));
    cd_packet(&d, 2, 0xf8, 0, 1);
    CD_REQUIRE(cd_failed(&d, ATAPI_SK_ILLEGAL_REQUEST, 0x24));
    np2cfg.usecdecc = old_ecc;
    sxsi_devclose(d.sxsidrv);
    CD_REQUIRE(sxsi_setdevtype(d.sxsidrv, previous) == SUCCESS);
    return 1;
}
#undef CD_REQUIRE
#endif
