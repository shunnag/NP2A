// DP2 STATESET for ordinary (non-pure) Direct3D devices. The runtime
// expands even the predefined groups into BEGIN, setters and END. Record
// normalized values, never the command buffer, shader pointers or surfaces.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
_Static_assert(__builtin_offsetof(RS8Transform, height) == __builtin_offsetof(RS8Transform, x) + 12 &&
               __builtin_offsetof(RS8Transform, far_z) == __builtin_offsetof(RS8Transform, near_z) + 4 &&
               sizeof(((RS8Transform *)0)->surface) == 68, "DP2 state spans");
_Static_assert(sizeof(((RS8PSBinding *)0)->constants) == 8 * 16, "ps_1_x constants");
enum {
    BLOCK_BEGIN, BLOCK_END, BLOCK_DELETE, BLOCK_EXECUTE, BLOCK_CAPTURE,
    BLOCK_WORDS = 16384
};
struct StateBlock8 {
    DWORD handle, capacity, count;
    DWORD words[];
};

static void free_blocks8(Frame *f)
{
    if (f->recording) EngFreeMem(f->recording);
    f->recording = NULL;
    while (f->block_count) EngFreeMem(f->blocks[--f->block_count]);
}

// Only the driver chooses the destination field and its size. Store an
// offset within this context so a capture can revisit exactly those bytes.
// Special entries use a non-pointer key, e.g. a sparse light index.
static BOOL remember8(Frame *f, unsigned kind, DWORD key, const void *value, unsigned bytes)
{
    struct StateBlock8 *b = f->recording;
    if (!b || !bytes || bytes % 4 || bytes / 4 > BLOCK_WORDS - 2) return FALSE;
    unsigned size = 2 + bytes / 4;
    if (size > BLOCK_WORDS - b->count) return FALSE;
    if (size > b->capacity - b->count) {
        unsigned capacity = b->capacity;
        while (capacity < b->count + size) capacity *= 2;
        struct StateBlock8 *next = EngAllocMem(0, sizeof(*b) + capacity * 4, 0x42533352);
        if (!next) return FALSE;
        vertex_copy8(next, b, sizeof(*b) + b->count * 4);
        next->capacity = capacity;
        EngFreeMem(b);
        f->recording = b = next;
    }
    DWORD *entry = b->words + b->count;
    entry[0] = (kind << 16) | size;
    entry[1] = key;
    vertex_copy8(entry + 2, value, bytes);
    b->count += size;
    return TRUE;
}

static BOOL block_field8(Frame *f, const void *field, const void *value, unsigned bytes)
{
    ULONG_PTR offset = (ULONG_PTR)field - (ULONG_PTR)f;
    if (offset >= sizeof(*f) || bytes > sizeof(*f) - offset) return FALSE;
    return remember8(f, BLOCK_FIELD, (DWORD)offset, value, bytes);
}

static BOOL restore8(Frame *f, struct StateBlock8 *b, BOOL capture)
{
    for (unsigned off = 0; off < b->count;) {
        DWORD *entry = b->words + off, *value = entry + 2;
        DWORD size = entry[0] & 65535, key = entry[1];
        switch (entry[0] >> 16) {
        case BLOCK_FIELD: {
            BYTE *field = (BYTE *)f + key;
            if (capture) vertex_copy8(value, field, (size - 2) * 4);
            else vertex_copy8(field, value, (size - 2) * 4);
            break;
        }
        case BLOCK_VERTEX:
            if (capture) *value = f->active_vs ? f->active_vs->handle : f->stream.fvf;
            else if (!bind_vertex8(f, *value)) return FALSE;
            break;
        case BLOCK_DECL:
            if (capture) *value = f->declaration;
            else if (!set_decl9(f, *value)) return FALSE;
            break;
        case BLOCK_FUNCTION:
            if (capture) *value = f->function ? f->function->shader.handle : 0;
            else if (!set_func9(f, *value)) return FALSE;
            break;
        case BLOCK_PIXEL:
            if (capture) *value = f->active_ps ? f->active_ps->handle : 0;
            else if (!set_pixel8(f, *value)) return FALSE;
            break;
        case BLOCK_LIGHT:
            if (capture) {
                const RS8Light *s = source8(f, key, FALSE);
                vertex_copy8(value, s ? s : &default_light8, sizeof(*s));
            } else if (!light8(f, key, 2, (const BYTE *)value)) return FALSE;
            break;
        case BLOCK_ENABLE:
            if (capture) {
                *value = 1; // DP2 SETLIGHT_DISABLE
                for (unsigned i = 0; i < f->tl.count; ++i)
                    if (f->enabled[i] == key) *value = 0;
            } else if (!light8(f, key, *value, NULL)) return FALSE;
            break;
        default: return FALSE;
        }
        off += size;
    }
    return TRUE;
}

static BOOL block_operation8(Frame *f, DWORD op, DWORD key)
{
    if (!key) return FALSE;
    if (f->recording) {
        if (op != BLOCK_END || key != f->recording->handle) return FALSE;
        f->blocks[f->block_count++] = f->recording;
        f->recording = NULL;
        return TRUE;
    }
    unsigned i = 0;
    while (i < f->block_count && f->blocks[i]->handle != key) ++i;
    if (op == BLOCK_BEGIN) {
        if (i != f->block_count || i == BLOCK_HANDLES) return FALSE;
        unsigned capacity = 64;
        struct StateBlock8 *b = EngAllocMem(0, sizeof(*b) + capacity * 4, 0x42533352);
        if (!b) return FALSE;
        b->handle = key;
        b->capacity = capacity;
        b->count = 0;
        f->recording = b;
        return TRUE;
    }
    if (i == f->block_count) return FALSE;
    if (op == BLOCK_DELETE) {
        EngFreeMem(f->blocks[i]);
        f->blocks[i] = f->blocks[--f->block_count];
        return TRUE;
    }
    if (op == BLOCK_EXECUTE || op == BLOCK_CAPTURE)
        return restore8(f, f->blocks[i], op == BLOCK_CAPTURE);
    return FALSE;
}
