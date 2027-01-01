/* PC-98 fixed-disk INT 1Bh and media checks in the temporary core.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#if defined(CPUCORE_IA32)
#define check_biosdisk check_biosdisk_ia32
#else
#define check_biosdisk check_biosdisk_i286
#endif
#define DISK_TEST(e) do { if (!(e)) { \
    fprintf(stderr, "INT 1B line %d: %s failed\n", __LINE__, #e); return 0; \
} } while (0)

#include <bios/bios.h>

/* Run INT 1Bh on a private logical disk. Reject stale mappings and
 * record every sector, including retries. No real image is opened. */
static struct {
    SXSIDEV dev;
    FILEPOS next, fault;
    UINT calls, chunk, failures, error, bad;
} disk_trace;

static REG8 disk_read_sector(SXSIDEV device, FILEPOS pos, UINT8 *buffer, UINT size)
{
    disk_trace.calls++;
    if (device != disk_trace.dev || disk_trace.next != pos || pos < 0 ||
        pos >= device->totals || size != disk_trace.chunk) {
        disk_trace.bad = 1;
        return 0xd0;
    }
    memset(buffer, (UINT8)(0x2f + pos), size);
    if (disk_trace.fault == pos && disk_trace.failures) {
        disk_trace.failures--;
        if (disk_trace.error < 0x20) disk_trace.next++;
        return disk_trace.error;
    }
    disk_trace.next++;
    return 0;
}

static int disk_int(UINT ax, UINT bx, UINT cx, UINT dx, FILEPOS start, UINT status, UINT calls)
{
    disk_trace.next = start;
    disk_trace.calls = disk_trace.bad = 0;
    CPU_AX = ax;
    CPU_BX = bx;
    CPU_CX = cx;
    CPU_DX = dx;
    CPU_BP = 0x123;
    CPU_ES = 0x3000;
    CPU_SS = 0x2000;
    CPU_SP = 0x700;
    /* Start with the opposite CF and set nontrivial neighbouring bits. */
    UINT flags = 0x6ad6 | (status < 0x20);
    MEMR_WRITE16(CPU_SS, CPU_SP + 4, flags);
    bios0x1b();
    if (CPU_AH != status || disk_trace.calls != calls || disk_trace.bad) {
        fprintf(stderr, "INT 1B %04x %04x %04x %04x AH=%02x wanted=%02x reads=%u/%u bad=%u\n",
                ax, bx, cx, dx, CPU_AH, status, disk_trace.calls, calls, disk_trace.bad);
        return 0;
    }
    DISK_TEST(MEMR_READ16(CPU_SS, CPU_SP + 4) == (flags ^ 1));
    DISK_TEST(CPU_AL == (ax & 0xff) && CPU_ES == 0x3000 && CPU_BP == 0x123);
    DISK_TEST(CPU_BX == bx && CPU_CX == cx && CPU_DX == dx);
    return 1;
}

