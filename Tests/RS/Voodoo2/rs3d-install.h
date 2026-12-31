/* Optional installation into a private clone of the Windows disk.
 * Only the NP2A-RS subsystem is eligible. No driver replacement mode.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#pragma once
#include "rs3d.h"
#include <newdev.h>

static void install_rs3d(unsigned boards)
{
    BOOL restart = FALSE;
    if (boards != 1 && boards != 2) goto fail;
    for (unsigned i = 0; i < boards; ++i)
        if (statuses[i] & DN_STARTED) goto fail;
    if (report(70, boards) != 0x52535631u) ExitProcess(1);
    if (!UpdateDriverForPlugAndPlayDevicesA(NULL, RS3D_HARDWARE_ID, "A:\\RS3D.INF", 0, &restart)) goto fail;
    report(71, restart);
    if (restart || enumerate(1) != boards) goto fail;
    for (unsigned i = 0; i < boards; ++i)
        if (!(statuses[i] & DN_STARTED)) goto fail;
    return;
fail:
    report(1, GetLastError());
    ExitProcess(1);
}
