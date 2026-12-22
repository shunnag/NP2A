/* NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "win32-threads.h"

API void *CreateWindowExA(unsigned, const char *, const char *, unsigned, int, int,
                          int, int, void *, void *, void *, void *);
API int DestroyWindow(void *);
API int UpdateWindow(void *);
API void *GetDC(void *);
API int ReleaseDC(void *, void *);
API void *CreateCompatibleDC(void *);
API void *CreateCompatibleBitmap(void *, int, int);
API void *SelectObject(void *, void *);
API int DeleteObject(void *);
API int DeleteDC(void *);
API int PatBlt(void *, int, int, int, int, unsigned);
API int BitBlt(void *, int, int, int, int, void *, int, int, unsigned);
API unsigned GetPixel(void *, int, int);
API int GdiFlush(void);
