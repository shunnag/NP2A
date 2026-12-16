/*
 * NP2A port layer: serial port definitions used by the core.
 */

#ifndef NP2A_CMSERIAL_H
#define NP2A_CMSERIAL_H

#include <compiler.h>

#ifdef __cplusplus
extern "C" {
#endif

extern const UINT32 cmserial_speed[10];

#ifdef __cplusplus
}
#endif

#if defined(SUPPORT_PC9861K)
#define MAX_SERIAL_PORT_NUM	3
#else
#define MAX_SERIAL_PORT_NUM	1
#endif

#endif /* NP2A_CMSERIAL_H */