static int disk_verify(SXSIDEV device, UINT drive)
{
    UINT sizes[] = {256, 512, 1024, 4096};
    static UINT8 expected[65536];
    for (UINT i = 0; i < sizeof expected; i++) expected[i] = (UINT8)(i ^ (i >> 8));
    memcpy(mem + 0x30123, expected, sizeof expected);
    device->devtype = SXSIDEV_HDD;
    device->flag = 0;
    device->cylinders = 1536;
    device->surfaces = 4;
    device->sectors = 17;
    device->totals = 1536 * 4 * 17;
    device->size = 512;
    device->read = disk_read_sector;
    disk_trace.dev = device;
    disk_trace.chunk = 512;
    UINT chs = 0x0180 | drive, rel = 0x0100 | drive;
    DISK_TEST(disk_int(chs, 512, 0, 0, 0, 0x60, 0));
    device->flag = SXSIFLAG_READY | SXSIFLAG_FILEOPENED;
    for (UINT i = 0; i < NELEMENTS(sizes); i++) {
        UINT size = sizes[i];
        disk_trace.chunk = device->size = size;
        disk_trace.failures = 0;
        DISK_TEST(disk_int(chs, 3*size, 31, 0x310, 32*68-1, 0, 3));
        DISK_TEST(disk_int(rel, 2*size, 2, 0xad01, 65538, 0, 2));
        DISK_TEST(disk_int(rel, 0, 1, 0, 1, 0, 65536/size));
        DISK_TEST(disk_int(chs, size, 1535, 0x310, device->totals-1, 0, 1));
        DISK_TEST(disk_int(chs, size, 1536, 0, 0, 0x78, 0));
        DISK_TEST(disk_int(chs, size, 0, 0x400, 0, 0x78, 0));
        DISK_TEST(disk_int(chs, size, 0, 0x11, 0, 0x78, 0));
        DISK_TEST(disk_int(chs, 2*size, 1535, 0x310, 0, 0x78, 0));
        DISK_TEST(disk_int(rel, size, device->totals-65536, 1, 0, 0x78, 0));
        disk_trace.fault = 6;
        disk_trace.error = 0xb0;
        disk_trace.failures = 1;
        DISK_TEST(disk_int(rel | 0x2000, 3*size, 5, 0, 5, 0xb0, 2));
        disk_trace.failures = 8;
        DISK_TEST(disk_int(rel, 3*size, 5, 0, 5, 0, 11));
        disk_trace.failures = 9;
        DISK_TEST(disk_int(chs, 3*size, 0, 5, 5, 0xb0, 10));
        disk_trace.error = 0xd0;
        disk_trace.failures = 1;
        DISK_TEST(disk_int(chs, 3*size, 0, 5, 5, 0xd0, 2));
        disk_trace.error = 0x08;
        disk_trace.failures = 1;
        DISK_TEST(disk_int(chs, 3*size, 0, 5, 5, 0x08, 3));
        DISK_TEST(!memcmp(mem + 0x30123, expected, sizeof expected));
    }
    device->size = disk_trace.chunk = 512;
    disk_trace.fault = 6;
    disk_trace.error = 0xb0;
    disk_trace.failures = 1;
    UINT read = 0x0600 | drive;
    DISK_TEST(disk_int(read | 0x2000, 1536, 5, 0, 5, 0xb0, 2));
    memset(expected, 0x34, 512);
    DISK_TEST(!memcmp(mem + 0x30123, expected, sizeof expected));
    disk_trace.failures = 8;
    DISK_TEST(disk_int(read | 0x80, 1536, 0, 5, 5, 0, 11));
    memset(expected + 512, 0x35, 512);
    memset(expected + 1024, 0x36, 512);
    DISK_TEST(!memcmp(mem + 0x30123, expected, sizeof expected));
    device->devtype = SXSIDEV_CDROM;
    disk_trace.failures = 1;
    DISK_TEST(disk_int(read, 1536, 5, 0, 5, 0xb0, 2));
    device->devtype = SXSIDEV_HDD;
    device->size = 0;
    DISK_TEST(disk_int(chs, 512, 0, 0, 0, 0xd0, 0));
    DISK_TEST(disk_int(read | 0x80, 512, 0, 0, 0, 0xd0, 0));
    device->size = 8192;
    DISK_TEST(disk_int(rel, 512, 0, 0, 0, 0xd0, 0));
    device->size = 512;
    disk_trace.failures = 0;
    device->cylinders = 31776;
    device->surfaces = 8;
    device->sectors = 33;
    device->totals = 31776 * 8 * 33;
    if (!drive) {
        CPU_AX = 0x8480;
        bios0x1b();
        DISK_TEST(CPU_AH == 15 && CPU_CX == 31776 && CPU_BX == 512 && CPU_DX == 0x0821);
    }
    device->cylinders = 65535;
    device->surfaces = 32;
    device->sectors = 200;
    device->totals = 65535 * 32 * 200;
    DISK_TEST(disk_int(rel, 512, 4, 0x0412, 0x04120004, 0, 1));
#if defined(SUPPORT_IDEIO_48BIT)
    if (!drive) {
        UINT count = device->totals / 65025;
        DISK_TEST(disk_int(chs, 512, count - 1, 0xfefe, count * 65025 - 1, 0, 1));
        DISK_TEST(disk_int(chs, 512, count, 0, 0, 0x78, 0));
        DISK_TEST(disk_int(chs, 512, 7, 0x00ff, 0, 0x78, 0));
        DISK_TEST(disk_int(chs, 512, 7, 0xff00, 0, 0x78, 0));
        DISK_TEST(disk_int(read | 0x80, 512, 7, 0xff00, 0, 0xd0, 0));
    } else
#endif
    {
        DISK_TEST(disk_int(chs, 512, 7, 0x03c7, (7*32+3)*200+199, 0, 1));
        DISK_TEST(disk_int(chs, 512, 65534, 0x1fc7, device->totals - 1, 0, 1));
    }
    return 1;
}

