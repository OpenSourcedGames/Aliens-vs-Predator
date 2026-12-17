#ifndef AVP_WII_HIERARCHY_POSE_H
#define AVP_WII_HIERARCHY_POSE_H

#include "rif_hierarchy.h"
#include "rif_mesh_set.h"

typedef struct {
    float rotation[3][3];
    float position[3];
} AvpHierarchyPose;

typedef struct AvpHierarchyPlayer AvpHierarchyPlayer;

AvpHierarchyPlayer *avp_hierarchy_create_player(const RifHierarchySet *set, const RifMeshSet *meshes);
AvpHierarchyPlayer *avp_hierarchy_create_named_player(const RifHierarchySet *set, const RifMeshSet *meshes,
                                                       const char *name, int number, int sub_number);
bool avp_hierarchy_select(AvpHierarchyPlayer *player, int number, int sub_number);
void avp_hierarchy_camera_anchor(const AvpHierarchyPlayer *player, float anchor[3]);
uint32_t avp_hierarchy_first_flag(const AvpHierarchyPlayer *player, uint32_t flags);
uint32_t avp_hierarchy_player_count(const AvpHierarchyPlayer *player);
const RifMesh *avp_hierarchy_player_mesh(const AvpHierarchyPlayer *player, uint32_t section);
const AvpHierarchyPose *avp_hierarchy_player_pose(const AvpHierarchyPlayer *player, uint32_t section);
float avp_hierarchy_player_radius(const AvpHierarchyPlayer *player);
uint32_t avp_hierarchy_player_duration(const AvpHierarchyPlayer *player);
bool avp_hierarchy_player_loops(const AvpHierarchyPlayer *player);
bool avp_hierarchy_player_animated(const AvpHierarchyPlayer *player);
void avp_hierarchy_sample(AvpHierarchyPlayer *player, uint32_t phase);

#endif
