/*
 * Observe the executable built by upstream's SDL3 project. Only the
 * frontend is compiled with pccore_exec renamed to np2a_record_frame.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <zlib.h>
#include <compiler.h>
#include <cpucore.h>
#include <pccore.h>
#include <SDL3/SDL.h>
#include <scrnmng.h>
#include <io/iocore.h>
#include <vram/vram.h>
#if defined(SUPPORT_YMFM_FIX)
#include <sound/fmboard.h>
#endif
#if defined(CPUCORE_IA32)
#include <ia32/cpu.h>
#else
#include <i286c.h>
#endif

/* Compare the actual rendered frame as well as the guest's VRAM.
 * Ignore any row padding and do the readback outside the timed call. */
static void record_pixels(FILE *trace)
{
	SDL_Surface *screen = scrnmng.pc98surf;
	if (!screen || !SDL_LockSurface(screen)) {
		fprintf(stderr, "Cannot read the SDL surface\n");
		exit(5);
	}
	uLong crc = 0;
	int row = screen->w * SDL_BYTESPERPIXEL(screen->format);
	for (int y = 0; y < screen->h; y++)
		crc = crc32(crc, (const Bytef *)screen->pixels + y * screen->pitch, (uInt)row);
	fprintf(trace, " %dx%d %08x %08lx\n", screen->w, screen->h, (unsigned)screen->format, crc);
	SDL_UnlockSurface(screen);
}

void np2a_record_frame(BOOL draw)
{
	enum { trace_frames = 1150 };
	static FILE *trace;
	static unsigned frames, measure;
	static UINT64 elapsed;
	UINT64 start = 0;
	UINT32 progress;
	uLong graphics;

	if (!frames) {
		const char *path = getenv("NP2A_SDL_TRACE");
		const char *count = getenv("NP2A_SDL_FRAMES");
		if (count) measure = (unsigned)atoi(count);
		if (!path || !(trace = fopen(path, "w")) || np2cfg.multiple != 8) exit(2);
	}
	/* Timing runs separately from the full trace. Include only the
	 * upstream core call, with drawing requested on every frame. */
	if (measure && frames >= trace_frames) {
		if (!draw) {
			fprintf(stderr, "SDL skipped drawing a timed frame\n");
			exit(3);
		}
		start = clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW);
	}
	pccore_exec(draw);
	if (start) elapsed += clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) - start;
	frames++;
	memcpy(&progress, mem + 0x26000, sizeof(progress));
	if (measure) {
		if (frames == trace_frames && (!progress || progress == (UINT32)-1)) {
			fprintf(stderr, "Guest did not start before timing\n");
			exit(4);
		}
		if (frames < trace_frames + measure) return;
		fprintf(trace, "%llu ", (unsigned long long)elapsed);
	}
	graphics = crc32(0, mem + VRAM_B, 3 * 0x8000);
	graphics = crc32(graphics, mem + VRAM_E, 0x8000);
	graphics = crc32(graphics, mem + VRAM1_B, 3 * 0x8000);
	graphics = crc32(graphics, mem + VRAM1_E, 0x8000);
#if defined(SUPPORT_PC9821)
	graphics = crc32(graphics, vramex, 0x80000);
#endif
	fprintf(trace, "%u %08x %08lx %08lx %08lx %08lx %u %d",
	        frames, (unsigned)progress, crc32(0, mem + 0x26000, 24),
	        crc32(0, mem + 0x30000, 0x70000), graphics, crc32(0, mem + 0xa0000, 0x4000),
	        (unsigned)CPU_TYPE, (int)CPU_REMCLOCK);
	record_pixels(trace);
	if (measure || frames == trace_frames) {
		/* No SDL input or user-visible window. End this one-shot run
		 * before the frontend writes its normal preferences. */
		if (fclose(trace)) _Exit(1);
#if defined(SUPPORT_YMFM_FIX)
		const char *engine = getenv("NP2A_TEST_SYNTH");
		int fmgen = 0;
#if defined(SUPPORT_FMGEN)
		fmgen = g_opna[0].fmgen != NULL;
#endif
		if (!engine || fmgen != !strcmp(engine, "fmgen") ||
		    fmgen == !!g_opna[0].userdata ||
		    (getenv("NP2A_TEST_TONE") && g_opna[0].s.keyreg[0] != 0x10)) {
			fprintf(stderr, "Unexpected SDL OPN generator or key state (%d, %d, %02x)\n",
			        fmgen, !!g_opna[0].userdata, g_opna[0].s.keyreg[0]);
			fflush(stderr);
			_Exit(1);
		}
#endif
		if (!progress || progress == (UINT32)-1) {
			fprintf(stderr, "Guest failed to make progress at frame %u (marker %08x)\n",
			        frames, (unsigned)progress);
			fflush(stderr);
			_Exit(1);
		}
		_Exit(0);
	}
}
