/* Compiled only in the temporary RS2D timing probe, alongside inspect.c.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static unsigned requests, accepted, enabled;

int rs2d_testing(void) { return phase == 53; }

void rs2d_observe(unsigned result, bool regions)
{
    if (!rs2d_testing()) return;
    ++requests;
    if (result == 1) ++accepted;
    if (regions) ++enabled;
}

static int rs2d_result(void)
{
    printf("RS2D multi-rectangle copies: %u/%u, accelerated=%u\n", accepted, requests, enabled);
    const char *mode = getenv("NP2A_RS_NPDISP_REGIONS");
    unsigned expected = mode && !strcmp(mode, "0") ? 0 : 128;
    int ok = requests == 128 && enabled == expected && accepted == expected;
    requests = accepted = enabled = 0;
    return ok;
}
