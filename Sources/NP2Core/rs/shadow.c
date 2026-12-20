// NP2A-RS | Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
// A vCPU can exercise real x86 loads/stores under the optional Arm
// memory model. Never expose host pointers or map the machine into it.
#include "trace.h"
#include <string.h>

enum { behind = 128, ahead = 1024 };
typedef struct {
    RSFrame frame;
    uint8_t bytes[RS_MAX_MEMORY * (behind + ahead)];
} Shadow;
_Static_assert(sizeof(Shadow) <= RS_HOST_MAX_FRAME, "guest frame too small");

typedef struct {
    uintptr_t begin, end; // physical backing in the caller, never serialized
    unsigned position;
} Slice;

static inline uint32_t address(const RSFrame *s, const RSOp *o)
{
    uint32_t a = o->disp;
    if (o->base < 8) a += s->r[o->base];
    if (o->index < 8) a += s->r[o->index] << o->scale;
    return (o->mode & RS_AS32) ? a : (uint16_t)a;
}

// One owner runs the CPU between device events. Start with a subset of
// each proven window. Merge aliases before copying, even when segment
// bases, widths or paging translations differ. A guard exit simply returns
// at the last complete iteration. No RAM is committed after an HV failure.
bool rs_vm_memory(RSVirtual *vm, const uint32_t *words, unsigned bytes,
                  const RSBlock *b, RSFrame *s)
{
    const RSPlan *p = &b->plan;
    if (!p->nmem || p->nmem > RS_MAX_MEMORY || p->video || p->locked || p->bank) return false;
    Shadow image;
    memset(&image.frame, 0, sizeof(image.frame));
    memcpy(&image.frame, s, offsetof(RSFrame, lhs));
    if (p->cursor) image.frame.direction = s->direction;
    Slice part[RS_MAX_MEMORY], sorted[RS_MAX_MEMORY];
    for (unsigned i = 0; i < p->nmem; ++i) {
        const RSOp *o = &b->op[p->memory[i]];
        unsigned w = o->src == RS_MEM ? rs_src_width(o) : o->width;
        uint32_t a = address(s, o);
        RSWindow win = s->window[i];
        uint32_t left = a - win.first;
        if (left > win.span) return false;
        uint32_t right = win.span - left;
        if (left > behind) left = behind;
        if (right > ahead - w) right = ahead - w;
        image.frame.window[i] = rs_window(0, a - left, left + right);
        uintptr_t start = win.bias + a - left;
        part[i] = (Slice){start, start + left + right + w, 0};
        unsigned j = i;
        while (j && sorted[j-1].begin > start) {
            sorted[j] = sorted[j-1];
            --j;
        }
        sorted[j] = part[i];
    }
    unsigned groups = 0, used = 0;
    for (unsigned i = 0; i < p->nmem; ++i) {
        Slice q = sorted[i];
        if (groups && q.begin < sorted[groups-1].end) {
            if (sorted[groups-1].end < q.end) sorted[groups-1].end = q.end;
        } else sorted[groups++] = q;
    }
    for (unsigned j = 0; j < groups; ++j) {
        Slice *q = &sorted[j];
        size_t n = q->end - q->begin;
        if (n > sizeof(image.bytes) - used) return false;
        q->position = used;
        memcpy(image.bytes + used, (const void *)q->begin, n);
        used += (unsigned)n;
    }
    for (unsigned i = 0; i < p->nmem; ++i) {
        unsigned j = 0;
        while (j < groups && sorted[j].end <= part[i].begin) ++j;
        if (j == groups || sorted[j].begin > part[i].begin || sorted[j].end < part[i].end) return false;
        part[i].position = sorted[j].position + (unsigned)(part[i].begin - sorted[j].begin);
        RSWindow *w = image.frame.window + i;
        w->bias = RS_VM_FRAME_ADDRESS + offsetof(Shadow, bytes) + part[i].position - w->first;
    }
    if (!rs_vm_run(vm, words, bytes, &image, offsetof(Shadow, bytes) + used)) return false;
    if (image.frame.iterations) {
        // Commit only the originally writable regions. Consult the local
        // slice table, never addresses supplied by the vCPU.
        for (unsigned i = 0; i < p->nmem; ++i) {
            if (rs_stores(&b->op[p->memory[i]]))
                memcpy((void *)part[i].begin, image.bytes + part[i].position, part[i].end - part[i].begin);
        }
    }
    memcpy(s, &image.frame, offsetof(RSFrame, window));
    return true;
}