static int disk_sense(SXSIDEV dev)
{
    UINT8 *entry = mem + 0x460 + 3*4;
    UINT cylinders[] = {1024, 4095, 4096, 8192, 10256, 65535};
    UINT heads[] = {4, 8, 15, 16, 32, 255};
    dev->devtype = SXSIDEV_HDD;
    dev->flag = SXSIFLAG_READY;
    dev->size = 512;
    dev->sectors = 63;
    for (UINT i = 0; i < NELEMENTS(cylinders); i++)
    for (UINT j = 0; j < NELEMENTS(heads); j++) {
        UINT c = dev->cylinders = cylinders[i];
        UINT h = dev->surfaces = heads[j];
        dev->totals = (FILELEN)c * h * 63;
        CPU_AX = 0x03a3;
        bios0x1b();
        DISK_TEST(!CPU_AH && (mem[MEMB_DISK_EQUIPS] & 8));
        DISK_TEST(entry[0] == 63 && entry[1] == (h | ((c >> 8) & 0xf0)));
        DISK_TEST(entry[2] == (c & 255));
        DISK_TEST(entry[3] == (0x90 | ((c >> 8) & 15) | (c >= 4096 ? 64 : 0)));
        CPU_AX = 0x84a3;
        bios0x1b();
        DISK_TEST(!CPU_AH && CPU_DH == h && CPU_CX == c && CPU_DL == 63 && CPU_BX == 512);
    }
    /* Do not consult the HDI when the guest changes the work area. */
    entry[1] = 0x25;
    CPU_AX = 0x84a3;
    bios0x1b();
    DISK_TEST(!CPU_AH && CPU_DH == 5 && CPU_CX == 0x2fff);
    CPU_AX = 0x24a3;
    CPU_BX = 1024;
    CPU_CX = 0x4761;
    CPU_DX = 0x080f;
    bios0x1b();
    DISK_TEST(!CPU_AH);
    CPU_AX = 0x44a3;
    bios0x1b();
    DISK_TEST(!CPU_AH && CPU_BX == 1);
    CPU_AX = 0x84a3;
    bios0x1b();
    DISK_TEST(!CPU_AH && CPU_DX == 0x080f && CPU_CX == 0x4761 && CPU_BX == 1024);
    return 1;
}

/* The Python harness supplies a separate set of small images per CPU. */
static int disk_span(SXSIDEV d)
{
    UINT8 data[4096], before[4096];
    DISK_TEST(d->size == 512 && d->totals == 32 && d->sectors == 8);
    d->flag = SXSIFLAG_READY | SXSIFLAG_FILEOPENED;
    CPU_REMCLOCK = 200000;
    memset(before, 0xa6, sizeof before);
    memcpy(data, before, sizeof data);
    DISK_TEST(d->read(d, 31, data, 513) == 0x40);
    DISK_TEST(d->read(d, 25, data, 3585) == 0x40);
    DISK_TEST(d->read(d, -1, data, 1) == 0x40);
    DISK_TEST(d->read(d, 32, data, 1) == 0x40);
    DISK_TEST(!memcmp(data, before, sizeof data));
    DISK_TEST(d->write(d, 31, data, 513) == 0x40);
    DISK_TEST(d->write(d, 25, data, 3585) == 0x40);
    DISK_TEST(d->format(d, 25) == 0x40);
    DISK_TEST(CPU_REMCLOCK == 200000);
    DISK_TEST(d->read(d, 31, data, 512) == 0);
    for (UINT i = 0; i < 512; i++) {
        UINT n = 31*512+i;
        DISK_TEST(data[i] == (UINT8)(n*23 + (n >> 8)));
    }
    DISK_TEST(d->write(d, 1, before, 513) == 0);
    DISK_TEST(d->read(d, 1, data, 514) == 0);
    DISK_TEST(!memcmp(data, before, 513) && data[513] == (UINT8)(1025*23 + 4));
    DISK_TEST(d->format(d, 24) == 0);
    DISK_TEST(d->read(d, 24, data, 4096) == 0);
    for (UINT i = 0; i < sizeof data; i++) DISK_TEST(data[i] == 0xe5);
    DISK_TEST(CPU_REMCLOCK == 200000 - (512 + 513 + 514 + 4096 + 4096));
    return 1;
}

