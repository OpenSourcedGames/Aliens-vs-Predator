#include "rif_material.h"

#include <math.h>
#include <stddef.h>

RifMaterials avp_rif_material_buffer(RifMaterialStorage *storage)
{
    return (RifMaterials){
        .triangles = storage->triangles, .uvs = storage->uvs, .global = storage->global,
        .external = storage->external, .local = storage->local
    };
}

RifTriangleMaterial avp_rif_triangle_material(uint32_t type, uint32_t flags,
                                             uint32_t colour, unsigned fan_index)
{
    /* Serialized ShapeItems values from 3dc/include/shape.h. */
    bool textured = (type >= 5 && type <= 7) || (type >= 21 && type <= 25);
    return (RifTriangleMaterial){
        .image = (uint16_t)(colour & 0x7fff),
        .uv = (uint16_t)(colour >> 16),
        .corner = { 0, (uint8_t)(fan_index - 1), (uint8_t)fan_index },
        .textured = textured && (colour & 0x8000) == 0 &&
                    (flags & (UINT32_C(0x40000000) | UINT32_C(0x10))) == 0
    };
}

const RifUVGroup *avp_rif_material_uv(const RifMaterials *materials,
                                     const RifTriangleMaterial *triangle)
{
    if (!triangle->textured || triangle->uv >= materials->uv_count)
        return NULL;
    const RifUVGroup *group = &materials->uvs[triangle->uv];
    for (unsigned i = 0; i < 3; ++i) {
        unsigned c = triangle->corner[i];
        if (c >= group->corners || !isfinite(group->values[c][0]) || !isfinite(group->values[c][1]))
            return NULL;
    }
    return group;
}

static const RifTextureName *find_name(const RifTextureName *names, uint32_t count, uint32_t index)
{
    /* The PC overwrites earlier entries when it uses the index conversion table. */
    while (count != 0) {
        const RifTextureName *name = &names[--count];
        if (name->index == index && (name->flags & RIF_MATERIAL_SKIP_PC) == 0)
            return name->path[0] != '\0' ? name : NULL;
    }
    return NULL;
}

const RifTextureName *avp_rif_texture_name(const RifMaterials *materials, uint32_t index)
{
    if (materials->has_external)
        return find_name(materials->external, materials->external_count, index);
    if (materials->global_count != 0)
        return find_name(materials->global, materials->global_count, index);
    return find_name(materials->local, materials->local_count, index);
}
