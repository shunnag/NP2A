/*
 * NP2A port layer: task management. The emulation thread is owned by the
 * frontend, so these only record a quit request from the guest.
 */

#ifndef NP2A_TASKMNG_H
#define NP2A_TASKMNG_H

#include <compiler.h>

#ifdef __cplusplus
extern "C" {
#endif

extern BOOL task_avail;

void taskmng_initialize(void);
void taskmng_exit(void);
void taskmng_rol(void);
#define taskmng_isavail()	(task_avail)
BOOL taskmng_sleep(UINT32 tick);

#ifdef __cplusplus
}
#endif

#endif /* NP2A_TASKMNG_H */
