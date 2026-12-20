// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_LOWER_H
#define NP2A_RS_LOWER_H
#include "trace.h"
enum { NEED_C = 1, NEED_Z = 2 };
typedef struct {
    unsigned cycles;
    int skip[RS_MAX_OPS];
    unsigned join[RS_MAX_OPS], need[RS_MAX_OPS];
} RSFlow;
bool rs_arm64(const RSBlock *, const RSFlow *, RSCode *);
#endif
