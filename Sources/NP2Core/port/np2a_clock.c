/*
 * NP2A port layer: time inputs of the core. GETTICK() (milliseconds, used for
 * key repeat and drive sound timing) and timemng_gettime() (calendar clock
 * for the RTC) come from the host clocks, or in deterministic mode from the
 * emulated CPU clock so that runs are reproducible.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include "np2a_port.h"

#include <cpucore.h>
#include <pccore.h>
#include <timemng.h>

#include <time.h>

/* 2000-01-01 00:00:00 UTC, the start of the deterministic calendar */
#define NP2A_DETERMINISTIC_EPOCH	((time_t)946684800)

static BOOL s_deterministic;
static UINT64 s_host_base_ns;
static UINT64 s_emu_ms;		/* emulated ms at the start of the frame */
static UINT64 s_emu_rem;	/* remainder of (clocks * 1000) / realclock */
static UINT64 s_emu_ns;		/* emulated ns at the end of the last frame */
static UINT64 s_emu_ns_rem;	/* remainder of (clocks * 1e9) / realclock */
static UINT32 s_frame_clock;	/* CPU clock at the start of the frame */
static BOOL s_in_frame;

static UINT32 now_clock(void)
{
	return CPU_CLOCK + CPU_BASECLOCK - CPU_REMCLOCK;
}

void np2a_clock_init(BOOL deterministic)
{
	s_deterministic = deterministic;
	s_host_base_ns = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
	s_emu_ms = 0;
	s_emu_rem = 0;
	s_emu_ns = 0;
	s_emu_ns_rem = 0;
	s_frame_clock = 0;
	s_in_frame = FALSE;
}

void np2a_clock_frame_begin(void)
{
	s_frame_clock = now_clock();
	s_in_frame = TRUE;
}

UINT32 np2a_clock_frame_end(void)
{
	UINT32 clocks = now_clock() - s_frame_clock;
	s_in_frame = FALSE;
	if (pccore.realclock != 0) {
		s_emu_rem += (UINT64)clocks * 1000;
		s_emu_ms += s_emu_rem / pccore.realclock;
		s_emu_rem %= pccore.realclock;
		s_emu_ns_rem += (UINT64)clocks * 1000000000ull;
		s_emu_ns += s_emu_ns_rem / pccore.realclock;
		s_emu_ns_rem %= pccore.realclock;
	}
	return clocks;
}

UINT64 np2a_clock_emulated_ms(void)
{
	UINT64 ms = s_emu_ms;
	if (s_in_frame && (pccore.realclock != 0)) {
		ms += ((UINT64)(now_clock() - s_frame_clock) * 1000 + s_emu_rem) / pccore.realclock;
	}
	return ms;
}

UINT64 np2a_clock_emulated_ns(void)
{
	return s_emu_ns;
}

UINT32 np2a_port_gettick(void)
{
	if (s_deterministic) {
		return (UINT32)np2a_clock_emulated_ms();
	}
	return (UINT32)((clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - s_host_base_ns) / 1000000);
}

BRESULT timemng_gettime(_SYSTIME *systime)
{
	struct tm tmv;
	time_t t;
	UINT milli;

	if (s_deterministic) {
		UINT64 ms = np2a_clock_emulated_ms();
		t = NP2A_DETERMINISTIC_EPOCH + (time_t)(ms / 1000);
		milli = (UINT)(ms % 1000);
		if (gmtime_r(&t, &tmv) == NULL) {
			return FAILURE;
		}
	} else {
		struct timespec ts;
		clock_gettime(CLOCK_REALTIME, &ts);
		t = ts.tv_sec;
		milli = (UINT)(ts.tv_nsec / 1000000);
		if (localtime_r(&t, &tmv) == NULL) {
			return FAILURE;
		}
	}
	systime->year = (UINT16)(tmv.tm_year + 1900);
	systime->month = (UINT16)(tmv.tm_mon + 1);
	systime->week = (UINT16)tmv.tm_wday;
	systime->day = (UINT16)tmv.tm_mday;
	systime->hour = (UINT16)tmv.tm_hour;
	systime->minute = (UINT16)tmv.tm_min;
	systime->second = (UINT16)tmv.tm_sec;
	systime->milli = (UINT16)milli;
	return SUCCESS;
}
