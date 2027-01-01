/* Appended to the private build of io/gdc.c by test-core-devices.
   Copyright (c) 2027 shunnag. MIT licence (see LICENSE). */
/* INT 18h is deliberately bypassed. Exercise both command ports. */
static void ctl_cmd(unsigned slave, unsigned cmd)
{
    if (slave) gdc_oa2(0xa2, cmd);
    else gdc_o62(0x62, cmd);
}

static void ctl_param(unsigned slave, unsigned value)
{
    if (slave) gdc_oa0(0xa0, value);
    else gdc_o60(0x60, value);
}

static unsigned ctl_status(unsigned slave)
{
    return slave ? gdc_ia0(0xa0) : gdc_i60(0x60);
}

static int check_resets(unsigned slave, unsigned advanced)
{
    GDCDATA item = slave ? &gdc.s : &gdc.m;
    GDCDATA other = slave ? &gdc.m : &gdc.s;
    UINT8 *display = slave ? &gdcs.grphdisp : &gdcs.textdisp;
    UINT8 *opposite = slave ? &gdcs.textdisp : &gdcs.grphdisp;
    const UINT8 params[8] = {0x10, 0x4e, 0x47, 0x0c, 7, 0x0d, 0x90, 0x89};
    const UINT8 resets[3] = {0, 1, 9};
    np2cfg.uPD72020 = advanced;
    for (unsigned i = 0; i < NELEMENTS(resets); i++) {
        unsigned cmd = resets[i];
        unsigned valid = !i || advanced;
        ctl_cmd(slave, 0x6b);
        ctl_cmd(!slave, 0x6b);
        ctl_cmd(!slave, 0xe0);
        GDC_TEST(other->snd == 5);
        ctl_cmd(slave, 0xe0);
        GDC_TEST((ctl_status(slave) & 7) == 1);
        GDC_TEST(item->snd == 5);
        if (slave) (void)gdc_ia2(0xa2);
        else (void)gdc_i62(0x62);
        GDC_TEST(item->snd == 4);
        gdcsub_setslavewait(900);
        ctl_cmd(slave, cmd);
        GDC_TEST(!item->snd && !item->cnt && !item->paracb);
        GDC_TEST(item->rcv == (valid ? 8 : 0));
        GDC_TEST(!!(*display & GDCSCRN_ENABLE) == (!valid || cmd == 9));
        GDC_TEST((*opposite & GDCSCRN_ENABLE) && other->snd == 5);
        GDC_TEST(!!nevent_iswork(NEVENT_GDCSLAVE) == (!slave || !valid));
        GDC_TEST(!!gdc.s_drawing == (!slave || !valid));
        GDC_TEST((ctl_status(slave) & 7) == 4);
        GDC_TEST((slave ? gdc_ia2(0xa2) : gdc_i62(0x62)) == 0xff);
        if (!valid) continue;
        for (unsigned j = 0; j < 8; j++) ctl_param(slave, params[j]);
        ctl_cmd(slave, 0x6b);
        GDC_TEST(*display & GDCSCRN_ENABLE);
        GDC_TEST(!memcmp(item->para + GDC_SYNC, params, 8));
        /* Pending PRAM data must not leak into the register file. */
        UINT8 before[16];
        memcpy(before, item->para + GDC_SCROLL, sizeof before);
        ctl_cmd(slave, 0x70);
        for (unsigned j = 0; j < 16; j++) ctl_param(slave, before[j] ^ 255);
        ctl_cmd(slave, cmd);
        GDC_TEST(!memcmp(before, item->para + GDC_SCROLL, sizeof before));
        GDC_TEST(!memcmp(item->para + GDC_SYNC, params, 8));
        ctl_param(slave, 0x06);
        ctl_param(slave, 0x26);
        ctl_cmd(slave, 0x6b);
        GDC_TEST(item->para[GDC_SYNC] == 6 && item->para[GDC_SYNC+1] == 0x26);
        GDC_TEST(!memcmp(item->para + GDC_SYNC + 2, params + 2, 6));
        ctl_cmd(slave, cmd);
        ctl_cmd(slave, 0x6b);
        GDC_TEST(item->para[GDC_SYNC] == 6 && item->para[GDC_SYNC+1] == 0x26);
        GDC_TEST((ctl_status(slave) & 7) == 4);
    }
    return 1;
}

