// Bounded, pointer-free input for the Metal indexed pipeline. Keep one
// definition for Clang and Metal. All vectors have sixteen-byte alignment.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
RS8_MESH_TYPES(
    typedef struct {
        MeshVec diffuse, specular, ambient, position, direction;
        MeshVec attenuation, cone;
    } RS8MeshLight;
    typedef struct {
        MeshVec camera[4], projection[4], normal[4], texture[4];
        MeshVec diffuse, specular, ambient, emissive, global;
        MeshVec fog;
        MeshVec point, attenuation, guard, viewport;
        RS8MeshLight lamps[8];
        unsigned stride, fvf, material, wide;
        unsigned lighting, count, local_viewer, normalize_normal;
        unsigned kd, ks, ka, ke;
        unsigned coord, generate, transform, components;
        unsigned specular_on, fog_mode, range_fog, sampled;
    } RS8MeshState;
)
#undef RS8_MESH_TYPES
