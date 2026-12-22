// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Read-only Hostdrv for Windows NT. The host application grants one
// directory on the core thread. No INI or save file can grant access.
#include <compiler.h>
#include <pccore.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "bits.h"
#include "ntshare_abi.h"
#include <generic/hostdrvnt.h>

static int root = -1;
static char selected[MAX_PATH];
bool rs_nt_active;

bool rs_nt_mounted(void)
{
    return rs_nt_active && root >= 0 && np2cfg.hdrvenable && np2cfg.hdrvntenable &&
           np2cfg.hdrvacc == 1 && !strcmp(selected, np2cfg.hdrvroot);
}

void rs_nt_reset(void)
{
    if (rs_nt_active) hostdrvNT_deinitialize();
    rs_nt_active = np2cfg.hdrvntenable != 0;
    if (rs_nt_active) hostdrvNT_initialize();
}

void rs_nt_bind(void)
{
    if (rs_nt_active) hostdrvNT_bind();
}

void rs_nt_stop(void)
{
    if (rs_nt_active) hostdrvNT_deinitialize();
    rs_nt_active = false;
    if (root >= 0) close(root);
    root = -1;
    selected[0] = 0;
}

bool rs_nt_authorize(const char *folder)
{
    // An existing grant might refer to a different folder after Settings
    // changes. Revoke it even if the new folder cannot be opened.
    int replacement = -1;
    if (folder && folder[0] == '/' && folder[1] && strlen(folder) < sizeof(selected))
        replacement = open(folder, O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW_ANY);
    if (replacement >= 0 && root >= 0 && !strcmp(folder, selected)) {
        struct stat old, next;
        if (!fstat(root, &old) && !fstat(replacement, &next) &&
            old.st_dev == next.st_dev && old.st_ino == next.st_ino) {
            close(replacement);
            return true;
        }
    }
    if (root >= 0) close(root);
    root = replacement;
    if (root >= 0) strcpy(selected, folder);
    else selected[0] = 0;
    if (rs_nt_active) hostdrvNT_reset();
    return !folder || root >= 0;
}

bool rs_nt_busy(void)
{
    if (!rs_nt_active) return false;
    if (hostdrvNT.cmdInvokePos) return true;
    // Windows can keep the object long after IRP_MJ_CLEANUP. Save those
    // slot numbers, but never serialise open files or directory cursors.
    for (unsigned i = 1; i < NP2HOSTDRVNT_FILES_MAX; ++i) {
        const NP2HOSTDRVNT_FILEINFO *f = &hostdrvNT.files[i];
        if (f->fileName && (f->hFile || f->hFindFile)) return true;
    }
    return false;
}

// The Win32 shim sees a synthetic volume. Resolve its names only against
// the open directory, even if the user moves it while the VM is running.
static const char *relative_path(const char *path)
{
    if (rs_nt_mounted() && path && !strncmp(path, "/RS", 3)) {
        if (!path[3] || !strcmp(path + 3, "/")) return ".";
        if (path[3] == '/') {
            const char *p = path + 4;
            for (;;) {
                size_t n = strcspn(p, "/\\");
                if (!n || (n == 1 && p[0] == '.') ||
                    (n == 2 && p[0] == '.' && p[1] == '.')) break;
                if (!p[n]) return path + 4;
                if (p[n] != '/') break;
                p += n + 1;
            }
        }
    }
    errno = EACCES;
    return NULL;
}

int rs_nt_stat(const char *path, struct stat *st)
{
    const char *name = relative_path(path);
    if (!name || fstatat(root, name, st, AT_SYMLINK_NOFOLLOW_ANY)) return -1;
    if (S_ISREG(st->st_mode) || S_ISDIR(st->st_mode)) return 0;
    errno = EACCES;
    return -1;
}

int rs_nt_open(const char *path, bool directory)
{
    const char *name = relative_path(path);
    if (!name) return -1;
    int fd = openat(root, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW_ANY | O_NONBLOCK |
                                (directory ? O_DIRECTORY : 0));
    if (fd < 0) return -1;
    struct stat st;
    if (!fstat(fd, &st) && (directory ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode))) return fd;
    close(fd);
    errno = EACCES;
    return -1;
}

DIR *rs_nt_dir(const char *path)
{
    int fd = rs_nt_open(path, true);
    if (fd < 0) return NULL;
    DIR *dir = fdopendir(fd);
    if (!dir) close(fd);
    return dir;
}

// Windows may page a file in after the last user handle was closed.
// Preserve the mapping until IRP_MJ_CLOSE so it cannot alias a new open.
// No Mac path, host access rights or file contents are stored. Restore
// performs no file I/O on the share. Later reads go through rs_nt_open.
typedef struct {
    uint16_t slot, units, directory, reserved;
} CachedName;
_Static_assert(sizeof(CachedName) == 8 && sizeof(WCHAR) == 2, "RS-NTHD v1");

