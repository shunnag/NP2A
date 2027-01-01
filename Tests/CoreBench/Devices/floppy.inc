/* PC-98 INT 1Bh on a newly created raw floppy image in a private machine.
 * Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#if defined(CPUCORE_IA32)
#define check_floppy check_floppy_ia32
#define FDD_TEST_ARCH "ia32"
#else
#define check_floppy check_floppy_i286
#define FDD_TEST_ARCH "i286"
#endif
#define FD_TEST(x) do { if (!(x)) { \
    fprintf(stderr, "INT 1B FD line %d: %s failed\n", __LINE__, #x); return 0; \
} } while (0)
static int floppy_command(UINT ax, UINT bx, UINT cx, UINT dx, UINT bp, UINT status)
{
    UINT flags = 0x6ad6 | (status < 0x20);
    CPU_AX = ax;
    CPU_BX = bx;
    CPU_CX = cx;
    CPU_DX = dx;
    CPU_BP = bp;
    CPU_ES = 0x3000;
    ES_BASE = 0x30000;
    CPU_SS = 0x2000;
    CPU_SP = 0x700;
    MEMR_WRITE16(CPU_SS, CPU_SP + 4, flags);
    bios0x1b();
    if (CPU_AH != status) {
        fprintf(stderr, "Floppy AX=%04x BX=%04x CX=%04x DX=%04x AH=%02x expected=%02x\n",
                ax, bx, cx, dx, CPU_AH, status);
        return 0;
    }
    FD_TEST(MEMR_READ16(CPU_SS, CPU_SP + 4) == (flags ^ 1));
    return 1;
}

static int floppy_id(unsigned head, unsigned c, unsigned h, unsigned r, unsigned n)
{
    const UINT8 expected[] = { (UINT8)(head << 2), 0, 0, (UINT8)c, (UINT8)h, (UINT8)r, (UINT8)n };
    FD_TEST(fdc.bufcnt == 7);
    if (memcmp(fdc.buf, expected, sizeof expected)) {
        for (size_t i = 0; i < sizeof expected; i++) {
            fprintf(stderr, "FD result[%zu]=%02x expected=%02x\n", i, fdc.buf[i], expected[i]);
        }
        return 0;
    }
    FD_TEST(fdc.hd == head);
    return 1;
}

/* No disk is required to set these masks. AL does not select a unit. */
static int floppy_modes(const char *path)
{
    mem[MEMB_F2DD_MODE] = 0x7c;
    mem[MEMB_F2HD_MODE] = 0xff;
    fdc.chgreg = 3;
    fdc.us = 3;
    fdc.hd = 1;
    for (int lo = 0; lo < 16; lo++) {
        for (int hi = 0; hi < 16; hi++) {
            UINT8 saved = mem[MEMB_F2HD_MODE];
            FD_TEST(floppy_command(0x0e10 | lo, 0, 0, 0, 0, 0));
            FD_TEST(mem[MEMB_F2HD_MODE] == ((saved & 0xf0) | lo));
            FD_TEST(floppy_command(0x8e10 | hi, 0, 0, 0, 0, 0));
            FD_TEST(mem[MEMB_F2HD_MODE] == (hi * 16 + lo));
            FD_TEST(fdc.us == 3 && fdc.hd == 1 && fdc.chgreg == 3 && mem[MEMB_F2DD_MODE] == 0x7c);
        }
    }
    fdc.chgreg = 0;
    FD_TEST(floppy_command(0x0e10, 0, 0, 0, 0, 0x40));
    FD_TEST(mem[MEMB_F2HD_MODE] == 0xff && mem[MEMB_F2DD_MODE] == 0x7c);
    fdc.chgreg = 3;
    FD_TEST(floppy_command(0x0e15, 0, 0, 0, 0, 0));
    FD_TEST(floppy_command(0x8e1a, 0, 0, 0, 0, 0));
    FD_TEST(mem[MEMB_F2HD_MODE] == 0xa5);
    for (int i = 0; i < 4; i++) {
        FD_TEST(fdd_set(i, path, FTYPE_NONE, 0) == SUCCESS);
        FD_TEST(floppy_command(0x0410 | i, 0, 0, 0, 0, (i & 1) ? 4 : 1));
        fdd_eject(i);
    }
    mem[MEMB_F2DD_MODE] = mem[MEMB_F2HD_MODE] = 0xff;
    return 1;
}

