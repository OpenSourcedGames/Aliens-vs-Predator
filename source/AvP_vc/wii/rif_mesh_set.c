#include "rif_mesh_set.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    RifMesh mesh;
    RifMaterials materials;
    RifNormals normals;
} OwnedMesh;

void avp_mesh_set_dispose(RifMeshSet *set)
{
    for (uint32_t i = 0; i < set->count; ++i)
        free(set->meshes[i]);
    free(set->global_names);
    *set = (RifMeshSet){ .budget = set->budget };
}

static void *copy_bytes(unsigned char **cursor, const void *source, size_t length)
{
    if (length == 0)
        return NULL;
    void *data = *cursor;
    memcpy(data, source, length);
    *cursor += length;
    return data;
}

bool avp_mesh_set_add(RifMeshSet *set, const RifMesh *mesh)
{
    const RifMaterials *m = mesh->materials;
    const RifNormals *n = mesh->normals;
    size_t positions = mesh->vertices * sizeof mesh->positions[0];
    size_t triangles = mesh->triangle_count * sizeof mesh->triangles[0];
    size_t polygons = mesh->polygon_count * sizeof mesh->polygons[0];
    size_t items = m != NULL ? mesh->triangle_count * sizeof m->triangles[0] : 0;
    size_t uv = m != NULL ? m->uv_count * sizeof m->uvs[0] : 0;
    size_t local = m != NULL ? m->local_count * sizeof m->local[0] : 0;
    size_t external = m != NULL ? m->external_count * sizeof m->external[0] : 0;
    size_t vertex_normals = n != NULL ? n->vertex_count * sizeof n->vertices[0] : 0;
    size_t polygon_normals = n != NULL ? n->polygon_count * sizeof n->polygons[0] : 0;
    size_t pose_bytes[2];
    for (unsigned i = 0; i < 2; ++i)
        pose_bytes[i] = mesh->morph.positions[i] != NULL && mesh->morph.positions[i] != mesh->positions
                      ? positions : 0;
    size_t bytes = sizeof(OwnedMesh) + positions + triangles + polygons + items + uv + local + external +
                   vertex_normals + polygon_normals + pose_bytes[0] + pose_bytes[1];
    size_t reserve = m != NULL ? RIF_MATERIAL_NAMES * sizeof m->global[0] : 0;
    if (set->count == RIF_MESH_SET_LIMIT || bytes + reserve > set->budget - set->bytes) {
        ++set->omitted;
        return true;
    }

    OwnedMesh *entry = malloc(bytes);
    if (entry == NULL)
        return false;
    entry->mesh = *mesh;
    entry->mesh.vertex_capacity = mesh->vertices;
    entry->mesh.triangle_capacity = mesh->triangle_count;
    unsigned char *cursor = (unsigned char *)(entry + 1);
    entry->mesh.positions = copy_bytes(&cursor, mesh->positions, positions);
    for (unsigned i = 0; i < 2; ++i) {
        entry->mesh.morph.positions[i] = mesh->morph.positions[i] == mesh->positions
                                       ? entry->mesh.positions
                                       : copy_bytes(&cursor, mesh->morph.positions[i], pose_bytes[i]);
    }
    entry->mesh.polygons = copy_bytes(&cursor, mesh->polygons, polygons);
    if (m != NULL) {
        entry->materials = *m;
        entry->materials.triangles = copy_bytes(&cursor, m->triangles, items);
        entry->materials.uvs = copy_bytes(&cursor, m->uvs, uv);
        entry->materials.local = copy_bytes(&cursor, m->local, local);
        entry->materials.external = copy_bytes(&cursor, m->external, external);
        entry->materials.global = NULL;
        entry->materials.global_count = 0;
        entry->mesh.materials = &entry->materials;
    }
    if (n != NULL) {
        entry->normals = *n;
        entry->normals.vertices = copy_bytes(&cursor, n->vertices, vertex_normals);
        entry->normals.polygons = copy_bytes(&cursor, n->polygons, polygon_normals);
        entry->mesh.normals = &entry->normals;
    }
    /* The 16-bit index array may have a length that is not a multiple of four. */
    entry->mesh.triangles = copy_bytes(&cursor, mesh->triangles, triangles);
    set->meshes[set->count++] = &entry->mesh;
    set->bytes += bytes;
    return true;
}

bool avp_mesh_set_finish(RifMeshSet *set, const RifMaterials *materials, const RifTopology *topology)
{
    uint32_t count = materials != NULL && set->count != 0 ? materials->global_count : 0;
    if (count != 0) {
        size_t bytes = count * sizeof set->global_names[0];
        if (bytes > set->budget - set->bytes)
            return false;
        set->global_names = malloc(bytes);
        if (set->global_names == NULL)
            return false;
        memcpy(set->global_names, materials->global, bytes);
        set->bytes += bytes;
    }
    for (uint32_t i = 0; i < set->count; ++i) {
        RifMesh *mesh = set->meshes[i];
        mesh->ambiguous_id = mesh->shape_id >= 0 &&
                             avp_topology_find_shape(topology, mesh->shape_id) == NULL;
        if (mesh->materials != NULL) {
            mesh->materials->global = set->global_names;
            mesh->materials->global_count = count;
        }
    }
    return true;
}
