/* Minimal port for comparing the NP2kai and NP2A bitmap loaders.
 * NP2A | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef unsigned int UINT;
typedef uint8_t UINT8;
typedef uint16_t UINT16;
typedef uint32_t UINT32;
typedef int16_t SINT16;
typedef int32_t SINT32;
typedef int BOOL, BRESULT;
typedef char OEMCHAR;
typedef struct { int x, y; } POINT_T;
typedef FILE *FILEH;
enum { FALSE, TRUE, SUCCESS = 0, FAILURE = 1, FONT_ADRS = 0 };
extern UINT8 mem[];
extern unsigned files, fail_alloc;
#define PARTSCALL
#define NELEMENTS(a) (sizeof(a) / sizeof(*(a)))
#define MIN(a,b) ((a) < (b) ? (a) : (b))
#define ZeroMemory(d,n) memset(d,0,n)
#define FillMemory(d,n,v) memset(d,v,n)
#define _MALLOC(n,what) (fail_alloc ? NULL : malloc(n))
#define _MFREE(p) free(p)
#define FILEH_INVALID NULL
#define FSEEK_SET SEEK_SET
#define file_open_rb(path) (++files, fopen(path,"rb"))
#define file_create(path) (++files, fopen(path,"wb"))
#define file_read(f,d,n) fread(d,1,n,f)
#define file_write(f,d,n) fwrite(d,1,n,f)
#define file_delete remove
#define file_close fclose

static inline long file_seek(FILEH f, long n, int origin)
{
    return fseek(f,n,origin) ? -1 : ftell(f);
}

static inline UINT16 LOADINTELWORD(const UINT8 *p)
{
    return (UINT16)(p[0] | p[1] << 8);
}

static inline UINT32 LOADINTELDWORD(const UINT8 *p)
{
    return LOADINTELWORD(p) | (UINT32)LOADINTELWORD(p + 2) << 16;
}

static inline void STOREINTELWORD(UINT8 *p, UINT16 value)
{
    p[0] = (UINT8)value;
    p[1] = (UINT8)(value >> 8);
}

static inline void STOREINTELDWORD(UINT8 *p, UINT32 value)
{
    STOREINTELWORD(p,(UINT16)value);
    STOREINTELWORD(p+2,(UINT16)(value >> 16));
}

#ifdef SUPPORT_MEMORY_FONT
UINT8 fontmake_memory(UINT8 loading, const OEMCHAR *fontface);
UINT8 fontpc98_apply(const UINT8 *bmpdata, UINT8 loading);
#endif
