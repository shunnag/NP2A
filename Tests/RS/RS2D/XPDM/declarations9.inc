// Direct3D 9 separates a stream layout from the vertex program.
// D3DVERTEXELEMENT9 entries in DP2 are counted, with no END marker.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { CREATE_DECL9 = 71, DELETE_DECL9, SET_DECL9 };

static VertexDecl9 **find_decl9(Frame *f, DWORD key, BOOL create)
{
    for (unsigned i = 0; i < f->decl_count; ++i)
        if (f->decl[i]->handle == key) return &f->decl[i];
    return create && f->decl_count < VS_HANDLES ? f->decl + f->decl_count : NULL;
}

// Translate only an exact fixed-function layout. Other valid declarations
// can be bound before a compatible program is selected.
static int fixed_slot9(unsigned usage, unsigned index)
{
    switch (usage) {
    case 0: case 9: return !index ? 0 : -1; // POSITION / POSITIONT
    case 1: case 2: case 3: case 4: return !index ? (int)usage : -1;
    case 5: return index < 8 ? 7 + (int)index : -1;
    case 10: return index < 2 ? 5 + (int)index : -1;
    default: return -1;
    }
}

static BOOL elements9(VertexDecl9 *decl, const BYTE *p, unsigned count)
{
    unsigned in[RS8_VS_INPUTS] = {0}, end = 0;
    BOOL transformed = FALSE, fixed = TRUE;
    for (unsigned i = 0; i < count; ++i, p += 8) {
        DWORD offset = word(p + 2), type = p[4], usage = p[6], index = p[7];
        unsigned bytes = rs8_vs_width(type);
        if (word(p) || (offset & 3) || offset < end || !bytes || offset + bytes > RS8_MAX_STRIDE ||
            p[5] || usage > 13 || index > 15) return FALSE;
        end = offset + bytes;
        DWORD semantic = usage | (index << 16);
        for (unsigned j = 0; j < i; ++j)
            if (decl->element[j].semantic == semantic) return FALSE;
        decl->element[i].semantic = semantic;
        decl->element[i].field = (offset << 8) | (type + 1);
        if (usage == 9 && !index) transformed = TRUE;
        int slot = fixed_slot9(usage, index);
        if (slot < 0) fixed = FALSE;
        else if (in[slot]) return FALSE;
        else in[slot] = decl->element[i].field;
    }
    decl->count = count;
    if (fixed) fixed_layout8(in, transformed, &decl->fvf);
    return !transformed || decl->fvf;
}

static void link_vertex9(Frame *, const VertexDecl9 *);

static BOOL set_decl9(Frame *f, DWORD key)
{
    VertexDecl9 **slot = (key & 1) ? find_decl9(f, key, FALSE) : NULL;
    if ((key & 1) && !slot) return FALSE;
    f->declaration = key;
    link_vertex9(f, slot ? *slot : NULL);
    return TRUE;
}

static BOOL declaration9(Frame *f, DWORD op, DWORD count, const BYTE *data, DWORD *off, DWORD length)
{
    if (!count) return FALSE;
    for (unsigned i = 0; i < count; ++i) {
        if (!allow(*off, 4, length)) return FALSE;
        DWORD key = wide(data + *off);
        *off += 4;
        if (op == SET_DECL9) {
            if (!set_decl9(f, key)) return FALSE;
            continue;
        }
        if (!(key & 1)) return FALSE;
        VertexDecl9 **slot = find_decl9(f, key, op == CREATE_DECL9);
        if (!slot) return FALSE;
        if (op == DELETE_DECL9) {
            if (key == f->declaration) set_decl9(f, 0);
            EngFreeMem(*slot);
            unsigned tail = --f->decl_count;
            if (slot != f->decl + tail) *slot = f->decl[tail];
            f->decl[tail] = NULL;
            continue;
        }
        if (!allow(*off, 4, length)) return FALSE;
        DWORD n = wide(data + *off);
        *off += 4;
        if (!n || n > ELEMENTS9 || !allow(*off, n * 8, length)) return FALSE;
        VertexDecl9 *decl = EngAllocMem(FL_ZERO_MEMORY, sizeof(*decl), 0x39445352);
        if (!decl) return FALSE;
        decl->handle = key;
        if (!elements9(decl, data + *off, n)) {
            EngFreeMem(decl);
            return FALSE;
        }
        if (*slot) EngFreeMem(*slot);
        else ++f->decl_count;
        *slot = decl;
        if (key == f->declaration) set_decl9(f, key);
        *off += n * 8;
    }
    return TRUE;
}
