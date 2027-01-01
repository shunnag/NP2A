/* Shared NT5 types and host stubs for the DP2 parser tests.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

typedef uint32_t DWORD, ULONG;
typedef uintptr_t ULONG_PTR;
typedef uint8_t UCHAR, BYTE;
typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } GUID;
typedef int BOOL;
enum { TRUE = 1, FALSE = 0, XRES = 1024, YRES = 768, STRIDE = 4096, FB_SIZE = STRIDE * YRES };
#define RS_XPDM_DX8 1
#define RS_XPDM_TL 1
#include "channel.h"
static unsigned log_id;
static void xpdm_report(unsigned code, unsigned data)
{
    (void)data;
    log_id = code;
}
#ifdef RS_XPDM_VS
#define FL_ZERO_MEMORY 1
#define EngAllocMem(flags, size, tag) calloc(1, (size))
#define EngFreeMem(ptr) free(ptr)
#endif
#include "dp2.h"
