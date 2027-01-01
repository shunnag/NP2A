// Bounded, pointer-free input for the Metal indexed pipeline. Keep one
// definition for Clang and Metal. All vectors have sixteen-byte alignment.
// Copyright (c) 2026 shunnag. MIT licence (see LICENSE).
RS8_MESH_TYPES(
    enum { RS8_FOLD_SHIFT = 1, RS8_FOLD_SCALE = 2 };
    typedef struct {
        MeshVec diffuse, specular, ambient, position, direction;
        MeshVec attenuation, cone;
    } RS8MeshLight;
    typedef struct {
        MeshVec texture[4];
        unsigned coord, generate, transform, components;
    } RS8MeshCoord;
    typedef struct {
        float scale, inverse;
        int step;
        float tolerance;
    } RS8MeshGrid;
    typedef struct {
        MeshVec camera[4], projection[4], normal[4];
        RS8MeshCoord slot[3];
        MeshVec diffuse, specular, ambient, emissive, global;
        MeshVec fog;
        union { MeshVec point; RS8MeshGrid grid; } raster;
        MeshVec attenuation, guard, viewport;
        RS8MeshLight lamps[8];
        unsigned stride, fvf, material, wide;
        unsigned lighting, count, local_viewer, normalize_normal;
        unsigned kd, ks, ka, ke;
        unsigned specular_on, fog_mode;
        unsigned short range_fog;
        unsigned char legacy_profile, folded;
        unsigned sampled;
    } RS8MeshState;
)
#undef RS8_MESH_TYPES
