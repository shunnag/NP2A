/* Compare the batch path with the original PCI write sequence.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
static void upload_test(void)
{
    const unsigned bytes = 2 * sizeof(V2Card);
    V2Card *a = calloc(2, sizeof *a), *b = malloc(bytes);
    V2Stream *setup = calloc(1, sizeof *setup);
    REQUIRE(a && b && setup);
    uint32_t data[1024];
    for (unsigned i = 0; i < 1024; ++i) data[i] = i * 0x9e3779b9u + 1;
    configure(a, 800, 600, true);
    unsigned bar = a->base, tex = bar + V2_TEX, cmd = bar + V2_CMD;
    v2_fifo_setup(setup, true);
    for (unsigned i = 0; i < 2; ++i) {
        REQUIRE(v2_put(a+i, V2_TEX_MODE, V2_565));
        feed(a+i, setup);
        a[i].pci |= V2_PCI_FIFO;
    }
    memcpy(b, a, bytes);
    // Each address phase exercises a different partial mask across a
    // validity word. Leave gaps, just as scalar manual FIFO stores do.
    for (unsigned i = 0; i < 32; ++i) {
        unsigned n = 4 + (i * 13) % 90, start = i * 128 + i;
        REQUIRE(v2_upload(a, 2, cmd + 4 * start, data, 4 * n));
        for (unsigned j = 0; j < n; ++j)
            for (unsigned k = 0; k < 2; ++k)
                REQUIRE(v2_put(b+k, V2_CMD + 4 * (start + j), data[j]));
    }
    REQUIRE(v2_upload(a, 2, cmd + 16384, data, 4096));
    for (unsigned j = 0; j < 1024; ++j)
        for (unsigned k = 0; k < 2; ++k)
            REQUIRE(v2_put(b+k, V2_CMD + 16384 + 4 * j, data[j]));
    for (unsigned unit = 0; unit < 2; ++unit) {
        unsigned off = V2_TEX + unit * V2_TMU_APERTURE + 31 * 4096;
        REQUIRE(v2_upload(a, 2, bar + off, data, 4096));
        for (unsigned j = 0; j < 1024; ++j)
            for (unsigned k = 0; k < 2; ++k)
                REQUIRE(v2_put(b+k, off + 4 * j, data[j]));
    }
    // The slave's own mapping writes only that board.
    REQUIRE(v2_upload(a, 2, a[1].base + V2_TEX, data, 16));
    for (unsigned j = 0; j < 4; ++j) REQUIRE(v2_put(b+1, V2_TEX + 4*j, data[j]));
    REQUIRE(!memcmp(a, b, bytes));

    // Decline the complete transfer before touching the first card.
    REQUIRE(v2_put(a+1, V2_CMD + 32768 + 16, 0));
    memcpy(b, a, bytes);
    REQUIRE(!v2_upload(a, 2, cmd + 32768, data, 24));
    REQUIRE(!v2_upload(a, 2, cmd + V2_SWIZZLE, data, 16));
    REQUIRE(!v2_upload(a, 2, cmd + 65536, data, 16));
    REQUIRE(!v2_upload(a, 2, bar + V2_LFB, data, 16));
    REQUIRE(!v2_upload(a, 2, bar + V2_CMD_BUMP, data, 16));
    REQUIRE(!v2_upload(a, 2, tex + 2, data, 16));
    REQUIRE(!v2_upload(a, 2, tex, data, 15));
    REQUIRE(!v2_upload(a, 2, tex + 4092, data, 16));
    REQUIRE(!v2_upload(a, 2, tex + 131072, data, 16));
    REQUIRE(!v2_upload(a, 2, tex, data, UINT32_MAX - 3));
    REQUIRE(!v2_upload(a, 2, tex, data, 0));
    REQUIRE(!v2_upload(a, 2, tex, data, 4097));
    a[1].texbase[0] = b[1].texbase[0] = V2_WORDS - 4;
    REQUIRE(!v2_upload(a, 2, tex, data, 16));
    a[1].mode[1] = b[1].mode[1] = 0;
    REQUIRE(!v2_upload(a, 2, tex + V2_TMU_APERTURE, data, 16));
    a[1].reg[V2_INIT7/4] &= ~V2_MANUAL;
    b[1].reg[V2_INIT7/4] &= ~V2_MANUAL;
    REQUIRE(!v2_upload(a, 2, cmd + 49152, data, 16));
    REQUIRE(!memcmp(a, b, bytes));
    free(setup);
    free(b);
    free(a);
    puts("Voodoo2 uploads: manual FIFO masks, both TMUs, snooping and rejection atomicity OK");
}
