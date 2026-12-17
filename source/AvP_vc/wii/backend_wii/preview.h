#ifndef AVP_WII_PREVIEW_H
#define AVP_WII_PREVIEW_H

#include "../avp_core/campaign_catalog.h"

#include <gccore.h>

#include "../avp_core/asset_source.h"
#include "../avp_core/rif_probe.h"
#include "../avp_core/rif_mesh_set.h"
#include "../avp_core/engine/level_collision.h"
#include "../avp_core/engine/level_interaction.h"
#include "../avp_core/engine/combat.h"
#include "../avp_core/rif_hierarchy.h"
#include "memory_wii.h"

enum { AVP_PREVIEW_CAPACITY = 2048 };

typedef struct {
    RifMeshSet meshes;
    RifHierarchySet hierarchies;
} PreviewModelAssets;

/* Returns true if the interactive preview handled the request to exit. */
bool avp_draw_preview(GXRModeObj *mode, void *framebuffer, const RifMeshSet *meshes,
                      const RifScene *scene, const RifPlayerStart *start, const char *root,
                      AvpLevelSelection selection,
                      AvpCollisionWorld *collision, AvpInteractions *interactions, AvpCombat *combat,
                      const RifDeathVolumes *hazards, const RifHierarchySet *hierarchies,
                      const PreviewModelAssets *weapon, const PreviewModelAssets *alien,
                      const RifAlienSpawns *spawns, AvpMemoryTrace *memory, AvpAssetCatalog *catalog,
                      bool wait_static, AvpPlayerKind kind);

#endif
