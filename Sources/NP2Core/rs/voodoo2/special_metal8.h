// Specialize repeated Shader Model 1.1 programs with Metal constants.
// The encoder owns all keys and the library. One optional worker reads
// an immutable key and publishes its pipeline through a dispatch group.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
typedef MeshVec RS8Vec;
typedef struct RS8VS RS8VS;
#include "vertex_layout8.h"

enum { RS8_SHORT_VS = 64, RS8_SPECIAL_SLOTS = 24, RS8_SPECIAL_ALPHA = RS8_OBJECT_KINDS };
typedef struct {
    unsigned kind, field[RS8_VS_INPUTS];
    RS8VSInstruction op[RS8_SHORT_VS];
} RS8SpecialKey;
static RS8SpecialKey rs8_keys[RS8_SPECIAL_SLOTS];
static unsigned rs8_uses[RS8_SPECIAL_SLOTS], rs8_replace, rs8_pending_slot;
// Only RS8_SPECIAL_ALPHA is a compute pipeline. The kind is part of
// the key so a shader can be shared across passes without aliasing them.
static id rs8_special[RS8_SPECIAL_SLOTS];
static id<MTLLibrary> rs8_library;
static dispatch_group_t rs8_compiler;
#ifdef RS8_VERIFY
static unsigned rs8_special_hits;
unsigned rs8_metal_special_hits(void) { return rs8_special_hits; }
#endif

static void rs8_special_open(id<MTLLibrary> lib)
{
    rs8_library = lib;
#if !__has_feature(objc_arc)
    [rs8_library retain];
#endif
    rs8_compiler = dispatch_group_create();
    rs8_pending_slot = RS8_SPECIAL_SLOTS;
}

static void rs8_special_close(void)
{
    if (!rs8_compiler) return;
    dispatch_group_wait(rs8_compiler, DISPATCH_TIME_FOREVER);
#if !__has_feature(objc_arc)
    dispatch_release(rs8_compiler);
#endif
    rs8_compiler = NULL;
    DROP(rs8_library);
    for (unsigned i = 0; i < RS8_SPECIAL_SLOTS; ++i) DROP(rs8_special[i]);
    memset(rs8_uses, 0, sizeof rs8_uses);
    rs8_replace = 0;
#ifdef RS8_VERIFY
    rs8_special_hits = 0;
#endif
}

static void rs8_special_build(unsigned i)
{
    const RS8SpecialKey *key = rs8_keys + i;
    MTLFunctionConstantValues *v = [[MTLFunctionConstantValues alloc] init];
    [v setConstantValues:key->field type:MTLDataTypeUInt withRange:NSMakeRange(16, RS8_VS_INPUTS)];
    [v setConstantValues:key->op type:MTLDataTypeUInt4 withRange:NSMakeRange(64, RS8_SHORT_VS)];
    if (key->kind == RS8_SPECIAL_ALPHA) {
        id<MTLFunction> f = [rs8_library newFunctionWithName:@"rs8PrepareFast" constantValues:v error:NULL];
        if (f) rs8_special[i] = [rs8_library.device newComputePipelineStateWithFunction:f error:NULL];
        DROP(f);
    } else rs8_special[i] = rs8_object_compile(rs8_library, @"rs8FastVertex", @"rs8VSFragment", key->kind, v);
    DROP(v);
}

static id rs8_special_pipeline(unsigned offset, unsigned kind)
{
    if (!rs8_compiler || offset > RS8_MESH_BYTES - sizeof(RS8VS) || (offset & 15)) return nil;
    const RS8VS *vs = (const RS8VS *)((const uint8_t *)rs8_mesh_data.contents + offset);
    if (!vs->count || vs->count > RS8_SHORT_VS || vs->inputs > RS8_VS_INPUTS) return nil;
    // Do not use a guest address or a digest for identity. Unused operands
    // were cleared by rs8_mesh_batch before the decoder wrote this snapshot.
    RS8SpecialKey key = {.kind = kind};
    for (unsigned j = 0; j < vs->inputs; ++j)
        key.field[j] = vs->input[j].offset | vs->input[j].type << 8 | vs->input[j].target << 16;
    memcpy(key.op, vs->instruction, vs->count * sizeof *key.op);
    if (rs8_pending_slot != RS8_SPECIAL_SLOTS && !dispatch_group_wait(rs8_compiler, DISPATCH_TIME_NOW))
        rs8_pending_slot = RS8_SPECIAL_SLOTS;
    for (unsigned i = 0; i < RS8_SPECIAL_SLOTS; ++i) {
        if (!rs8_uses[i] || memcmp(&key, rs8_keys + i, sizeof key)) continue;
        if (rs8_pending_slot == i) return nil;
        if (rs8_uses[i] == 1 && rs8_pending_slot == RS8_SPECIAL_SLOTS) {
            // Compile at most once per slot, even for a failed pipeline.
            rs8_uses[i] = 2;
            rs8_pending_slot = i;
            dispatch_group_async(rs8_compiler, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
                @autoreleasepool { rs8_special_build(i); }
            });
#ifdef RS8_VERIFY
            dispatch_group_wait(rs8_compiler, DISPATCH_TIME_FOREVER);
            rs8_pending_slot = RS8_SPECIAL_SLOTS;
#else
            return nil;
#endif
        }
#ifdef RS8_VERIFY
        if (rs8_special[i]) ++rs8_special_hits;
#endif
        return rs8_special[i];
    }
    // One-off shaders can replace one another without triggering compilation.
    // The bounded set of compiled pipelines survives until the device closes.
    for (unsigned j = 0; j < RS8_SPECIAL_SLOTS; ++j) {
        unsigned i = (rs8_replace + j) % RS8_SPECIAL_SLOTS;
        if (rs8_uses[i] > 1) continue;
        rs8_keys[i] = key;
        rs8_uses[i] = 1;
        rs8_replace = i + 1;
        break;
    }
    return nil;
}