/* Standard MFM media. Compare the entire image, including guard sectors. */
static int floppy_media(const char *root, UINT n, UINT eot, UINT unit)
{
    static UINT8 disk[77 * 2 * 8 * 1024];
    UINT bytes = 128u << n;
    UINT size = ((n == 2) ? 160 : 154) * eot * bytes;
    char path[1024];
    int len = snprintf(path, sizeof path, "%s/fd-" FDD_TEST_ARCH "-%u-%u.hdm", root, n, eot);
    FD_TEST(len > 0 && (size_t)len < sizeof path);
    FD_TEST(size <= sizeof disk);
    for (UINT i = 0; i < size; i++) disk[i] = (UINT8)(i / bytes + 17 * i);
    FILE *f = fopen(path, "wbx");
    FD_TEST(f);
    FD_TEST(fwrite(disk, 1, size, f) == size);
    FD_TEST(!fclose(f));
    if (unit == 0x10) FD_TEST(floppy_modes(path));
    fdc.chgreg = 3;
    fdc.eot = (UINT8)eot;
    FD_TEST(fdd_set(0, path, FTYPE_NONE, 0) == SUCCESS);
    UINT cx = n << 8;
    UINT8 *buf = mem + 0x30000;
    for (int mt = 0; mt < 2; mt++) {
        for (int head = 0; head < 2; head++) {
            UINT ax = (mt << 15) | 0x5000 | unit;
            UINT dx = (head << 8) | eot;
            UINT next_c = !mt || head;
            UINT next_h = head ^ mt;
            for (int verify = 0; verify < 2; verify++) {
                UINT cmd = ax | (verify ? 0x100 : 0x600);
                memset(buf, 0x6e, 2 * bytes + 2);
                FD_TEST(floppy_command(cmd, bytes, cx, dx - 1, 0, 0));
                FD_TEST(floppy_id(head, 0, head, eot, n));
                FD_TEST(floppy_command(cmd, bytes, cx, dx, 0, 0));
                FD_TEST(floppy_id(head, next_c, next_h, 1, n));
                FD_TEST(floppy_command(cmd, bytes + 1, cx, dx, 0, next_c ? 0x30 : 0));
                if (next_c) {
                    FD_TEST((fdc.buf[0] & 0x40) && (fdc.buf[1] & 0x80));
                } else {
                    FD_TEST(floppy_id(1, 0, 1, 2, n));
                }
                UINT copied = verify ? 0 : (bytes + !next_c);
                FD_TEST(!memcmp(buf, disk + ((head + 1) * eot - 1) * bytes, copied));
                for (UINT i = copied; i < 2 * bytes + 2; i++) FD_TEST(buf[i] == 0x6e);
            }
        }
    }
    /* READ ID repeatedly on the last track. The position must wrap in
     * place for either value of the previous port command's MT bit. */
    UINT last = (n == 2) ? 79 : 76;
    for (UINT mt = 0; mt < 2; mt++) {
        for (UINT h = 0; h < 2; h++) {
            fdc.mt = (UINT8)mt;
            fdc.crcn = 0;
            for (UINT k = 0; k < 2 * eot + 2; k++) {
                UINT cmd = (k ? 0x4a00 : 0x5a00) | unit;
                FD_TEST(floppy_command(cmd, 0, last, h << 8, 0, 0));
                FD_TEST(CPU_CX == (cx | last) && CPU_DX == ((h << 8) | (k % eot + 1)));
                FD_TEST(floppy_id(h, last, h, k % eot + 1, n));
                FD_TEST(fdc.treg[0] == last);
            }
        }
    }
    /* Finish a two-sided read on side one, then ask for one extra byte. */
    UINT cylinder = 2 * eot * bytes;
    FD_TEST(floppy_command(0xd600 | unit, cylinder, cx, 1, 0, 0));
    FD_TEST(floppy_id(1, 1, 0, 1, n));
    FD_TEST(!memcmp(buf, disk, cylinder));
    buf[cylinder] = 0x7c;
    FD_TEST(floppy_command(0xd600 | unit, cylinder + 1, cx, 1, 0, 0x30));
    FD_TEST(buf[cylinder] == 0x7c);
    /* The last legal byte may lie at FFFFh. Crossing the DMA page fails. */
    FD_TEST(floppy_command(0x5600 | unit, bytes, cx, 1, 65536 - bytes, 0));
    FD_TEST(!memcmp(buf + 65536 - bytes, disk, bytes));
    FD_TEST(floppy_command(0x5600 | unit, bytes + 1, cx, 1, 65536 - bytes, 0x20));
    FD_TEST(floppy_command(0x5500 | unit, bytes + 1, cx, 1, 65536 - bytes, 0x20));
    fddfile[0].protect = 1;
    FD_TEST(floppy_command(0x5500 | unit, bytes, cx, 1, 0, 0x70));
    fddfile[0].protect = 0;
    for (int head = 0; head < 2; head++) {
        UINT at = ((head + 1) * eot - 2) * bytes;
        for (UINT i = 0; i < 2 * bytes; i++) buf[i] = (UINT8)(0x51 + i / bytes + head);
        /* A port request still enforces EOT. A later BIOS write should
         * get its own limit even if a different drive had 18 sectors. */
        memset(fdc.buf, 0x83, sizeof fdc.buf);
        fdc.C = fdc.treg[0] = 0;
        fdc.R = 1;
        fdc.H = fdc.hd = (UINT8)head;
        fdc.N = (UINT8)n;
        fdc.mf = 0x40;
        fdc.eot = (eot < 18) ? 18 : 36;
        FD_TEST(fdd_write() == FAILURE && fddlasterror == 0xc0);
        FD_TEST(floppy_command(0x5500 | unit, 37, cx, (head << 8) | (eot - 1), 0, 0));
        FD_TEST(floppy_id(head, 0, head, eot, n));
        memcpy(disk + at, buf, 37);
        memset(disk + at + 37, 0, bytes - 37);
        at += cylinder;
        FD_TEST(floppy_command(0x5500 | unit, bytes + 37, cx + 1, (head << 8) | (eot - 1), 0, 0));
        FD_TEST(floppy_id(head, 2, head, 1, n));
        memcpy(disk + at, buf, bytes + 37);
        memset(disk + at + bytes + 37, 0, bytes - 37);
        at += cylinder + bytes;
        FD_TEST(floppy_command(0x5500 | unit, bytes + 1, cx + 2, (head << 8) | eot, 0, 0x30));
        memcpy(disk + at, buf, bytes);
    }
    fdd_eject(0);
    f = fopen(path, "rb");
    FD_TEST(f);
    UINT8 actual[1024];
    for (UINT i = 0; i < size; i += bytes) {
        FD_TEST(fread(actual, 1, bytes, f) == bytes);
        FD_TEST(!memcmp(disk + i, actual, bytes));
    }
    FD_TEST(fgetc(f) == EOF && !ferror(f));
    FD_TEST(!fclose(f));
    return 1;
}

