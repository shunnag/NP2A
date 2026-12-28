// DirectX 8 programmable vertex state. Never dereference a shader handle;
// DirectX 8 only guarantees that it is distinct from FVF codes. Keep the
// live declarations and program constants in the owning Direct3D context.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { CREATE_VS = 45, DELETE_VS = 46, CONSTANTS_VS = 48 };
#ifdef RS_XPDM_GPU
enum { CONSTANTS_VSI = 77, CONSTANTS_VSB = 83 };
#endif

static void free_programs8(Frame *f)
{
#ifdef RS_XPDM_GPU
    while (f->decl_count) {
        unsigned i = --f->decl_count;
        EngFreeMem(f->decl[i]);
        f->decl[i] = NULL;
    }
    f->declaration = 0;
    f->tween_layout = f->gather.count = 0;
    f->function = NULL;
    while (f->function_count) {
        unsigned i = --f->function_count;
        EngFreeMem(f->functions[i]);
        f->functions[i] = NULL;
    }
#endif
    f->active_vs = NULL;
    while (f->vs_count) {
        unsigned i = --f->vs_count;
        EngFreeMem(f->vs[i]);
        f->vs[i] = NULL;
    }
}

static VertexFunction8 **find_vertex8(Frame *f, DWORD handle, BOOL create)
{
    for (unsigned i = 0; i < f->vs_count; ++i)
        if (f->vs[i]->handle == handle) return &f->vs[i];
    return create && f->vs_count < VS_HANDLES ? &f->vs[f->vs_count] : NULL;
}

static BOOL vs_declare8(VertexFunction8 *s, const BYTE *p, unsigned bytes)
{
    BOOL stream = FALSE;
    DWORD cursor = 0;
    while (bytes >= 4) {
        DWORD token = wide(p);
        p += 4;
        bytes -= 4;
        if (token == 0xffffffffu) return !bytes && cursor;
        if (!token) continue;
        switch (token >> 29) {
        case 1: // One independent stream. No tessellator.
            if (stream || token != 0x20000000u) return FALSE;
            stream = TRUE;
            break;
        case 2: {
            if (!stream) return FALSE;
            unsigned type = (token >> 16) & 15;
            if (token & 0x10000000u) {
                if ((token & 0x0ff0ffffu) || !type) return FALSE;
                cursor += type * 4; // D3DVSD_SKIP counts DWORDs
            } else {
                unsigned reg = token & 31;
                if ((token & 0x0ff0ffe0u) || !rs8_vs_width(type)) return FALSE;
#ifdef RS_XPDM_GPU
                if (reg == 16) {
                    if (s->normal2 || type != 2) return FALSE;
                    s->normal2 = (cursor << 8) | 3;
                } else
#endif
                {
                    if (reg >= RS8_VS_INPUTS || s->code.input[reg]) return FALSE;
                    s->code.input[reg] = (cursor << 8) | (type + 1);
                }
                cursor += rs8_vs_width(type);
            }
            if (cursor > RS8_MAX_STRIDE) return FALSE;
            break;
        }
        case 4: {
            unsigned first = token & 127, count = (token >> 25) & 15;
            unsigned length = count * 16;
            if ((token & 0x01ffff80u) || !count || first + count > RS8_VS_CONSTANTS ||
                length > bytes) return FALSE;
            vertex_copy8(s->initial.bits[first], p, length);
            for (unsigned j = first; j < first + count; ++j)
                s->defined[j / 32] |= 1u << (j % 32);
            p += length;
            bytes -= length;
            break;
        }
        default: return FALSE;
        }
    }
    return FALSE;
}

static BOOL vs_semantic9(DWORD *semantic, DWORD usage, DWORD dest)
{
    unsigned reg = dest & 0x7ff;
    if ((usage & ~0x000f000fu) != 0x80000000u || (usage & 15) > 13 ||
        (dest & ~0x7ffu) != 0x900f0000u || reg >= RS8_VS_INPUTS || semantic[reg]) return FALSE;
    DWORD id = 1 + (usage & 0x000f000fu);
    for (unsigned k = 0; k < RS8_VS_INPUTS; ++k) if (semantic[k] == id) return FALSE;
    semantic[reg] = id;
    return TRUE;
}

