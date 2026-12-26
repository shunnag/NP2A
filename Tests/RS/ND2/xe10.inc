/* Appended to the temporary build of cirrus_vga.c.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#if defined(NP2A_RS)
uint8_t *rs_pixel_fixture(unsigned reject)
{
    CirrusVGAState *s = (CirrusVGAState *)cirrusvga_opaque;
    if (!s || !s->vram_ptr) return NULL;
    np2clvga.enabled = 1;
    np2clvga.gd54xxtype = CIRRUS_98ID_Xe10;
    np2clvga.VRAMWindowAddr = 0xf0000000;
    np2clvga.pciLFB_Addr = np2clvga.pciMMIO_Addr = 0;
    cirrusvga_wab_46e8 = 8;
    g_cirrus_linear_write[2] = cirrus_linear_writel;
    s->device_id = CIRRUS_ID_CLGD5434;
    s->cirrus_addr_mask = 0x1fffff;
    s->linear_mmio_mask = 0x1fff00;
    s->sr[4] = 8;
    s->sr[0x17] = 0x44;
    s->gr[0xb] = 0x24;
    s->gr[5] = 0;
    s->cirrus_srcptr = s->cirrus_srcptr_end;
    // Register once, before warming the translations. Registering an
    // MMIO range flushes both TLBs and would mask every mode check.
    static int mapped;
    if (!mapped) {
        pc98_cirrus_vga_update_memp_map();
        mapped = 1;
    }
    switch (reject) {
    case 1: s->sr[4] = 0; break;
    case 2: s->gr[0xb] = 2; break;
    case 3: s->gr[0xb] = 0x14; break;
    case 4: s->gr[5] = 5; break;
    case 5: s->cirrus_srcptr = s->vram_ptr; break;
    case 6: s->linear_mmio_mask = 0x104; break;
    case 7: s->cirrus_addr_mask = 0x1fb; break;
    case 8: s->device_id = CIRRUS_ID_CLGD5446; break;
    case 9: np2clvga.enabled = 0; break;
    case 10: np2clvga.gd54xxtype = CIRRUS_98ID_PCI; break;
    case 11: np2clvga.VRAMWindowAddr = 0xe0000000; break;
    case 12: np2clvga.pciLFB_Addr = 0xf0000000; break;
    case 13: np2clvga.pciMMIO_Addr = 0xf0000000; break;
    case 14: cirrusvga_wab_46e8 = 0; break;
    case 15: g_cirrus_linear_write[2] = NULL; break;
    }
    memset(s->vram_ptr, 0xa3, 4096);
    cirrusvga_updated = 0;
    return s->vram_ptr;
}

int rs_pixel_changed(void)
{
    return cirrusvga_updated;
}
#endif
