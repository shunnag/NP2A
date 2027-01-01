/*
 * NP2A port layer: file I/O for the core (dosio.h), on POSIX stdio.
 *
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
 */

#define NP2A_PORT_SOURCE 1
#include <compiler.h>
#include <dosio.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

/* Base ("current") directory with a trailing separator, followed by the
   file name of the last file_getcd()/..._c() call. */
static OEMCHAR curpath[MAX_PATH] = OEMTEXT("./");
static OEMCHAR *curfilep = curpath + 2;

void dosio_init(void)
{
}

void dosio_term(void)
{
}

FILEH file_open(const OEMCHAR *path)
{
	FILEH fh = fopen(path, "rb+");
	if (fh == NULL) {
		fh = fopen(path, "rb");
	}
	return fh;
}

/* Only default, read-only ROM names immediately below file_setcd()'s
   directory participate. Explicit disk paths, state files, the host drive,
   the samples and every create/write operation keep their POSIX spelling. */
static int rom_name(const char *name)
{
	static const char *const names[] = {
		"bios.rom", "ide.rom", "d8000.rom", "bank3.bin", "bios9821.rom",
		"sound14.rom", "sound26.rom", "sound86.rom", "sound118.rom",
		"soundSPB.rom", "soundMO.rom", "sound.rom", "scsi.rom", "gpib.rom",
		"pci.rom", "bank0.bin", "FONT.BMP", "font.bmp", "FONT.ROM", "font.rom",
		"PC88.FNT", "KANJI1.ROM", "KANJI2.ROM"
	};
	for (size_t i = 0; i < NELEMENTS(names); ++i) {
		if (!strcmp(name, names[i])) {
			return 1;
		}
	}
	return 0;
}

static FILEH open_rom(const char *path, size_t prefix)
{
	/* Preserve the loader's order, including FONT.ROM then font.rom.
	   Only look for another spelling on a miss. Never use readdir order
	   as a tie-breaker on a case-sensitive volume. */
	int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0 && errno == ENOENT) {
		char directory[MAX_PATH];
		char match[32] = {0};
		memcpy(directory, path, prefix);
		directory[prefix] = '\0';
		DIR *dir = opendir(directory);
		if (!dir) {
			return FILEH_INVALID;
		}
		errno = 0;
		struct dirent *entry;
		while ((entry = readdir(dir)) != NULL) {
			if (strcasecmp(entry->d_name, path + prefix) == 0) {
				if (match[0] || strlcpy(match, entry->d_name, sizeof(match)) >= sizeof(match)) {
					closedir(dir);
					return FILEH_INVALID;
				}
			}
		}
		if (!errno && match[0]) {
			fd = openat(dirfd(dir), match, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
		}
		closedir(dir);
	}
	if (fd < 0) {
		return FILEH_INVALID;
	}
	struct stat sb;
	FILEH fh = FILEH_INVALID;
	if (fstat(fd, &sb) == 0 && S_ISREG(sb.st_mode)) {
		fh = fdopen(fd, "rb");
	}
	if (fh == FILEH_INVALID) {
		close(fd);
	}
	return fh;
}

FILEH file_open_rb(const OEMCHAR *path)
{
	size_t prefix = (size_t)(curfilep - curpath);
	if (prefix && !strncmp(path, curpath, prefix) && rom_name(path + prefix)) {
		return open_rom(path, prefix);
	}
	return fopen(path, "rb");
}

FILEH file_open_rw(const OEMCHAR *path)
{
	return fopen(path, "rb+");
}

FILEH file_create(const OEMCHAR *path)
{
	return fopen(path, "wb+");
}

#if defined(NP2A_RS)
#include "../rs/file_timing.h"
#include "../rs/boost.h"

_Thread_local RSFileTimes *rs_file_times;

static inline void file_end(uint64_t start, uint64_t *total)
{
	int error = errno;
	*total += rs_boost_time() - start;
	errno = error;
}
#define TIMED_FILE_START() RSFileTimes *times = rs_file_times; \
                           uint64_t start = times ? rs_boost_time() : 0
#define TIMED_FILE_END(field) do { if (times) file_end(start, &times->field); } while (0)
#else
#define TIMED_FILE_START() ((void)0)
#define TIMED_FILE_END(field) ((void)0)
#endif

FILEPOS file_seek(FILEH handle, FILEPOS pointer, int method)
{
	TIMED_FILE_START();
	FILEPOS pos = fseeko(handle, (off_t)pointer, method) == 0 ? (FILEPOS)ftello(handle) : (FILEPOS)-1;
	TIMED_FILE_END(seek);
	return pos;
}

UINT file_read(FILEH handle, void *data, UINT length)
{
	TIMED_FILE_START();
	UINT n = (UINT)fread(data, 1, length, handle);
	TIMED_FILE_END(read);
	return n;
}

UINT file_write(FILEH handle, const void *data, UINT length)
{
	TIMED_FILE_START();
	UINT n = (UINT)fwrite(data, 1, length, handle);
	TIMED_FILE_END(write);
	return n;
}

#undef TIMED_FILE_START
#undef TIMED_FILE_END

