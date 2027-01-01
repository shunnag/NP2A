// DDI 9 shaders and vertex declarations are separate objects. Bind
// either one first and allow the runtime to reuse a numeric handle in
// both tables. No links to the application's command buffer survive.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
enum { CREATE_FUNC9 = 74, DELETE_FUNC9, SET_FUNC9 };

static VertexFunction9 **find_func9(Frame *f, DWORD key, BOOL create)
{
    for (unsigned i = 0; i < f->function_count; ++i)
        if (f->functions[i]->shader.handle == key) return &f->functions[i];
    return create && f->function_count < VS_HANDLES ? f->functions + f->function_count : NULL;
}

// Derive a shader input from the inline FVF form of SETVERTEXSHADERDECL.
static unsigned fvf_input9(DWORD fvf, DWORD semantic)
{
    int slot = fixed_slot9(semantic & 15, semantic >> 16);
    unsigned position = fvf & 15, tag = fvf & 0xf000, count = (fvf >> 8) & 15;
    if (slot < 0 || count > 8) return 0;
    // Shader declarations can carry a FLOAT4 weight and a fifth
    // beta slot, independently of the three fixed-function weights.
    unsigned weight = 0, index = 0;
    if (position >= 6 && !(position & 1)) {
        unsigned fields = (position - 4) / 2;
        if (tag == RS8_BETA_BYTES) index = 6;
        else if (tag == RS8_BETA_COLOR) index = 5;
        else if (tag) return 0;
        else if (fields == 5) index = 1; // untagged XYZB5
        weight = fields - !!index;
        if (tag == RS8_BETA_COLOR && fields == 2) {
            // GetVertexDeclaration on NT5 returns D3DCOLOR then
            // UBYTE4 for this one FVF. Keep the shader types intact.
            weight = 5;
            index = 6;
        }
    } else if (position != 2 || tag) return 0;
    unsigned offset = 0;
    for (int i = 0; i <= slot; ++i) {
        unsigned size = 0;
        if (i == 0) size = 3; // float3 position
        else if (i == 1) size = weight;
        else if (i == 2) size = index;
        else if (i == 3 && (fvf & 16)) size = 3;
        else if (i == 4 && (fvf & 32)) size = 1;
        else if (i == 5 && (fvf & 64)) size = 5; // D3DCOLOR
        else if (i == 6 && (fvf & 128)) size = 5;
        else if (i >= 7 && (unsigned)(i - 7) < count)
            size = 1 + (((fvf >> (16 + 2*(i - 7))) + 1) & 3);
        if (i == slot) return size ? (offset << 8) | size : 0;
        if (size) offset += rs8_vs_width(size - 1);
    }
    return 0;
}

static void link_vertex9(Frame *f, const VertexDecl9 *decl)
{
    DWORD fvf = decl ? decl->fvf : f->declaration;
    f->active_vs = NULL;
    f->tween_layout = f->gather.count = 0;
    BOOL repeat = f->vs20 && f->stream.vb && !f->stream.stride;
    if (!f->function || (fvf & 14) == 4) {
        if (decl && fvf && fvf != RS8_PS30_SCREEN && (decl->packed || repeat)) {
            f->tween_layout = decl->tween_layout;
            f->gather.count = decl->count - rs8_tween_fields(decl->tween_layout);
            vertex_copy8(f->gather.field, decl->fixed, decl->count * sizeof(RS8Field));
        }
        f->stream.fvf = fvf;
        return;
    }
    // An incompatible pairing is legal between two setters, but not
    // on a draw. Only commit a complete mapping to the active stream.
    f->stream.fvf = 0;
    if (!f->declaration) return;
    VertexFunction9 *fn = f->function;
    unsigned packed = 0;
    for (unsigned i = 0; i < RS8_VS_INPUTS; ++i) {
        DWORD id = fn->semantic[i], field = 0;
        if (!id) continue;
        if (decl) {
            for (unsigned j = 0; j < decl->count; ++j)
                if (decl->element[j].semantic == id - 1) {
                    const Element9 *e = &decl->element[j];
                    field = e->field;
                    if (decl->multiple || repeat) {
                        RS8Field part = input_field9(e);
                        f->gather.field[f->gather.count++] = part;
                        field = (packed << 8) | (field & 255);
                        packed += part.size;
                    }
                    break;
                }
        } else field = fvf_input9(fvf, id - 1);
        if (!field) return;
        fn->shader.code.input[i] = field;
    }
    f->active_vs = &fn->shader;
    f->stream.fvf = fn->shader.handle;
}