static int disk_backing(const char *directory)
{
    static const struct {
        const char *file;
        UINT drive, size, sectors;
    } cases[] = {
        {"test.vhd", 2, 512, 32}, {"test.hdi", 2, 512, 32},
        {"test.thd", 2, 256, 264}, {"test.slh", 2, 512, 32},
        {"test.nhd", 0x23, 512, 32}, {"test.hdd", 0x23, 256, 31},
        {"test.hdn", 0x23, 512, 401}, {"test.hds", 0x23, 512, 401},
        {"short.hdi", 2, 512, 32}, {"large.hdi", 2, 32768, 32},
        {"wide.hdi", 2, 0, 0}, {"overlap.hdi", 2, 0, 0},
        {"overlap.nhd", 0x23, 0, 0}, {"zero.hdd", 0x23, 0, 0}
    };
#if defined(CPUCORE_IA32)
    const char *cpu = "ia32";
#else
    const char *cpu = "i286";
#endif
    SINT32 clocks = CPU_REMCLOCK;
    for (UINT i = 0; i < NELEMENTS(cases); i++) {
        _SXSIDEV dev = {0};
        dev.drv = cases[i].drive;
        dev.devtype = SXSIDEV_HDD;
        int len = snprintf(dev.fname, sizeof dev.fname, "%s/%s/%s", directory, cpu, cases[i].file);
        DISK_TEST(len > 0 && len < (int)sizeof dev.fname);
        int opened = sxsihdd_open(&dev, dev.fname) == SUCCESS;
        if (opened != (cases[i].size != 0) || dev.size != cases[i].size || dev.totals != cases[i].sectors) {
            fprintf(stderr, "%s: opened=%d size=%u sectors=%lld\n", cases[i].file, opened,
                    dev.size, (long long)dev.totals);
            if (opened) dev.close(&dev);
            return 0;
        }
        if (!opened) continue;
        int ok = 1;
        if (!strcmp(cases[i].file, "test.vhd") || !strcmp(cases[i].file, "test.hdi"))
            ok = disk_span(&dev);
        if (!strcmp(cases[i].file, "short.hdi")) {
            UINT8 data[512];
            dev.flag = SXSIFLAG_READY | SXSIFLAG_FILEOPENED;
            ok = dev.read(&dev, 31, data, 512) == 0xd0;
        }
        dev.close(&dev);
        DISK_TEST(ok);
    }
    CPU_REMCLOCK = clocks;
    return 1;
}

__attribute__((visibility("default"))) int check_biosdisk(const char *directory)
{
    REGBAK regs;
    UINT16 ss = CPU_SS, sp = CPU_SP, flags = MEMR_READ16(0x2000, 0x704);
    static UINT8 saved[65536];
    int mapping = sxsi_unittbl[0], wait = sxsi_workaround_bootwait;
    UINT8 interfaces = pccore.hddif;
    UINT8 entries[32], units = mem[MEMB_DISK_EQUIPS];
    memcpy(entries, mem + 0x460, sizeof entries);
    reg_push(&regs);
    memcpy(saved, mem + 0x30123, sizeof saved);
    sxsi_unittbl[0] = 2;
    sxsi_workaround_bootwait = 0;
    int ok = disk_backing(directory);
    for (int scsi = 0; scsi < 2; scsi++) {
        pccore.hddif = scsi ? PCHDD_SCSI : PCHDD_IDE;
        SXSIDEV dev = sxsi_getptr(scsi ? 0x23 : 2);
        DISK_TEST(dev);
        _SXSIDEV old = *dev;
        ok &= disk_verify(dev, scsi ? 0x23 : 0);
        if (scsi) ok &= disk_sense(dev);
        *dev = old;
    }
    memcpy(mem + 0x30123, saved, sizeof saved);
    MEMR_WRITE16(0x2000, 0x704, flags);
    memcpy(mem + 0x460, entries, sizeof entries);
    mem[MEMB_DISK_EQUIPS] = units;
    reg_pop(&regs);
    CPU_SS = ss;
    CPU_SP = sp;
    sxsi_unittbl[0] = mapping;
    pccore.hddif = interfaces;
    sxsi_workaround_bootwait = wait;
    return ok;
}
