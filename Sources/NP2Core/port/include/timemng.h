/*
 * NP2A port layer: host calendar time for the emulated RTC.
 */

#ifndef NP2A_TIMEMNG_H
#define NP2A_TIMEMNG_H

#include <compiler.h>

/* Win32 SYSTEMTIME layout */
typedef struct {
	UINT16	year;
	UINT16	month;
	UINT16	week;
	UINT16	day;
	UINT16	hour;
	UINT16	minute;
	UINT16	second;
	UINT16	milli;
} _SYSTIME;

#ifdef __cplusplus
extern "C" {
#endif

BRESULT timemng_gettime(_SYSTIME *systime);

#ifdef __cplusplus
}
#endif

#endif /* NP2A_TIMEMNG_H */