short file_close(FILEH handle)
{
	if (handle != NULL) {
		fclose(handle);
	}
	return 0;
}

FILELEN file_getsize(FILEH handle)
{
	struct stat sb;
	fflush(handle);
	if (fstat(fileno(handle), &sb) == 0) {
		return (FILELEN)sb.st_size;
	}
	return 0;
}

short file_sync(FILEH handle)
{
	if (fflush(handle) != 0) {
		return -1;
	}
	return (fsync(fileno(handle)) == 0) ? 0 : -1;
}

short file_setsize(FILEH handle, FILELEN length)
{
	if (fflush(handle) != 0) {
		return -1;
	}
	return (ftruncate(fileno(handle), (off_t)length) == 0) ? 0 : -1;
}

static BRESULT cnv_time(time_t t, DOSDATE *dosdate, DOSTIME *dostime)
{
	struct tm tmv;
	if (localtime_r(&t, &tmv) == NULL) {
		return FAILURE;
	}
	if (dosdate) {
		dosdate->year = (UINT16)(tmv.tm_year + 1900);
		dosdate->month = (UINT8)(tmv.tm_mon + 1);
		dosdate->day = (UINT8)tmv.tm_mday;
	}
	if (dostime) {
		dostime->hour = (UINT8)tmv.tm_hour;
		dostime->minute = (UINT8)tmv.tm_min;
		dostime->second = (UINT8)tmv.tm_sec;
	}
	return SUCCESS;
}

short file_getdatetime(FILEH handle, DOSDATE *dosdate, DOSTIME *dostime)
{
	struct stat sb;
	if ((fstat(fileno(handle), &sb) == 0) && (cnv_time(sb.st_mtime, dosdate, dostime) == SUCCESS)) {
		return 0;
	}
	return -1;
}

short file_setdatetime(FILEH handle, const DOSDATE *dosdate, const DOSTIME *dostime)
{
	struct tm tmv;
	struct timespec ts[2];
	time_t mtime;

	if ((handle == NULL) || (dosdate == NULL) || (dostime == NULL)) {
		return -1;
	}
	memset(&tmv, 0, sizeof(tmv));
	tmv.tm_year = (int)dosdate->year - 1900;
	tmv.tm_mon = (int)dosdate->month - 1;
	tmv.tm_mday = dosdate->day;
	tmv.tm_hour = dostime->hour;
	tmv.tm_min = dostime->minute;
	tmv.tm_sec = dostime->second;
	tmv.tm_isdst = -1;
	mtime = mktime(&tmv);
	if (mtime == (time_t)-1) {
		return -1;
	}
	fflush(handle);
	ts[0].tv_sec = 0;
	ts[0].tv_nsec = UTIME_OMIT;
	ts[1].tv_sec = mtime;
	ts[1].tv_nsec = 0;
	return (futimens(fileno(handle), ts) == 0) ? 0 : -1;
}

short file_delete(const OEMCHAR *path)
{
	return (short)remove(path);
}

/* Windows semantics: -1 if the path does not exist. */
short file_attr(const OEMCHAR *path)
{
	struct stat sb;
	short attr = 0;

	if (stat(path, &sb) != 0) {
		return -1;
	}
	if (S_ISDIR(sb.st_mode)) {
		attr |= FILEATTR_DIRECTORY;
	}
	if (access(path, W_OK) != 0) {
		attr |= FILEATTR_READONLY;
	}
	return attr;
}

short file_rename(const OEMCHAR *existpath, const OEMCHAR *newpath)
{
	return (short)rename(existpath, newpath);
}

short file_dircreate(const OEMCHAR *path)
{
	return (short)mkdir(path, 0777);
}

short file_dirdelete(const OEMCHAR *path)
{
	return (short)rmdir(path);
}

/* 8.3 short names do not exist on Apple file systems. */
BRESULT file_getshortname(const OEMCHAR *path, OEMCHAR *shortname, UINT cchShortName)
{
	(void)path;
	(void)shortname;
	(void)cchShortName;
	return FAILURE;
}

BOOL file_islink(const OEMCHAR *path)
{
	struct stat sb;
	return ((lstat(path, &sb) == 0) && S_ISLNK(sb.st_mode)) ? TRUE : FALSE;
}

BOOL file_infoislink(const FLINFO *fli, const OEMCHAR *path)
{
	(void)fli;
	return file_islink(path);
}

/* NP2 takes no OS-level lock on images, so there is nothing to detect. */
BOOL file_islocked(const OEMCHAR *path)
{
	(void)path;
	return FALSE;
}

static void setinfo(FLINFO *fli, const struct stat *sb)
{
	fli->caps |= FLICAPS_SIZE | FLICAPS_ATTR;
	fli->size = (UINT32)sb->st_size;
	if (S_ISDIR(sb->st_mode)) {
		fli->attr |= FILEATTR_DIRECTORY;
	}
	if (!(sb->st_mode & S_IWUSR)) {
		fli->attr |= FILEATTR_READONLY;
	}
	if (cnv_time(sb->st_mtime, &fli->date, &fli->time) == SUCCESS) {
		fli->caps |= FLICAPS_DATE | FLICAPS_TIME;
	}
}