static int check_ctl_fifo(unsigned slave)
{
    GDCDATA item = slave ? &gdc.s : &gdc.m;
    for (unsigned count = 15; count <= 16; count++) {
        ctl_cmd(slave, 0x70);
        for (unsigned j = 0; j < count; j++) ctl_param(slave, j + count);
        GDC_TEST((ctl_status(slave) & 7) == (count == 16 ? 2 : 0));
        GDC_TEST((ctl_status(slave) & 7) == 4);
        for (unsigned j = 0; j < count; j++)
            GDC_TEST(item->para[GDC_SCROLL + j] == j + count);
    }
    ctl_cmd(slave, 0x70);
    for (unsigned j = 0; j < 16; j++) ctl_param(slave, 255 - j);
    ctl_cmd(slave, 0xe0);
    GDC_TEST((ctl_status(slave) & 7) == 1 && item->snd == 5);
    for (unsigned j = 0; j < 16; j++)
        GDC_TEST(item->para[GDC_SCROLL + j] == 255 - j);
    /* A state saved by a previous build can have 32 deferred bytes.
       Keep the first 16 PRAM parameters and accept the next opcode. */
    ctl_cmd(slave, 0x70);
    for (unsigned j = 0; j < GDCCMD_MAX; j++) item->fifo[j] = (UINT16)(j + 32);
    item->cnt = GDCCMD_MAX;
    ctl_cmd(slave, 0xe0);
    GDC_TEST(item->snd == 5 && (ctl_status(slave) & 7) == 1);
    for (unsigned j = 0; j < 16; j++) GDC_TEST(item->para[GDC_SCROLL + j] == j + 32);
    return 1;
}

/* PITCH is a separate register. A later RESET/SYNC can supply the
   same AW as before and still have to undo an explicit PITCH. */
static int check_sync_pitch(unsigned slave, unsigned advanced)
{
    GDCDATA item = slave ? &gdc.s : &gdc.m;
    GDCDATA other = slave ? &gdc.m : &gdc.s;
    UINT8 *disp = slave ? &gdcs.grphdisp : &gdcs.textdisp;
    unsigned dirty = slave ? GDCSCRN_ALLDRAW2 : GDCSCRN_ALLDRAW;
    const UINT8 commands[] = {0, 0x0e, 0x0f, 1, 9};
    const UINT8 widths[] = {40, 80, 128, 254};
    const UINT8 timing[] = {3, 0x11, 0x83, 7, 0x90, 0x65};
    for (unsigned i = 0; i < NELEMENTS(commands); i++) {
        if (i >= 3 && !advanced) continue;
        for (unsigned j = 0; j < NELEMENTS(widths); j++) {
            unsigned width = widths[j];
            unsigned high = advanced && (j & 1) ? 256 : 0;
            unsigned cmd = commands[i];
            unsigned keep = GDC_PITCH_WORDS(other->para);
            for (unsigned again = 0; again < 2; again++) {
                ctl_cmd(slave, 0x47);
                ctl_param(slave, 96);
                (void)ctl_status(slave);
                ctl_cmd(slave, cmd);
                ctl_param(slave, slave ? 2 : 0x20);
                (void)ctl_status(slave);
                GDC_TEST(item->para[GDC_PITCH] == 96);
                *disp = 0;
                ctl_param(slave, width - 2);
                (void)ctl_status(slave);
                GDC_TEST(item->para[GDC_PITCH] == width);
                GDC_TEST((*disp & dirty) == dirty);
                for (unsigned n = 0; n < sizeof timing; n++)
                    ctl_param(slave, timing[n] | (n == 2 && (j & 1) ? 0x40 : 0));
                (void)ctl_status(slave);
                GDC_TEST(GDC_PITCH_WORDS(item->para) == high + width);
                GDC_TEST(GDC_PITCH_WORDS(other->para) == keep);
            }
            /* A later explicit PITCH replaces only the low byte.
               Zero or one parameter of a new list leaves that byte alone. */
            ctl_cmd(slave, 0x47);
            ctl_param(slave, 0xfe);
            (void)ctl_status(slave);
            for (unsigned n = 0; n < 2; n++) {
                ctl_cmd(slave, cmd);
                if (n) ctl_param(slave, 2);
                ctl_cmd(slave, 0x6b);
                GDC_TEST(GDC_PITCH_WORDS(item->para) == high + 254);
                GDC_TEST(GDC_PITCH_WORDS(other->para) == keep);
            }
        }
    }
    return 1;
}