/* Last check before terminating this private core. */
__attribute__((visibility("default"))) int check_floppy(const char *root)
{
    /* The BIOS initialisation screen can still be up. Supply EOT and GPL. */
    SETBIOSMEM32(MEMD_F2HD_POINTER, 0x21000040);
    MEMR_WRITE16(0x2100, 0x40, 0x100);
    MEMR_WRITE16(0x2100, 0x108, 0x0e1a);
    MEMR_WRITE16(0x2100, 0x110, 0x1b0f);
    MEMR_WRITE16(0x2100, 0x118, 0x3508);
    pic.pi[1].imr &= ~(PIC_INT41 | PIC_INT42);
    FD_TEST(floppy_media(root, 3, 8, 0x90));
    FD_TEST(floppy_media(root, 2, 15, 0x90));
    FD_TEST(floppy_media(root, 1, 26, 0x90));
    SETBIOSMEM32(MEMD_F2DD_POINTER, 0x21000048);
    MEMR_WRITE16(0x2100, 0x48, 0x140);
    MEMR_WRITE16(0x2100, 0x150, 0x2a09);
    FD_TEST(floppy_media(root, 2, 9, 0x10));
    return 1;
}
#undef FD_TEST
#undef FDD_TEST_ARCH
#undef check_floppy
