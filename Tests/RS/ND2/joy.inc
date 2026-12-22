/* Appended to npjoy.c in the temporary test build.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
__attribute__((visibility("default"))) int joy_status(void)
{
    return iocore_inp8(STATUS_PORT);
}

__attribute__((visibility("default"))) int joy_report(unsigned x, unsigned y)
{
    const uint8_t expected[] = {x, x >> 8, y, y >> 8, 'N', 'J', 3, 255, 255};
    for (unsigned i = 0; i < sizeof(expected); ++i)
        if (iocore_inp8(DATA_PORT) != expected[i]) return 0;
    return 1;
}
