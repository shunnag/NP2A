// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_NTSHARE_H
#define NP2A_RS_NTSHARE_H
#include <stdbool.h>
#include <dirent.h>
#include <sys/stat.h>

struct TagStatFlagHandle;
extern bool rs_nt_active;
void rs_nt_reset(void);
void rs_nt_bind(void);
void rs_nt_stop(void);
bool rs_nt_authorize(const char *folder);
bool rs_nt_mounted(void);
bool rs_nt_busy(void);
bool rs_nt_save(struct TagStatFlagHandle *file);
bool rs_nt_load(struct TagStatFlagHandle *file, unsigned size, bool restore);
int rs_nt_stat(const char *path, struct stat *st);
int rs_nt_open(const char *path, bool directory);
DIR *rs_nt_dir(const char *path);
#endif
