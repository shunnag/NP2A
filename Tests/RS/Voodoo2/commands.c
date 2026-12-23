/* Emit the original scene's register writes as immutable driver data.
 * Copyright (c) 2026 shunnag. MIT licence (see LICENSE). */
#include <stdio.h>
#include "orbit.h"
#ifdef V2_TEXTURE_SCENE
#include "texture-scene.h"
#endif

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
#ifdef V2_TEXTURE_SCENE
    texture_scene(&stream);
#else
    v2_scene(&stream, 1024, 768);
#endif
    after = v2_pack(&fifo, &stream, true);
    printf("#define AFTER_WIDE 0x%xu\n", after);
    emit("wideWords", &fifo);
    printf("#define SELECT_3D %uu\n#define OUTPUT_REG 0x%xu\n", V2_3D, V2_INIT0);
#if defined(V2_GLIDE) && V2_GLIDE != 3
    /* The independent triangle list is longer than a strip. Give only
       this pass 128 KiB. The earlier 64 KiB trials still exercise wrap. */
    const unsigned ring = V2_LIST_BASE, words = TRI_LIST_WORDS;
#else
    const unsigned ring = V2_RING_BASE, words = ORBIT_WORDS;
#endif
    unsigned index = orbit_prefix(&fifo, &stream, ring, words);
    emit("orbitPrefix", &fifo);
    printf("#define ORBIT_INDEX %uu\n#define ORBIT_SWAP 0x%xu\n", index, 0x10001 | (V2_SWAP << 1));
    printf("#define ORBIT_BASE 0x%xu\n#define ORBIT_BUMP 0x%xu\n", V2_CMD, V2_CMD_BUMP);
    printf("#define ORBIT_INIT 0x%xu\n#define AFTER_ORBIT 0x%xu\n",
           V2_INIT7, ring + (index + words + 2)*4);
    puts("static const Projection orbit[ORBIT_FRAMES][ORBIT_POINTS] = {");
    Projection points[ORBIT_POINTS];
    for (unsigned f = 0; f < ORBIT_FRAMES; ++f) {
        orbit_project(points, f);
        puts("{");
        for (unsigned i = 0; i < ORBIT_POINTS; ++i) {
            const Projection *p = points+i;
            printf("{%u,%u,%u,%u,%u},\n", p->x, p->y, p->z, p->bg, p->r);
        }
        puts("},");
    }
    puts("};");
    return 0;
}
