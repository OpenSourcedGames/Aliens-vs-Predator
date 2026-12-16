#ifndef AVP_WII_RIF_MESH_SET_H
#define AVP_WII_RIF_MESH_SET_H

#include "rif_material.h"
#include "rif_probe.h"
#include "rif_topology.h"

enum { RIF_MESH_SET_LIMIT = 128 };

struct RifMeshSet {
    RifMesh *meshes[RIF_MESH_SET_LIMIT];
    RifTextureName *global_names;
    uint32_t count;
    uint32_t omitted;
    size_t budget;
    size_t bytes;
};

/* A set owns its resident meshes. Set the payload budget before the first probe. */
void avp_mesh_set_dispose(RifMeshSet *set);
bool avp_mesh_set_add(RifMeshSet *set, const RifMesh *mesh);
bool avp_mesh_set_finish(RifMeshSet *set, const RifMaterials *materials, const RifTopology *topology);

#endif