// Strip comments and DEF data while the DP2 command buffer is pinned.
// Only complete instructions from the supported register files survive.
static BOOL vs_code8(VertexFunction8 *s, const BYTE *p, unsigned bytes, DWORD *semantic)
{
    if (bytes < 8 || (wide(p) != 0xfffe0101u && wide(p) != 0xfffe0100u)) return FALSE;
    p += 4;
    bytes -= 4;
    unsigned count = 0, mask = 0;
    RS8VSCode *fn = &s->code;
    while (bytes >= 4) {
        DWORD op = wide(p);
        if (op == 0xffff) return bytes == 4 && mask == 15;
        if ((op & 0x8000ffffu) == 0xfffe) {
            unsigned n = ((op >> 16) + 1) * 4;
            if (n > bytes) return FALSE;
            p += n;
            bytes -= n;
        } else if (op == 31 && semantic) {
            // vs_1_1 from DDI 9 declares v# by semantic. It is not
            // executable code and need not occupy a shader slot.
            if (bytes < 12 || count) return FALSE;
            if (!vs_semantic9(semantic, wide(p + 4), wide(p + 8))) return FALSE;
            p += 12;
            bytes -= 12;
        } else if (op == 81) {
            if (bytes < 24) return FALSE;
            unsigned d = wide(p + 4), index = d & 0x7ff;
            if ((d & ~0x7ffu) != 0xa00f0000u || index >= RS8_VS_CONSTANTS) return FALSE;
            vertex_copy8(s->initial.bits[index], p + 8, 16);
            s->defined[index / 32] |= 1u << (index % 32);
            p += 24;
            bytes -= 24;
        } else {
            if (++count > RS8_VS_SLOTS) return FALSE;
            if (!op) {
                p += 4;
                bytes -= 4;
                continue;
            }
            unsigned n = 2 + rs8_vs_sources(op);
            if (n * 4 > bytes || n + fn->size > RS8_VS_WORDS) return FALSE;
            unsigned *words = fn->code + fn->size;
            vertex_copy8(words, p, n * 4);
            RS8VSInstruction inst;
            if (!rs8_vs_decode(&inst, words, n)) return FALSE;
            // A DDI 9 declaration names every v# read by this function.
            // Matrix instructions can use a consecutive run of v# rows.
            if (semantic) for (unsigned j = 0; j < n - 2; ++j) {
                unsigned arg = inst.arg[j] & 255;
                if (arg < RS8_VS_V || arg >= RS8_VS_V + RS8_VS_INPUTS) continue;
                unsigned rows = j == 1 ? inst.rows : 1;
                for (unsigned k = 0; k < rows; ++k)
                    if (!semantic[arg - RS8_VS_V + k]) return FALSE;
            }
            if (inst.result == RS8_VS_POS) mask |= inst.mask;
            fn->size += n;
            p += n * 4;
            bytes -= n * 4;
        }
    }
    return FALSE;
}

