// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// Adjacent 565 codes. The video filter should affect only scanout.
static WORD stripe(unsigned x, unsigned y)
{
    static const WORD base[] = {0x1082, 0x7bef, 0xf7de, 0x41de};
    return base[x / 64] + (((x ^ y) & 1) ? 0x0821 : 0);
}