static BOOL set_func9(Frame *f, DWORD key)
{
    VertexFunction9 **slot = key ? find_func9(f, key, FALSE) : NULL;
    if (key && !slot) return FALSE;
    f->function = key ? *slot : NULL;
    return set_decl9(f, f->declaration);
}

#include "functions20.inc"

// Unlike DDI 8, a DEF is local to its shader and takes priority over
// subsequent global writes. Never leak that override into other shaders.
static const void *constants9(Frame *f)
{
    VertexFunction9 *fn = f->function;
    if (fn->shader.code.size == RS8_VS20 || fn->shader.code.size == RS8_VS2X ||
        fn->shader.code.size == RS8_VS30)
        return constants20(f, (VertexFunction20 *)fn);
    if (!fn->local_constants) return &f->constants;
    vertex_copy8(&f->local_vs, &f->constants, sizeof f->local_vs);
    for (unsigned j = 0; j < (RS8_VS_CONSTANTS + 31) / 32; ++j) {
        for (unsigned bits = fn->shader.defined[j]; bits; bits &= bits - 1) {
            unsigned i = j * 32 + __builtin_ctz(bits);
            vertex_copy8(f->local_vs.bits[i], fn->shader.initial.bits[i], 16);
        }
    }
    return &f->local_vs;
}

static BOOL function9(Frame *f, DWORD op, DWORD count, const BYTE *data, DWORD *off, DWORD length)
{
    if (!count) return FALSE;
    for (unsigned i = 0; i < count; ++i) {
        if (!allow(*off, 4, length)) return FALSE;
        DWORD key = wide(data + *off);
        *off += 4;
        if (op == SET_FUNC9) {
            if (!set_func9(f, key)) return FALSE;
            continue;
        }
        if (!key) return FALSE;
        VertexFunction9 **slot = find_func9(f, key, op == CREATE_FUNC9);
        if (!slot) return FALSE;
        if (op == DELETE_FUNC9) {
            if (f->function == *slot && !set_func9(f, 0)) return FALSE;
            EngFreeMem(*slot);
            unsigned tail = --f->function_count;
            if (slot != f->functions + tail) *slot = f->functions[tail];
            f->functions[tail] = NULL;
            continue;
        }
        if (!allow(*off, 4, length)) return FALSE;
        DWORD bytes = wide(data + *off);
        *off += 4;
        if ((bytes & 3) || !allow(*off, bytes, length)) return FALSE;
        DWORD version = bytes >= 4 ? wide(data + *off) : 0;
        BOOL sm3 = version == RS8_VS30;
        BOOL sm2 = version == RS8_VS20 || version == RS8_VS2X || sm3;
        if (sm3 && (!f->sm3 || !f->vs2x)) return FALSE;
        if (version == RS8_VS2X && !f->vs2x) return FALSE;
        if (sm2 && !f->vs20) return FALSE;
        unsigned words = sm3 ? RS8_VS30_WORDS : RS8_VS20_WORDS;
        unsigned size = sm2 ? sizeof(VertexFunction20) + 4 * words : sizeof(VertexFunction9);
        VertexFunction9 *fn = EngAllocMem(FL_ZERO_MEMORY, size, 0x39465352);
        if (!fn) return FALSE;
        fn->shader.handle = key;
        BOOL ok = sm2 ? vs_code20((VertexFunction20 *)fn, data + *off, bytes, f->vs2x) :
                         vs_code8(&fn->shader, data + *off, bytes, fn->semantic);
        if (!ok) {
            EngFreeMem(fn);
            return FALSE;
        }
        for (unsigned j = 0; j < (RS8_VS_CONSTANTS + 31) / 32; ++j)
            if (fn->shader.defined[j]) fn->local_constants = TRUE;
        BOOL active = *slot && *slot == f->function;
        if (*slot) EngFreeMem(*slot);
        else ++f->function_count;
        *slot = fn;
        if (active && !set_func9(f, key)) return FALSE;
        *off += bytes;
    }
    return TRUE;
}
