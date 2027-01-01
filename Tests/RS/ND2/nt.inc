/* Appended to ntshare.c in the temporary test build.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <io/iocore.h>

__attribute__((visibility("default"))) int nt_active(void)
{
    return rs_nt_mounted() && iocore_inp8(0x7ec) == 98 && iocore_inp8(0x7ee) == 21;
}

__attribute__((visibility("default"))) int nt_read_sample(void)
{
    struct stat st;
    char buffer[5];
    const char *file = "/RS/Data/test.txt";
    int fd = rs_nt_open(file, false);
    if (fd < 0) return 0;
    ssize_t n = read(fd, buffer, sizeof(buffer));
    int flags = fcntl(fd, F_GETFL);
    close(fd);
    if (n != 4 || memcmp(buffer, "test", 4) || (flags & O_ACCMODE) != O_RDONLY ||
        rs_nt_stat(file, &st) || st.st_size != 4) return 0;
    DIR *d = rs_nt_dir("/RS");
    if (!d) return 0;
    int found = 0;
    struct dirent *entry;
    while ((entry = readdir(d))) if (!strcmp(entry->d_name, "Data")) ++found;
    closedir(d);
    if (found != 1 || rs_nt_dir(file) || rs_nt_open("/RS/Data", false) >= 0) return 0;
    const char *invalid[] = {
        "/RS/Data/../Data/test.txt", "/RS/./Data", "/RS1", "/RS//Data", "/RS/Data/test.link",
        "/RS/alias/test.txt", "/RS/Data/pipe", "/RS/Data\\test.txt", "Data/test.txt"
    };
    for (unsigned i = 0; i < sizeof(invalid)/sizeof(*invalid); ++i) {
        const char *p = invalid[i];
        if (!rs_nt_stat(p, &st) || rs_nt_open(p, false) >= 0 || rs_nt_dir(p)) return 0;
    }
    return 1;
}

__attribute__((visibility("default"))) void nt_begin_request(void)
{
    iocore_out8(0x7ee, 'H');
}

__attribute__((visibility("default"))) int nt_open_file(void)
{
    // Win32 shim, the same path and permissions used by the NT driver.
    HANDLE file = CreateFileW(HD_W("\\RS\\Data\\test.txt"), GENERIC_READ, FILE_SHARE_READ,
                              NULL, OPEN_EXISTING, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) return 0;
    WCHAR *name = calloc(32, sizeof(*name)), *volume = calloc(32, sizeof(*volume));
    if (!name || !volume) { free(name); free(volume); CloseHandle(file); return 0; }
    wcscpy(name, HD_W("\\Data\\test.txt"));
    wcscpy(volume, HD_W("\\RS\\Data\\test.txt"));
    hostdrvNT.files[1].fileName = name;
    hostdrvNT.files[1].hostFileName = volume;
    hostdrvNT.files[1].hFile = file;
    return CreateFileW(HD_W("\\RS\\Data\\test.txt"), GENERIC_WRITE, FILE_SHARE_READ,
                       NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE &&
           CreateFileW(HD_W("\\RS\\Data\\new.txt"), GENERIC_READ, FILE_SHARE_READ,
                       NULL, CREATE_NEW, 0, NULL) == INVALID_HANDLE_VALUE;
}

__attribute__((visibility("default"))) void nt_cleanup(void)
{
    CloseHandle(hostdrvNT.files[1].hFile);
    hostdrvNT.files[1].hFile = NULL;
}

__attribute__((visibility("default"))) int nt_cached(void)
{
    const NP2HOSTDRVNT_FILEINFO *f = &hostdrvNT.files[1];
    return f->fileName && !wcscmp(f->fileName, HD_W("\\Data\\test.txt")) &&
           f->hostFileName && !wcscmp(f->hostFileName, HD_W("\\RS\\Data\\test.txt")) &&
           !f->hFile && !f->hFindFile && f->hostdrvWinAPIDesiredAccess == GENERIC_READ;
}
