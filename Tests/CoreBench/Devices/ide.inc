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

/* A SCSI-only boot has no earlier SASI or IDE command to yield to the
 * keyboard interrupt. Use a valid BIOS slot and no disk I/O. */
__attribute__((visibility("default"))) int
#if defined(CPUCORE_IA32)
check_scsi_boot_ia32(void)
#else
check_scsi_boot_i286(void)
#endif
{
    const UINT16 ax = CPU_AX;
    const SINT32 clocks = CPU_REMCLOCK;
    const UINT8 interfaces = pccore.hddif;
    const UINT8 tab = keystat.ref[0x0f], enter = keystat.ref[0x1c];
    const int wait = sxsi_workaround_bootwait;
    const UINT8 disks = mem[MEMB_DISK_EQUIPS];
    UINT8 table[32];
    memcpy(table, mem + 0x460, sizeof table);
    int ok = 1;

    pccore.hddif = PCHDD_SCSI;
    sxsi_workaround_bootwait = 3;
    CPU_REMCLOCK = 700;
    keystat.ref[0x1c] = NKEYREF_NC;
    keystat.ref[0x0f] = NKEYREF_USER;
    CPU_AX = 0x042f; /* invalid unit */
    ok &= scsibios_operate() == 0x60;
    CPU_AX = 0x8320; /* controller initialization */
    ok &= scsibios_operate() == 0;
    ok &= CPU_REMCLOCK == 700 && sxsi_workaround_bootwait == 3;
    CPU_AX = 0x0720; /* retract, held Tab */
    ok &= scsibios_operate() == 0;
    ok &= CPU_REMCLOCK == -1 && sxsi_workaround_bootwait == 2;
    CPU_REMCLOCK = 700;
    CPU_AX = 0x0420; /* sense ends the wait but keeps Tab down */
    ok &= scsibios_operate() == 0;
    ok &= CPU_REMCLOCK == -1 && sxsi_workaround_bootwait == 0;
    ok &= keystat.ref[0x0f] == NKEYREF_USER;
    CPU_REMCLOCK = 700;
    ok &= scsibios_operate() == 0 && CPU_REMCLOCK == 700;

    keystat.ref[0x0f] = NKEYREF_NC;
    sxsi_workaround_bootwait = 2;
    ok &= scsibios_operate() == 0;
    ok &= CPU_REMCLOCK == 700 && sxsi_workaround_bootwait == 1;
    keystat.ref[0x1c] = NKEYREF_USER;
    ok &= scsibios_operate() == 0;
    ok &= CPU_REMCLOCK == -1 && sxsi_workaround_bootwait == 0;
    ok &= keystat.ref[0x1c] == NKEYREF_NC;

    /* A nearer frame edge cannot substitute for IRQ1. Charge only a
     * real pending character and preserve an existing CPU overrun. */
    const _NEVENT saved = g_nevent;
    const _KEYBRD keys = keybrd;
    const SINT32 base = CPU_BASECLOCK;
    keystat.ref[0x1c] = NKEYREF_NC;
    keystat.ref[0x0f] = NKEYREF_USER;
    sxsi_workaround_bootwait = 4;
    CPU_AX = 0x0720;
    nevent_allreset();
    CPU_BASECLOCK = CPU_REMCLOCK = 700;
    nevent_set(NEVENT_FLAMES, 700, screenvsync, NEVENT_ABSOLUTE);
    nevent_set(NEVENT_KEYBOARD, 1000, keyboard_callback, NEVENT_ABSOLUTE);
    keybrd.xferclock = 1000;
    keybrd.buffers = 1;
    ok &= scsibios_operate() == 0 && CPU_REMCLOCK == -301;
    ok &= g_nevent.level[0] == NEVENT_FLAMES && g_nevent.level[1] == NEVENT_KEYBOARD;
    CPU_REMCLOCK = 700;
    keybrd.xferclock = 999;
    ok &= scsibios_operate() == 0 && CPU_REMCLOCK == -1;
    keybrd.xferclock = 1000;
    keybrd.buffers = 0;
    CPU_REMCLOCK = 700;
    ok &= scsibios_operate() == 0 && CPU_REMCLOCK == -1;
    CPU_REMCLOCK = -132;
    ok &= scsibios_operate() == 0 && CPU_REMCLOCK == -132;
    ok &= sxsi_workaround_bootwait == 0;
    g_nevent = saved;
    keybrd = keys;
    CPU_BASECLOCK = base;

    memcpy(mem + 0x460, table, sizeof table);
    mem[MEMB_DISK_EQUIPS] = disks;
    keystat.ref[0x0f] = tab;
    keystat.ref[0x1c] = enter;
    pccore.hddif = interfaces;
    sxsi_workaround_bootwait = wait;
    CPU_REMCLOCK = clocks;
    CPU_AX = ax;
    return ok;
}