BRESULT file_getinfo(const OEMCHAR *path, FLINFO *fli)
{
	struct stat sb;

	if (stat(path, &sb) != 0) {
		return FAILURE;
	}
	if (fli != NULL) {
		memset(fli, 0, sizeof(*fli));
		setinfo(fli, &sb);
		milstr_ncpy(fli->path, file_getname(path), sizeof(fli->path));
	}
	return SUCCESS;
}

void file_setcd(const OEMCHAR *exepath)
{
	milstr_ncpy(curpath, exepath, sizeof(curpath));
	curfilep = file_getname(curpath);
	*curfilep = '\0';
}

OEMCHAR *file_getcd(const OEMCHAR *path)
{
	milstr_ncpy(curfilep, path, (int)(NELEMENTS(curpath) - (size_t)(curfilep - curpath)));
	return curpath;
}

FILEH file_open_c(const OEMCHAR *path)
{
	return file_open(file_getcd(path));
}

FILEH file_open_rb_c(const OEMCHAR *path)
{
	return file_open_rb(file_getcd(path));
}

FILEH file_create_c(const OEMCHAR *path)
{
	return file_create(file_getcd(path));
}

short file_delete_c(const OEMCHAR *path)
{
	return file_delete(file_getcd(path));
}

short file_attr_c(const OEMCHAR *path)
{
	return file_attr(file_getcd(path));
}

FLISTH file_list1st(const OEMCHAR *dir, FLINFO *fli)
{
	FLISTH ret = (FLISTH)calloc(1, sizeof(_FLISTH));
	if (ret == NULL) {
		return FLISTH_INVALID;
	}
	milstr_ncpy(ret->path, dir, sizeof(ret->path));
	file_setseparator(ret->path, sizeof(ret->path));
	ret->hdl = opendir(dir);
	if (ret->hdl != NULL) {
		if (file_listnext(ret, fli) == SUCCESS) {
			return ret;
		}
		closedir((DIR *)ret->hdl);
	}
	free(ret);
	return FLISTH_INVALID;
}

BRESULT file_listnext(FLISTH hdl, FLINFO *fli)
{
	struct dirent *de;
	struct stat sb;
	OEMCHAR buf[MAX_PATH];

	for (;;) {
		de = readdir((DIR *)hdl->hdl);
		if (de == NULL) {
			return FAILURE;
		}
		if ((strcmp(de->d_name, ".") != 0) && (strcmp(de->d_name, "..") != 0)) {
			break;
		}
	}
	if (fli) {
		memset(fli, 0, sizeof(*fli));
		milstr_ncpy(buf, hdl->path, sizeof(buf));
		milstr_ncat(buf, de->d_name, sizeof(buf));
		if (stat(buf, &sb) == 0) {
			setinfo(fli, &sb);
		} else if (de->d_type == DT_DIR) {
			fli->caps |= FLICAPS_ATTR;
			fli->attr |= FILEATTR_DIRECTORY;
		}
		milstr_ncpy(fli->path, de->d_name, sizeof(fli->path));
	}
	return SUCCESS;
}

void file_listclose(FLISTH hdl)
{
	if (hdl) {
		closedir((DIR *)hdl->hdl);
		free(hdl);
	}
}

void file_catname(OEMCHAR *path, const OEMCHAR *name, int maxlen)
{
	while (maxlen > 0) {
		if (*path == '\0') {
			break;
		}
		path++;
		maxlen--;
	}
	milstr_ncpy(path, name, maxlen);
}

OEMCHAR *file_getname(const OEMCHAR *path)
{
	const OEMCHAR *ret = path;
	int csize;

	while ((csize = milstr_charsize(path)) != 0) {
		if ((csize == 1) && (*path == OEMPATHDIVC)) {
			ret = path + 1;
		}
		path += csize;
	}
	return (OEMCHAR *)ret;
}

void file_cutname(OEMCHAR *path)
{
	*file_getname(path) = '\0';
}

OEMCHAR *file_getext(const OEMCHAR *path)
{
	const OEMCHAR *p = file_getname(path);
	const OEMCHAR *q = NULL;

	while (*p != '\0') {
		if (*p == '.') {
			q = p + 1;
		}
		p++;
	}
	return (OEMCHAR *)((q != NULL) ? q : p);
}

void file_cutext(OEMCHAR *path)
{
	OEMCHAR *p = file_getname(path);
	OEMCHAR *q = NULL;

	while (*p != '\0') {
		if (*p == '.') {
			q = p;
		}
		p++;
	}
	if (q != NULL) {
		*q = '\0';
	}
}

void file_cutseparator(OEMCHAR *path)
{
	int pos = (int)strlen(path) - 1;
	if ((pos > 0) && (path[pos] == OEMPATHDIVC)) {
		path[pos] = '\0';
	}
}

void file_setseparator(OEMCHAR *path, int maxlen)
{
	int pos = (int)strnlen(path, (size_t)maxlen);
	if ((pos) && (path[pos - 1] != OEMPATHDIVC) && ((pos + 2) < maxlen)) {
		path[pos++] = OEMPATHDIVC;
		path[pos] = '\0';
	}
}