// A declaration with no code can still describe ordinary T&L. Only
// accept layouts with an exact fixed-function representation.
static BOOL fixed_layout8(const unsigned *in, BOOL transformed, BOOL float_colors, DWORD *result)
{
    if (in[0] != (transformed ? 4u : 3u) || in[15]) return FALSE;
    if (transformed && (in[1] || in[2] || in[3])) return FALSE;
    unsigned fvf = transformed ? 4 : 2, offset = transformed ? 16 : 12;
    if (in[1]) {
#ifdef RS_XPDM_GPU
        unsigned fields = in[1] & 255;
        if ((in[1] >> 8) != offset || !fields || fields > 3) return FALSE;
        fvf = 4 + 2 * fields;
        offset += 4 * fields;
#else
        return FALSE;
#endif
    }
    if (in[2]) {
#ifdef RS_XPDM_GPU
        unsigned type = in[2] & 255;
        if ((in[2] >> 8) != offset || (type != 5 && type != 6)) return FALSE;
        fvf = (in[1] ? fvf + 2 : 6) | (type == 6 ? RS8_BETA_BYTES : RS8_BETA_COLOR);
        offset += 4;
#else
        return FALSE;
#endif
    }
    if (in[3]) {
        if (in[3] != offset * 256 + 3) return FALSE;
        fvf |= 16;
        offset += 12;
    }
    if (in[4]) {
        if (in[4] != offset * 256 + 1) return FALSE;
        fvf |= 32;
        offset += 4;
    }
    for (unsigned i = 5; i <= 6; ++i) if (in[i]) {
        BOOL wide_color = transformed && float_colors && in[i] == offset * 256 + 4;
        if (wide_color) fvf |= i == 5 ? RS8_FVF_DIFFUSE4 : RS8_FVF_SPECULAR4;
        else if (in[i] != offset * 256 + 5) return FALSE;
        fvf |= i == 5 ? 64 : 128;
        offset += wide_color ? 16 : 4;
    }
    unsigned count = 0;
    for (unsigned i = 7; i <= 14; ++i) if (in[i]) {
        unsigned components = in[i] & 255;
        if (i != count + 7 || in[i] >> 8 != offset || components > 4) return FALSE;
        fvf |= ((components + 2) & 3) << (16 + 2 * count);
        offset += 4 * components;
        ++count;
    }
    *result = fvf | (count << 8);
    return TRUE;
}

static BOOL vs_fixed8(VertexFunction8 *s)
{
    return !s->code.input[4] && fixed_layout8(s->code.input, FALSE, FALSE, &s->fvf);
}

#ifdef RS_XPDM_GPU
// A declaration-only DX8 shader can interleave both key frames, with
// skips between attributes. Repack the ordinary FVF first. POSITION2
// and NORMAL2 are additional model-space inputs, never shader registers.
static unsigned tween_layout8(VertexFunction8 *s, RS8Gather *g)
{
    const unsigned *in = s->code.input;
    if (in[1] || in[2] || (in[15] && (in[15] & 255) != 3) ||
        (s->normal2 && (!in[3] || (s->normal2 & 255) != 3))) return 0;
    unsigned layout[RS8_VS_INPUTS] = {0}, packed = 0, n = 0;
    for (unsigned i = 0; i < 15; ++i) if (in[i]) {
        unsigned type = in[i] & 255, size = rs8_vs_width(type - 1);
        if (g) g->field[n] = (RS8Field){0, in[i] >> 8, size};
        layout[i] = (packed << 8) | type;
        packed += size;
        ++n;
    }
    if (!fixed_layout8(layout, FALSE, FALSE, &s->fvf)) return 0;
    if (g) {
        g->count = n;
        if (in[15]) g->field[n++] = (RS8Field){0, in[15] >> 8, 12};
        if (s->normal2) g->field[n] = (RS8Field){0, s->normal2 >> 8, 12};
    }
    return (in[15] ? RS8_TWEEN_POSITION : 0) | (s->normal2 ? RS8_TWEEN_NORMAL : 0);
}
#endif

static BOOL complete_vertex8(Frame *f, VertexFunction8 *s, const BYTE *data, DWORD size)
{
#ifdef RS_XPDM_GPU
    if (s->normal2 || (!size && s->code.input[15]))
        return !size && f->vertex_tween && tween_layout8(s, NULL);
#else
    (void)f;
#endif
    return size ? vs_code8(s, data, size, NULL) : vs_fixed8(s);
}

