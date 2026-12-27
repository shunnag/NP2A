/* Read application-supplied textures inside Windows. No host paths.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include "file3df.h"

static BOOL read_3df(const char *name, Info3df *info, BOOL load)
{
#ifdef RS_GLIDE3
    const int version3 = 1;
#else
    const int version3 = 0;
#endif
    if (!name || !*name || !info || (load && !info->data)) return FALSE;
    HANDLE f = CreateFileA(name, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    BOOL ok = FALSE;
    DWORD high = 0, size = GetFileType(f) == FILE_TYPE_DISK ? GetFileSize(f, &high) : 0;
    if (!high && size && size <= MAX_3DF) {
        BYTE header[HEADER_3DF];
        DWORD got, n = load || size < sizeof header ? size : sizeof header;
        BYTE *p = load ? HeapAlloc(GetProcessHeap(), 0, n) : header;
        if (p && ReadFile(f, p, n, &got, NULL) && got == n) {
            Image3df image;
            if (load) ok = decode_3df(info, p, size, version3);
            else if (inspect_3df(&image, p, size, version3)) {
                info->header = image.header;
                info->bytes = image.bytes;
                ok = TRUE;
            }
        }
        if (load && p) HeapFree(GetProcessHeap(), 0, p);
    }
    CloseHandle(f);
    return ok;
}

BOOL WINAPI gu3dfGetInfo(const char *name, Info3df *info) { return read_3df(name, info, FALSE); }
BOOL WINAPI gu3dfLoad(const char *name, Info3df *info) { return read_3df(name, info, TRUE); }
