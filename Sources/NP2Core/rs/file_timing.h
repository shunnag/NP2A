// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Only the caller of the timed core frame sees this scope. Do not
// retain paths, descriptors, byte offsets, guest data or RAM pointers.
#pragma once
#include <stdint.h>

typedef struct {
    uint64_t seek, read, write;
} RSFileTimes;

extern _Thread_local RSFileTimes *rs_file_times;
