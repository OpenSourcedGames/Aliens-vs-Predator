#ifndef AVP_WII_LEVEL_INTERACTION_H
#define AVP_WII_LEVEL_INTERACTION_H

#include "player_motion.h"

typedef struct AvpInteractions AvpInteractions;

AvpInteractions *avp_interactions_create(AvpCollisionWorld *world, const RifMeshSet *meshes,
                                          const RifScene *scene, const char *root);
void avp_interactions_free(AvpInteractions *interactions);
void avp_interactions_reset(AvpInteractions *interactions);
const int32_t (*avp_interaction_pose(const AvpInteractions *interactions, int32_t object))[3];
bool avp_interactions_step(AvpInteractions *interactions, const AvpPlayerMotion *player,
                           const float view[3][4], int32_t dt, bool operate);

#endif
