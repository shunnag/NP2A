// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
#ifndef NP2A_RS_NTSHARE_ABI_H
#define NP2A_RS_NTSHARE_ABI_H
// Local to the adapter's translation units. Leave the upstream writable
// mount and save/load callbacks disabled elsewhere. The POSIX shim defines
// its own LARGE_INTEGER with a different field layout from compiler_base.h.
#define SUPPORT_HOSTDRVNT
#define LARGE_INTEGER NP2A_HDRV_LARGE_INTEGER
#include "ntshare.h"
#endif
