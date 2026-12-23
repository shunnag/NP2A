/* Private copy operation for the temporary NPDISP instance. The
 * miniport supplies an offset into its heap, never a user pointer.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
enum { XPDM_BYTES = 16 * 1024 * 1024, XPDM_COPY = 0x32565352u, XPDM_Z = 0x5a565352u, XPDM_VERSION = 0x10000 };
typedef struct {
    unsigned version, size, code, cards, base, pitch, width, height;
} CopyRequest;
_Static_assert(sizeof(CopyRequest) == 32, "NT5 transfer layout");
