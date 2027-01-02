// Direct3D 9 separates a stream layout from the vertex program.
// D3DVERTEXELEMENT9 entries in DP2 are counted, with no END marker.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { CREATE_DECL9 = 71, DELETE_DECL9, SET_DECL9 };

static VertexDecl9 **find_decl9(Frame *f, DWORD key, BOOL create)
{
    for (unsigned i = 0; i < f->decl_count; ++i)
        if (f->decl[i]->handle == key) return &f->decl[i];
    return create && f->decl_count < DECL_HANDLES9 ? f->decl + f->decl_count : NULL;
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

static RS8Field input_field9(const Element9 *e)
{
    return (RS8Field){e->stream, e->field >> 8, rs8_vs_width9((e->field & 255) - 1)};
}

static BOOL elements9(VertexDecl9 *decl, const BYTE *p, unsigned count, const Frame *f)
{
    unsigned streams = f->vs20 ? RS8_STREAMS : 1;
    unsigned in[RS8_VS_INPUTS] = {0}, end[RS8_STREAMS] = {0};
    const Element9 *order[RS8_VS_INPUTS] = {0}, *second[2] = {0};
    BOOL transformed = FALSE, fixed = TRUE, shared = FALSE;
    for (unsigned i = 0; i < count; ++i, p += 8) {
        DWORD offset = word(p + 2), type = p[4], usage = p[6], index = p[7];
        unsigned bytes = f->vertex_formats ? rs8_vs_width9(type) : rs8_vs_width(type);
        unsigned stream = word(p);
        if (stream >= streams || (offset & 3) ||
            !bytes || offset + bytes > RS8_MAX_STRIDE ||
            p[5] || usage > 13 || index > 15) return FALSE;
        // An untransformed declaration may reinterpret the same bytes
        // in several formats, start inside a previous field or go back
        // to a lower offset. Validate each separate read against stride.
        if (offset < end[stream]) shared = TRUE;
        end[stream] = offset + bytes;
        if (stream) decl->multiple = TRUE;
        decl->element[i].stream = stream;
        DWORD semantic = usage | (index << 16);
        for (unsigned j = 0; j < i; ++j)
            if (decl->element[j].semantic == semantic) return FALSE;
        decl->element[i].semantic = semantic;
        decl->element[i].field = (offset << 8) | (type + 1);
        if (usage == 9 && !index) transformed = TRUE;
        if (f->vertex_tween && index == 1 && (usage == 0 || usage == 3)) {
            second[usage == 3] = &decl->element[i];
            continue;
        }
        int slot = fixed_slot9(usage, index);
        if (slot < 0) fixed = FALSE;
        else if (in[slot]) return FALSE;
        else {
            in[slot] = decl->element[i].field;
            order[slot] = &decl->element[i];
        }
    }
    // POSITIONT is already in screen coordinates and must remain
    // ordered in stream zero, even with the shared-offset capability.
    if ((shared && !f->vertex_formats) || (transformed && (shared || decl->multiple))) return FALSE;
    decl->count = count;
    if (fixed) {
        // The fixed-function host expects tightly packed FVF order.
        // Keep compatible single-buffer layouts on the ordinary path.
        unsigned stride = 0, k = 0;
        decl->packed = decl->multiple;
        for (unsigned j = 0; j < RS8_VS_INPUTS; ++j) if (order[j]) {
            RS8Field field = input_field9(order[j]);
            decl->fixed[k++] = field;
            if (field.offset != stride) decl->packed = TRUE;
            in[j] = (stride << 8) | (in[j] & 255);
            stride += field.size;
        }
        if (second[0] || second[1]) {
            // Preserve the original elements for a subsequent shader.
            // A non-tweenable declaration may still be programmable.
            if (transformed || in[1] || in[2] || (second[1] && !in[3])) return !transformed;
            for (unsigned j = 0; j < 2; ++j) if (second[j]) {
                if ((second[j]->field & 255) != 3) return TRUE; // FLOAT3 only
                decl->fixed[k++] = input_field9(second[j]);
                decl->tween_layout |= j ? RS8_TWEEN_NORMAL : RS8_TWEEN_POSITION;
            }
            decl->packed = TRUE;
        }
        // Direct3D 9.0c maps XYZB2 | LASTBETA_D3DCOLOR to a
        // D3DCOLOR weight plus UBYTE4 indices. Fixed T&L consumes
        // the original float in that slot. Preserve the declaration
        // itself for any shader subsequently bound to the same data.
        if (f->matrix_palette && in[1] == 12*256+5 && in[2] == 16*256+6)
            in[1] = 12*256+1;
        if ((!decl->packed || streams > 1 || decl->tween_layout) && stride <= RS8_MAX_STRIDE)
            fixed_layout8(in, transformed, f->sm3, &decl->fvf);
    }
    // SWVP for SM3 can supply e.g. POSITIONT plus float4 COLOR0.
    // Only ps_3_0 can consume a transformed non-FVF declaration.
    if (transformed && !decl->fvf && f->sm3 && count &&
        decl->element[0].semantic == 9 && decl->element[0].field == 4) {
        decl->fvf = RS8_PS30_SCREEN;
        decl->packed = FALSE;
    }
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
        if (!elements9(decl, data + *off, n, f)) {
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