static BOOL set_vertex8(Frame *f, DWORD handle)
{
    VertexFunction8 *s = f->active_vs;
#ifdef RS_XPDM_GPU
    if (f->function) s = NULL; // handle namespaces can overlap
#endif
    if (!s || s->handle != handle) {
        VertexFunction8 **slot = handle ? find_vertex8(f, handle, FALSE) : NULL;
        if (!slot && (handle & 1)) return FALSE;
        f->active_vs = s = slot ? *slot : NULL;
    }
    if (s) {
        // A rebind must still reload declared constants, including DEF overrides.
        for (unsigned w = 0; w < (RS8_VS_CONSTANTS + 31) / 32; ++w)
            for (unsigned mask = s->defined[w]; mask; mask &= mask - 1) {
                unsigned i = w * 32 + __builtin_ctz(mask);
                vertex_copy8(f->constants.bits[i], s->initial.bits[i], 16);
            }
        f->stream.fvf = s->fvf ? s->fvf : handle;
    } else {
        f->active_vs = NULL;
        f->stream.fvf = handle;
    }
    return TRUE;
}

static void free_vertex8(Frame *f, VertexFunction8 *s)
{
    if (f->active_vs == s) {
        f->active_vs = NULL;
        f->stream.fvf = 0;
#ifdef RS_XPDM_GPU
        f->tween_layout = f->gather.count = 0;
#endif
    }
    EngFreeMem(s);
}

static BOOL program_state8(Frame *f, DWORD code, DWORD n, const BYTE *data, DWORD *off, DWORD length)
{
    if (!n || n > 65535) return FALSE;
    unsigned header = code == CREATE_VS ? 12 : code == DELETE_VS ? 4 : 8;
    for (unsigned j = 0; j < n; ++j) {
        if (!allow(*off, header, length)) return FALSE;
        const BYTE *p = data + *off;
        *off += header;
        DWORD key = wide(p);
        if (header == 8) {
            DWORD count = wide(p + 4);
            unsigned limit = RS8_VS_CONSTANTS, step = 16;
            void *base = &f->constants;
#ifdef RS_XPDM_GPU
            if (f->vs20) {
                if (code == CONSTANTS_VS) {
                    limit = RS8_VS20_CONSTANTS;
                    base = &f->constants20;
                } else {
                    limit = 16;
                    if (code == CONSTANTS_VSI) base = &f->vs_int;
                    else { base = &f->vs_bool; step = 4; }
                }
            } else if (code != CONSTANTS_VS) return FALSE;
#endif
            if (!count || !allow(key, count, limit) || !allow(*off, count * step, length)) return FALSE;
            BYTE *dst = (BYTE *)base + key * step;
#ifdef RS_XPDM_GPU
            if (f->recording) {
                if (!block_field8(f, dst, p + 8, count * step)) return FALSE;
            } else
#endif
            vertex_copy8(dst, p + 8, count * step);
            *off += count * step;
            continue;
        }
        if (!key) return FALSE;
        VertexFunction8 **slot = find_vertex8(f, key, code == CREATE_VS);
        if (!slot) return FALSE;
        if (code == DELETE_VS) {
            free_vertex8(f, *slot);
            unsigned tail = --f->vs_count;
            if (slot != &f->vs[tail]) *slot = f->vs[tail];
            f->vs[tail] = NULL;
        } else {
            DWORD decl = wide(p + 4), size = wide(p + 8);
            if (((decl | size) & 3) || !allow(*off, decl, length) ||
                !allow(*off + decl, size, length)) return FALSE;
            VertexFunction8 *s = EngAllocMem(FL_ZERO_MEMORY, sizeof(*s), 0x38565352);
            if (!s) return FALSE;
            s->handle = key;
            if (!vs_declare8(s, p + 12, decl) ||
                !complete_vertex8(f, s, p + 12 + decl, size)) {
                EngFreeMem(s);
                return FALSE;
            }
            // Do not disturb a live shader on a malformed replacement.
            if (*slot) free_vertex8(f, *slot);
            else ++f->vs_count;
            *slot = s;
            *off += decl + size;
        }
    }
    return TRUE;
}
