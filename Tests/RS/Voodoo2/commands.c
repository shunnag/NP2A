/* Emit the original scene's register writes as immutable driver data.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#include "transport.h"

static void emit(const char *name, const V2Stream *s)
{
    printf("static const Write %s[] = {\n", name);
    for (unsigned i = 0; i < s->n; ++i) {
        const V2Write *w = s->words + i;
        if (w->offset >= 0x1000000 || (w->offset & 3)) abort();
        printf("{0x%x,0x%x},\n", w->offset, w->value);
    }
    puts("};");
}

int main(void)
{
    static V2Stream stream, fifo;
    v2_mode(&stream, 800, 600, true);
    emit("setupWords", &stream);
    v2_scene(&stream, 800, 600);
    emit("paintWords", &stream);
    v2_z_scene(&stream, 800, 600);
    unsigned after = v2_pack(&fifo, &stream, false);
    printf("#define AFTER_FIFO 0x%xu\n", after);
    emit("depthWords", &fifo);
    stream.n = 0;
    v2_push(&stream, V2_SWAP, 1);
    emit("restoreWords", &stream);
    v2_mode(&stream, 1024, 768, true);
    emit("secondaryMode", &stream);
    for (unsigned i = 0; i < stream.n; ++i)
        if (stream.words[i].offset == V2_INIT1) stream.words[i].value |= V2_OUTPUT;
    emit("primaryMode", &stream);
    v2_scene(&stream, 1024, 768);
    after = v2_pack(&fifo, &stream, true);
    printf("#define AFTER_WIDE 0x%xu\n", after);
    emit("wideWords", &fifo);
    printf("#define SELECT_3D %uu\n#define OUTPUT_REG 0x%xu\n", V2_3D, V2_INIT0);
    return 0;
}
