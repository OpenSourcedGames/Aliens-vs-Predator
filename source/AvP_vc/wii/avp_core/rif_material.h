#ifndef AVP_WII_RIF_MATERIAL_H
#define AVP_WII_RIF_MATERIAL_H

#include <stdbool.h>
#include <stdint.h>

enum {
    RIF_MATERIAL_TRIANGLES = 2048,
    RIF_MATERIAL_UV_GROUPS = 2048,
    RIF_MATERIAL_NAMES = 128,
    RIF_MATERIAL_PATH = 160,
    RIF_MATERIAL_RELATIVE = 0x01000000,
    RIF_MATERIAL_SKIP_PC = 0x00000800,
    RIF_MATERIAL_TRANSPARENT = 0x00000002
};

typedef struct {
    float values[4][2];
    uint8_t corners;
} RifUVGroup;

typedef struct {
    int32_t normal_index;
    uint16_t image;
    uint16_t uv;
    uint8_t corner[3];
    bool textured;
} RifTriangleMaterial;

typedef struct {
    uint32_t index;
    uint32_t flags;
    char path[RIF_MATERIAL_PATH];
} RifTextureName;

typedef struct RifMaterials {
    RifTriangleMaterial *triangles;
    RifUVGroup *uvs;
    RifTextureName *global;
    RifTextureName *external;
    RifTextureName *local;
    uint32_t uv_count;
    uint32_t global_count;
    uint32_t external_count;
    uint32_t local_count;
    bool has_external;
} RifMaterials;

typedef struct {
    RifTriangleMaterial triangles[RIF_MATERIAL_TRIANGLES];
    RifUVGroup uvs[RIF_MATERIAL_UV_GROUPS];
    RifTextureName global[RIF_MATERIAL_NAMES];
    RifTextureName external[RIF_MATERIAL_NAMES];
    RifTextureName local[RIF_MATERIAL_NAMES];
} RifMaterialStorage;

RifMaterials avp_rif_material_buffer(RifMaterialStorage *storage);
RifTriangleMaterial avp_rif_triangle_material(uint32_t type, uint32_t flags,
                                             uint32_t colour, unsigned fan_index);
const RifUVGroup *avp_rif_material_uv(const RifMaterials *materials,
                                     const RifTriangleMaterial *triangle);
const RifTextureName *avp_rif_texture_name(const RifMaterials *materials, uint32_t index);

#endif