static bool valid_name(const WCHAR *name, unsigned units)
{
    if (!units) return true; // volume root
    if (name[0] != '\\') return false;
    unsigned start = 1;
    for (unsigned i = 1; i <= units; ++i) {
        if (i < units && (!name[i] || name[i] == '/' || name[i] == ':')) return false;
        if (i < units && name[i] != '\\') continue;
        unsigned n = i - start;
        if (!n || (name[start] == '.' && (n == 1 || (n == 2 && name[start + 1] == '.'))))
            return false;
        start = i + 1;
    }
    return true;
}

static uint32_t name_crc(uint32_t crc, const CachedName *record, const WCHAR *name)
{
    crc = rs_crc32c(crc, record->slot, 2);
    crc = rs_crc32c(crc, record->units, 2);
    crc = rs_crc32c(crc, record->directory, 2);
    for (unsigned i = 0; i < record->units; ++i) crc = rs_crc32c(crc, name[i], 2);
    return crc;
}

bool rs_nt_save(STFLAGH file)
{
    if (!rs_nt_active || rs_nt_busy()) return false;
    uint32_t address = hostdrvNT.dataAddr;
    uint32_t crc = rs_crc32c(UINT32_MAX, address, 4);
    if (statflag_write(file, &address, sizeof(address))) return false;
    for (unsigned i = 1; i < NP2HOSTDRVNT_FILES_MAX; ++i) {
        const NP2HOSTDRVNT_FILEINFO *f = &hostdrvNT.files[i];
        if (!f->fileName) continue;
        if (!f->hostFileName || wcsncmp(f->hostFileName, HD_W("\\RS"), 3)) return false;
        const WCHAR *relative = f->hostFileName + 3;
        size_t units = wcslen(relative);
        if (units >= MAX_PATH - 3 || !valid_name(relative, units)) return false;
        CachedName record = {i, units, f->isDirectory, 0};
        if (statflag_write(file, &record, sizeof(record)) ||
            (units && statflag_write(file, relative, units * sizeof(WCHAR)))) return false;
        crc = name_crc(crc, &record, relative);
    }
    return !statflag_write(file, &crc, sizeof(crc));
}

static bool restore_name(const CachedName *record, const WCHAR *name)
{
    size_t bytes = (record->units + 1) * sizeof(WCHAR);
    WCHAR *guest = malloc(bytes), *volume = malloc(bytes + 3 * sizeof(WCHAR));
    if (!guest || !volume) {
        free(guest);
        free(volume);
        return false;
    }
    memcpy(guest, name, bytes);
    memcpy(volume, HD_W("\\RS"), 3 * sizeof(WCHAR));
    memcpy(volume + 3, name, bytes);
    NP2HOSTDRVNT_FILEINFO *f = &hostdrvNT.files[record->slot];
    f->fileName = guest;
    f->hostFileName = volume;
    f->isDirectory = record->directory;
    f->isRoot = !record->units;
    f->hostdrvWinAPIDesiredAccess = GENERIC_READ;
    f->hostdrvShareAccess = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    f->hostdrvWinAPICreateDisposition = OPEN_EXISTING;
    return true;
}

bool rs_nt_load(STFLAGH file, unsigned size, bool restore)
{
    uint32_t address, expected;
    if (!rs_nt_active || size < sizeof(address) + sizeof(expected) ||
        statflag_read(file, &address, sizeof(address))) return false;
    size -= sizeof(address) + sizeof(expected);
    uint32_t crc = rs_crc32c(UINT32_MAX, address, 4);
    unsigned last = 0;
    if (restore) {
        hostdrvNT_reset();
        hostdrvNT.dataAddr = address;
    }
    while (size) {
        CachedName record;
        WCHAR name[MAX_PATH];
        if (size < sizeof(record) || statflag_read(file, &record, sizeof(record)) ||
            record.slot <= last || record.reserved || record.directory > 1 ||
            (!record.directory && !record.units) || record.units >= MAX_PATH - 3) return false;
        size -= sizeof(record);
        unsigned bytes = record.units * sizeof(WCHAR);
        if (bytes > size || (bytes && statflag_read(file, name, bytes)) ||
            !valid_name(name, record.units)) return false;
        name[record.units] = 0;
        if (restore && !restore_name(&record, name)) return false;
        crc = name_crc(crc, &record, name);
        size -= bytes;
        last = record.slot;
    }
    return !statflag_read(file, &expected, sizeof(expected)) && expected == crc;
}
