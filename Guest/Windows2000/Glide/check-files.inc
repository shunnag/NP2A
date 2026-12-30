/* Gu3dfInfo from a 32-bit caller. Read the deterministic files next to
 * this test program, even when it was launched from another drive.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
typedef struct {
    unsigned width, height;
    int small, large, aspect, format;
    DWORD table[256];
    BYTE *pixels;
    unsigned size;
} FileInfo;
_Static_assert(sizeof(FileInfo) == 1056, "32-bit Gu3dfInfo");
API(BOOL, gu3dfGetInfo, const char *, FileInfo *);
API(BOOL, gu3dfLoad, const char *, FileInfo *);

static BOOL files_test;
static FileInfo sample[5];
static BYTE storage[5][24];

#ifdef RS_GLIDE3
enum { FILE_TOP_BYTES = 512 * 64 * 4, FILE_BYTES = FILE_TOP_BYTES + 256 * 32 * 4 };
static BYTE rgba_file[FILE_BYTES + 2];

static BOOL load_rgba_file(const char *path)
{
    static FileInfo f;
    f.pixels = rgba_file + 1;
    if (!gu3dfGetInfo(path, &f) || f.pixels != rgba_file + 1 || f.size != FILE_BYTES ||
        f.width != 512 || f.height != 64 || f.large != 9 || f.small != 8 ||
        f.aspect != 3 || f.format != ARGB8888) return FALSE;
    rgba_file[0] = f.pixels[0] = f.pixels[f.size] = 0x5a;
    --f.size;
    if (gu3dfLoad(path, &f) || f.pixels[0] != 0x5a) return FALSE;
    ++f.size;
    return gu3dfLoad(path, &f) && rgba_file[0] == 0x5a && f.pixels[f.size] == 0x5a &&
           !f.pixels[0] && !f.pixels[1] && f.pixels[2] == 255 && f.pixels[3] == 255 &&
           f.pixels[3 * 64 * 4 + 3] == 127 && f.pixels[FILE_TOP_BYTES - 4] == 0x1a &&
           f.pixels[FILE_TOP_BYTES + 2] == 255 &&
           f.pixels[FILE_BYTES - 4] == 255;
}
#endif

static BOOL load_samples(void)
{
    static const char *const names[] = {"RSRGB.3DF","RSPAL.3DF","RSAP.3DF","RSYIQ.3DF","RSAYIQ.3DF"};
    static const unsigned formats[] = {10,5,14,1,9}, sizes[] = {22,2,2,1,2};
    char path[MAX_PATH];
    unsigned n = GetModuleFileNameA(NULL, path, sizeof path);
    if (!n || n >= sizeof path) return FALSE;
    while (n && path[n-1] != '\\' && path[n-1] != '/') --n;
    if (!n || n + 13 > sizeof path) return FALSE;
#ifdef RS_GLIDE3
    if (!grGetProcAddress("gu3dfGetInfo") || !grGetProcAddress("gu3dfLoad")) return FALSE;
#endif
    for (unsigned i = 0; i < 5; ++i) {
        FileInfo *f = sample + i;
        lstrcpyA(path + n, names[i]);
        f->pixels = storage[i] + 1;
        f->table[0] = 0x12345678;
        if (!gu3dfGetInfo(path, f) || f->pixels != storage[i]+1 || f->size != sizes[i] ||
            f->width != (i == 0 ? 4u : 1u) || f->height != (i < 2 ? 2u : 1u) ||
            (unsigned)f->format != formats[i]) return FALSE;
        int small = i == 1, large = i == 0 ? 2 : small, aspect = i == 0 ? 1 : i == 1 ? -1 : 0;
#ifndef RS_GLIDE3
        small = 8 - small;
        large = 8 - large;
        aspect = 3 - aspect;
#endif
        if (f->small != small || f->large != large || f->aspect != aspect) return FALSE;
        storage[i][0] = f->pixels[0] = f->pixels[f->size] = 0x5a;
        --f->size;
        if (gu3dfLoad(path, f) || f->pixels[0] != 0x5a || f->table[0] != 0x12345678) return FALSE;
        ++f->size;
        if (!gu3dfLoad(path, f) || storage[i][0] != 0x5a || f->pixels[f->size] != 0x5a) return FALSE;
    }
#ifdef RS_GLIDE3
    lstrcpyA(path + n, "RS8888.3DF");
    if (!load_rgba_file(path)) return FALSE;
#endif
    return sample[0].pixels[0] == 0 && sample[0].pixels[1] == 0xf8 &&
           sample[0].pixels[20] == 0xe0 && sample[0].pixels[21] == 0xff &&
           sample[1].pixels[0] == 13 && sample[1].pixels[1] == 26 &&
           sample[1].table[13] == 0x1200ffff && sample[2].table[26] == 0x34ff00ff &&
           sample[2].pixels[0] == 26 && sample[2].pixels[1] == 127 &&
           sample[3].table[18] == 0x00400000 && sample[4].pixels[1] == 128;
}
