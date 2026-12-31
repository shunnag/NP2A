/* Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
/* Provide the pre-UCRT definitions used by this MesaFX build. */
#include <stdio.h>
#undef _iob
__declspec(dllimport) extern FILE _iob[];
static FILE *__cdecl stream_at(unsigned index) { return index < 3 ? _iob + index : NULL; }
FILE *(__cdecl *rs_stream_at)(unsigned)__asm__("__imp____acrt_iob_func") = stream_at;
extern double __cdecl sqrt(double);
extern double __cdecl floor(double);
extern double __cdecl strtod(const char *, char **);
float __cdecl sqrtf(float v) { return (float)sqrt(v); }
float __cdecl floorf(float v) { return (float)floor(v); }
double __cdecl __strtod(const char *s, char **p) { return strtod(s, p); }
