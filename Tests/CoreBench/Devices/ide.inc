/* Appended to the temporary SxSI BIOS. An empty CD tray in the first
 * logical slot must not reject the controller-wide initialize command.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(CPUCORE_IA32)
__attribute__((visibility("default"))) int check_ide(void)
{
    const UINT16 ax = CPU_AX;
    const UINT16 disks = GETBIOSMEM16(MEMW_DISK_EQUIP);
    int ok = !!(pccore.hddif & PCHDD_IDE);
    for (unsigned drive = 0; drive < 4; ++drive) {
        CPU_AX = 0x8300 | drive;
        ok &= sasibios_operate() == 0;
        ok &= GETBIOSMEM16(MEMW_DISK_EQUIP) == disks;
    }
    CPU_AX = 0x8400;
    ok &= sasibios_operate() == 0x60; /* sense still checks media */
    CPU_AX = ax;
    return ok;
}
#endif
