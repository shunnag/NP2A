/* Appended to hostdrv.c in the temporary device test only.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#if defined(CPUCORE_IA32)
#define check_hostdrv check_hostdrv_ia32
#define HD_DIRECTORY "share-ia32"
#else
#define check_hostdrv check_hostdrv_i286
#define HD_DIRECTORY "share-i286"
#endif
#define HD_CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "HOSTDRV line %d: %s failed\n", __LINE__, #expr); return 0; \
} } while (0)

/* Recreate the DOS resident program's records in conventional memory.
 * The interrupt handler must update the saved flags as well as the SFT. */
enum { HD_SEG = 0x4000, HD_SDA = 0x100, HD_CDS = 0x800, HD_SFT = 0x900, HD_DTA = 0xa00 };

static int hd_call(UINT8 op, _SFTREC *sft, unsigned count)
{
    IF4INTR regs = {0};
    STOREINTELWORD(regs.es, HD_SEG);
    STOREINTELWORD(regs.di, HD_SFT);
    STOREINTELWORD(regs.ax, 0x1100 | op);
    STOREINTELWORD(regs.cx, count);
    STOREINTELWORD(regs.flag, C_FLAG);
    MEMR_WRITES(CPU_SS, CPU_BP, &regs, sizeof regs);
    MEMR_WRITES(HD_SEG, HD_SFT, sft, sizeof *sft);
    CPU_FLAG |= C_FLAG;  /* regular file */
    hostdrv_intr(NULL, 0);
    if (!(CPU_FLAG & Z_FLAG)) return -1;  /* chained */
    MEMR_READS(CPU_SS, CPU_BP, &regs, sizeof regs);
    MEMR_READS(HD_SEG, HD_SFT, sft, sizeof *sft);
    int error = LOADINTELWORD(regs.ax);
    if (!!(regs.flag[0] & C_FLAG) != !!error) return -1;
    if (!error && op == 0x17 && !!(CPU_FLAG & C_FLAG) != !!(sft->open_mode[1] & 0x80)) return -1;
    return error;
}