static int check_vertical_pitch(unsigned advanced)
{
    const UINT8 lower[] = {0, 1, 40, 80, 127, 128, 254, 255};
    const UINT8 sync[] = {0x02,0x26,0x03,0x11,0x83,0x07,0x90,0x65};
    for (unsigned ph = 0; ph < 2; ph++) {
        ctl_cmd(1, 0);
        for (unsigned i = 0; i < 8; i++)
            ctl_param(1, sync[i] | ((i == 4 && ph) ? 0x40 : 0));
        ctl_cmd(1, 0x6b);
        /* First use the width from RESET, before any PITCH command. */
        for (unsigned i = 0; i <= NELEMENTS(lower); i++)
        for (unsigned cross = 0; cross < 2; cross++) {
            unsigned step = (i ? lower[i-1] : 40) + (advanced && ph ? 256 : 0);
            unsigned start = cross ? 0x7fff : 0x4040;
            unsigned end = start + 2*step;
            UINT8 *a = mem + VRAM_B + 2*(start & 0x3fff);
            UINT8 *b = cross && step ? mem + VRAM_R + 2*(step-1) : a + 2*step;
            unsigned save_a = LOADINTELWORD(a), save_b = LOADINTELWORD(b);
            STOREINTELWORD(a, 0);
            STOREINTELWORD(b, 0);
            if (i) {
                ctl_cmd(1, 0x47);
                ctl_param(1, lower[i-1]);
            }
            cursor_at(start, 0);
            load_mask(0xffff);
            transfer(0, 1, 0x20);
            ctl_param(1, 255);
            ctl_param(1, 255);
            GDC_TEST(read_cursor(end, 0xffff));
            GDC_TEST(LOADINTELWORD(a) == 65535 && LOADINTELWORD(b) == 65535);
            STOREINTELWORD(b, 0);
            cursor_at(start, 0);
            load_mask(0xffff);
            transfer(0, 2, 0xa0);
            for (unsigned j = 0; j < 4; j++)
                GDC_TEST(gdc_ia2(0xa2) == (j < 2 && step ? 255 : 0));
            GDC_TEST(read_cursor(end, 0xffff));
            STOREINTELWORD(a, 0);
            cursor_at(start, 0);
            ctl_cmd(1, 0x78);
            ctl_param(1, 255);
            ctl_param(1, 255);
            /* Two dots along DIR=0, with no diagonal step. */
            const UINT8 line[] = {8,1,0,255,63,0,0,0,0,0,0};
            ctl_cmd(1, 0x4c);
            for (unsigned j = 0; j < sizeof line; j++) ctl_param(1, line[j]);
            ctl_cmd(1, 0x6c);
            GDC_TEST(read_cursor(end, 1));
            GDC_TEST(LOADINTELWORD(a) == 128 && LOADINTELWORD(b) == 128);
            STOREINTELWORD(a, save_a);
            STOREINTELWORD(b, save_b);
        }
    }
    return 1;
}

static int check_pitch_redraw(unsigned slave)
{
    UINT8 *disp = slave ? &gdcs.grphdisp : &gdcs.textdisp;
    UINT8 *other = slave ? &gdcs.textdisp : &gdcs.grphdisp;
    unsigned all = slave ? GDCSCRN_ALLDRAW2 : GDCSCRN_ALLDRAW;
    ctl_cmd(slave, 0x47);
    ctl_param(slave, 80);
    GDC_TEST((ctl_status(slave) & 7) != 1);
    for (unsigned i = 0; i < 2; i++) {
        *disp = *other = GDCSCRN_ENABLE;
        ctl_cmd(slave, 0x47);
        ctl_param(slave, 96);
        (void)ctl_status(slave);
        GDC_TEST(*disp == (GDCSCRN_ENABLE | (i ? 0 : all)));
        GDC_TEST(*other == GDCSCRN_ENABLE);
    }
    return 1;
}

static int check_controller(void)
{
    const _GDC saved = gdc;
    const _GDCS screen = gdcs;
    const _NEVENT events = g_nevent;
    const SINT32 base = CPU_BASECLOCK, clocks = CPU_REMCLOCK;
    const UINT8 chip = np2cfg.uPD72020;
    const UINT8 update = pcstat.screenupdate;
    const UINT8 charger = grcg.gdcwithgrcg;
    grcg.gdcwithgrcg = 0;
    gdc_oa6(0xa6, 0);
    for (unsigned advanced = 0; advanced < 2; advanced++) {
        for (unsigned slave = 0; slave < 2; slave++) {
            GDC_TEST(check_resets(slave, advanced));
            GDC_TEST(check_ctl_fifo(slave));
            GDC_TEST(check_pitch_redraw(slave));
            GDC_TEST(check_sync_pitch(slave, advanced));
        }
        GDC_TEST(check_vertical_pitch(advanced));
    }
    gdc_oa6(0xa6, screen.access);
    grcg.gdcwithgrcg = charger;
    gdc = saved;
    gdcs = screen;
    g_nevent = events;
    CPU_BASECLOCK = base;
    CPU_REMCLOCK = clocks;
    np2cfg.uPD72020 = chip;
    pcstat.screenupdate = update;
    return 1;
}
