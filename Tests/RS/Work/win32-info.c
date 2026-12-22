/* Query the NT guest and play one PCM tone and one MIDI note on output 0.
 * No registration data, disk writes or changes to the mixer.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32-threads.h"

API int GetSystemMetrics(int);
API void *GetDC(void *);
API int ReleaseDC(void *, void *);
API int GetDeviceCaps(void *, int);
API unsigned waveOutGetNumDevs(void);
API unsigned midiOutGetNumDevs(void);
API unsigned waveOutGetDevCapsA(unsigned, void *, unsigned);
API unsigned midiOutGetDevCapsA(unsigned, void *, unsigned);
API unsigned waveOutOpen(void **, unsigned, const void *, unsigned, unsigned, unsigned);
API unsigned waveOutPrepareHeader(void *, void *, unsigned);
API unsigned waveOutWrite(void *, void *, unsigned);
API unsigned waveOutUnprepareHeader(void *, void *, unsigned);
API unsigned waveOutReset(void *);
API unsigned waveOutClose(void *);
API unsigned midiOutOpen(void **, unsigned, unsigned, unsigned, unsigned);
API unsigned midiOutShortMsg(void *, unsigned);
API unsigned midiOutReset(void *);
API unsigned midiOutClose(void *);
API void Sleep(unsigned);

static unsigned devices(int midi)
{
    unsigned count = midi ? midiOutGetNumDevs() : waveOutGetNumDevs();
    show_count(midi ? "MIDI outputs: " : "PCM outputs: ", count);
    write_line("\r\n");
    for (unsigned i = 0; i < count; i++) {
        /* WAVEOUTCAPSA and MIDIOUTCAPSA both start with two WORDs,
           a version DWORD and a 32-byte device name. */
        unsigned caps[13];
        unsigned rc = midi ? midiOutGetDevCapsA(i, caps, sizeof(caps)) :
                             waveOutGetDevCapsA(i, caps, sizeof(caps));
        show_count("  #", i);
        if (rc) {
            show_count("  query error=", rc);
        } else {
            caps[10] = 0;
            write_line("  ");
            write_line((const char *)&caps[2]);
        }
        write_line("\r\n");
    }
    return count;
}

static unsigned tone(void)
{
    static short samples[44100];
    static struct {
        void *data;
        unsigned bytes, recorded, user;
        volatile unsigned flags;
        unsigned loops, next, reserved;
    } head;
    _Static_assert(sizeof(head) == 32, "Win32 WAVEHDR");
    static const struct {
        unsigned short type, channels;
        unsigned rate, avg;
        unsigned short size, bits, extra;
    } format = {1, 1, 44100, 88200, 2, 16, 0};
    for (unsigned i = 0; i < 44100; ++i) {
        int phase = i % 100;
        samples[i] = (short)((phase < 50 ? phase : 100 - phase) * 128 - 3200);
    }
    head.data = samples;
    head.bytes = sizeof(samples);
    void *h;
    unsigned rc = waveOutOpen(&h, 0, &format, 0, 0, 0);
    show_count("PCM #0 441 Hz / 1 s (44.1 kHz 16 bit) open=", rc);
    if (!rc) {
        rc = waveOutPrepareHeader(h, &head, sizeof(head));
        if (!rc) {
            unsigned start = GetTickCount();
            rc = waveOutWrite(h, &head, sizeof(head));
            if (!rc) {
                unsigned loops = 0;
                while (!(head.flags & 1) && loops++ < 200) Sleep(25);
                show_count(" done=", head.flags & 1);
                show_count(" guest_ms=", GetTickCount() - start);
                if (!(head.flags & 1)) {
                    waveOutReset(h);
                    rc = 0xffff;
                }
            }
            unsigned result = waveOutUnprepareHeader(h, &head, sizeof(head));
            if (!rc) rc = result;
        }
        unsigned result = waveOutClose(h);
        if (!rc) rc = result;
    }
    if (rc) show_count(" error=", rc);
    write_line("\r\n");
    return rc;
}

static unsigned note(void)
{
    void *h;
    unsigned rc = midiOutOpen(&h, 0, 0, 0, 0);
    show_count("MIDI #0 A4 / 700 ms open=", rc);
    if (!rc) {
        rc = midiOutShortMsg(h, 0x005c4590);
        show_count(" on=", rc);
        Sleep(700);
        unsigned result = midiOutShortMsg(h, 0x00004580);
        show_count(" off=", result);
        if (!rc) rc = result;
        Sleep(200);
        result = midiOutReset(h);
        if (!rc) rc = result;
        result = midiOutClose(h);
        if (!rc) rc = result;
    }
    write_line("\r\n");
    return rc;
}

void mainCRTStartup(void)
{
    processor_masks();
    void *dc = GetDC(0);
    if (!dc) fail(0x301);
    unsigned width = GetSystemMetrics(0), height = GetSystemMetrics(1);
    unsigned depth = GetDeviceCaps(dc, 12) * GetDeviceCaps(dc, 14);
    ReleaseDC(0, dc);
    show_count("Display ", width);
    show_count(" x ", height);
    show_count(" bpp=", depth);
    show_count(" monitors=", GetSystemMetrics(80));
    write_line("\r\n");
    mark(16, width | height << 16);
    unsigned pcm = devices(0), midi = devices(1);
    mark(17, depth | pcm << 8 | midi << 16);
    unsigned rc = pcm ? tone() : 0;
    if (midi) {
        Sleep(1100);
        rc |= note();
    }
    if (rc) fail(0x302);
    mark(18, 0);
    ExitProcess(0);
}