static int hd_dos(unsigned major)
{
    IF4DOS drive = {0};
    drive.drive_no = 3;
    drive.dosver_major = major;
    drive.dosver_minor = major == 3 ? 30 : 0;
    STOREINTELWORD(drive.sda_off, HD_SDA);
    STOREINTELWORD(drive.sda_seg, HD_SEG);
    REALPTR ptr;
    STOREINTELWORD(ptr.off, 0);
    STOREINTELWORD(ptr.seg, HD_SEG);
    MEMR_WRITES(IF4DOSPTR_SEG, IF4DOSPTR_OFF, &ptr, sizeof ptr);
    MEMR_WRITES(HD_SEG, 0, &drive, sizeof drive);
    hostdrv_mount(NULL, 0);
    HD_CHECK(hostdrv_ismounted() && hostdrv.stat.dosver_major == major);
    _SDACDS records = {0};
    _INTRST view = {0};
    setup_ptrs(&view, &records);
    memcpy(view.root_path, ROOTPATH, ROOTPATH_SIZE);
    memcpy(view.filename_ptr - ROOTPATH_SIZE + 1, ROOTPATH, ROOTPATH_SIZE);
    memcpy(view.filename_ptr + 1, "CHECK.TXT", 10);
    memcpy(view.fcbname_ptr, "CHECK   TXT", 11);
    REALPTR *cds = major == 3 ? &records.ver3.sda.cdsptr : &records.ver4.sda.cdsptr;
    STOREINTELWORD(cds->off, HD_CDS);
    STOREINTELWORD(cds->seg, HD_SEG);
    REALPTR *dta = major == 3 ? &records.ver3.sda.current_dta : &records.ver4.sda.current_dta;
    STOREINTELWORD(dta->off, HD_DTA);
    STOREINTELWORD(dta->seg, HD_SEG);
    store_sda_currcds(&records);

    /* An explicit mode must survive CREATE. Preserve FCB semantics and
     * the DOS 4+ zero mode, including rejection of a subsequent write. */
    np2cfg.hdrvacc = HDFMODE_READ | HDFMODE_WRITE;
    const UINT16 modes[] = {1, 2, 0x8000, 8, 0};
    const UINT16 dos3[] = {1, 2, 0x80f0, 10, 2};
    const UINT16 later[] = {1, 2, 0x80f0, 8, 0};
    for (unsigned i = 0; i < NELEMENTS(modes); ++i) {
        _SFTREC sft = {0};
        STOREINTELWORD(sft.handle_count, 1);
        STOREINTELWORD(sft.open_mode, modes[i]);
        HD_CHECK(hd_call(0x17, &sft, 0) == ERR_NOERROR);
        const UINT16 want = major == 3 ? dos3[i] : later[i];
        if (modes[i] == 0 || modes[i] == 8) {
            UINT8 bytes[] = {'D','O','S','3'};
            MEMR_WRITES(HD_SEG, HD_DTA, bytes, sizeof bytes);
            /* Recheck host permission even on an already open handle. */
            np2cfg.hdrvacc = HDFMODE_READ;
            HD_CHECK(hd_call(9, &sft, sizeof bytes) == ERR_ACCESSDENIED);
            HD_CHECK(!LOADINTELDWORD(sft.file_pos));
            np2cfg.hdrvacc |= HDFMODE_WRITE;
            int result = hd_call(9, &sft, sizeof bytes);
            if (result != (major == 3 ? ERR_NOERROR : ERR_ACCESSDENIED)) {
                fprintf(stderr, "DOS %u CREATE mode %04x, WRITE error %d\n",
                        major, (unsigned)LOADINTELWORD(sft.open_mode), result);
                return 0;
            }
            HD_CHECK(LOADINTELDWORD(sft.file_pos) == (major == 3 ? sizeof bytes : 0));
        }
        HD_CHECK(LOADINTELWORD(sft.open_mode) == want);
        HD_CHECK(hd_call(6, &sft, 0) == ERR_NOERROR);
    }
    if (major == 3) {
        _SFTREC sft = {0};
        STOREINTELWORD(sft.handle_count, 1);
        np2cfg.hdrvacc = HDFMODE_READ;
        HD_CHECK(hd_call(0x17, &sft, 0) == ERR_ACCESSDENIED);
        np2cfg.hdrvacc |= HDFMODE_WRITE;
        HD_CHECK(hd_call(0x16, &sft, 0) == ERR_NOERROR);
        HD_CHECK(!LOADINTELWORD(sft.open_mode) && LOADINTELDWORD(sft.file_size) == 4);
        HD_CHECK(hd_call(9, &sft, 4) == ERR_ACCESSDENIED);
        UINT8 data[4] = {0};
        MEMR_WRITES(HD_SEG, HD_DTA, data, sizeof data);
        HD_CHECK(hd_call(8, &sft, 4) == ERR_NOERROR);
        MEMR_READS(HD_SEG, HD_DTA, data, sizeof data);
        HD_CHECK(!memcmp(data, "DOS3", 4));
        HD_CHECK(hd_call(6, &sft, 0) == ERR_NOERROR);
    }
    hostdrv_unmount(NULL, 0);
    return 1;
}

__attribute__((visibility("default"))) int check_hostdrv(const char *temporary)
{
    /* Last test before shutdown. No need to assume a particular
     * enabled flag when the guest has no redirector installed. */
    HD_CHECK(!hostdrv_ismounted());
    HD_CHECK(strlen(temporary) + sizeof("/" HD_DIRECTORY) <= NELEMENTS(np2cfg.hdrvroot));
    file_cpyname(np2cfg.hdrvroot, temporary, NELEMENTS(np2cfg.hdrvroot));
    file_setseparator(np2cfg.hdrvroot, NELEMENTS(np2cfg.hdrvroot));
    file_catname(np2cfg.hdrvroot, HD_DIRECTORY, NELEMENTS(np2cfg.hdrvroot));
    np2cfg.hdrvenable = 1;
    CPU_SS = HD_SEG;
    CPU_BP = 0xb00;
    HD_CHECK(hd_dos(5) && hd_dos(3));
    np2cfg.hdrvroot[0] = 0;
    np2cfg.hdrvenable = np2cfg.hdrvacc = 0;
    return 1;
}
