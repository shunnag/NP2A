/*
 * Linked only into the private test build made by test-rs-display.
 * The observer never changes a register, port, clock, or guest byte.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include <compiler.h>
#if defined(CPUCORE_IA32)
#include <cpucore.h>
#include <pccore.h>
#include <io/iocore.h>
#include <vram/vram.h>
#include <ia32/cpu.h>
#include <stdio.h>
#include <zlib.h>

#define EXPORTED __attribute__((visibility("default")))
static FILE *events, *render;
static int current, first, end, trace, watch = -1;
static unsigned changes, previous[2];
static const unsigned planes[2][4] = {
    {VRAM_B, VRAM_R, VRAM_G, VRAM_E},
    {VRAM1_B, VRAM1_R, VRAM1_G, VRAM1_E}
};

EXPORTED int display_start(int begin, int stop, int offset, int mult, int wait)
{
    if (pccore.realclock != 2457600u * mult || np2cfg.wait[2] != wait ||
        np2cfg.wait[3] != !!wait || offset < -1 || offset >= 32768)
        return 0;
    first = begin;
    end = stop;
    watch = offset;
    events = fopen("events.csv", "w");
    if (!events) return 0;
    fputs("frame,clock,cs,ip,event,value,display,access\n", events);
    if (begin < stop) {
        render = fopen("render.csv", "w");
        if (!render) {
            fclose(events);
            return 0;
        }
        fputs("frame,clock,display,b,r,g,e\n", render);
    }
    return 1;
}

/* With DispSync, IRQ2 handling can change video memory between this
 * boundary and the end of run_frame(). Keep the two observations apart. */
void display_render(void)
{
    if (!render || !pcstat.drawframe || gdcs.disp > 1) return;
    unsigned now = (unsigned)CPU_CLOCK + (unsigned)CPU_BASECLOCK - (unsigned)CPU_REMCLOCK;
    fprintf(render, "%d,%u,%u", current, now, gdcs.disp);
    for (unsigned plane = 0; plane < 4; plane++)
        fprintf(render, ",%08lx", crc32(0, mem + planes[gdcs.disp][plane], 32768));
    fputc('\n', render);
}

static void event(const char *kind, unsigned value)
{
    if (++changes > 1000000) return;
    unsigned now = (unsigned)CPU_CLOCK + (unsigned)CPU_BASECLOCK - (unsigned)CPU_REMCLOCK;
    fprintf(events, "%d,%u,%04x,%08x,%s,%u,%u,%u\n", current, now,
            CPU_CS, CPU_EIP, kind, value, gdcs.disp, gdcs.access);
}

EXPORTED void display_begin(int frame)
{
    current = frame;
    trace = frame >= first && frame < end;
    if (trace && frame == first && watch >= 0) {
        for (unsigned i = 0; i < 2; i++)
            previous[i] = mem[planes[i][3] + watch];
    }
}

/* Recorded before applying a port write. For an IRQ, CS:IP is the
 * interrupted code. For a watched byte it is the next block boundary. */
void display_out(unsigned port, unsigned value)
{
    if (!trace) return;
    if (port == 0xa6) event("out-a6", value);
    if (port == 0xa4) event("out-a4", value);
    if (port == 0x64) event("out-64", value);
}

void display_interrupt(int vector, int type)
{
    if (trace && type == 0 && vector == 0x0a) event("int-0a", vector);
}

void display_boundary(void)
{
    if (!trace || watch < 0) return;
    for (unsigned i = 0; i < 2; i++) {
        unsigned byte = mem[planes[i][3] + watch];
        if (byte != previous[i]) {
            previous[i] = byte;
            event(i ? "changed-e1" : "changed-e0", (unsigned)watch);
        }
    }
}

EXPORTED void display_sample(void)
{
    trace = 0;
    printf(",%04x,%08x,%u,%u", CPU_CS, CPU_EIP, gdcs.disp, gdcs.access);
    for (unsigned page = 0; page < 2; page++)
        for (unsigned plane = 0; plane < 4; plane++)
            printf(",%08lx", crc32(0, mem + planes[page][plane], 32768));
    printf(",%08lx\n", crc32(0, mem + 0xa0000, 16384));
}

EXPORTED int display_finish(void)
{
    int ok = !ferror(events) && changes <= 1000000;
    if (render) {
        if (ferror(render)) ok = 0;
        if (fclose(render)) ok = 0;
        render = NULL;
    }
    return fclose(events) == 0 && ok;
}
#endif
