#ifndef AVP_WII_COMBAT_H
#define AVP_WII_COMBAT_H

#include "alien.h"

typedef struct AvpCombat AvpCombat;

typedef struct {
    unsigned rounds;
    unsigned magazines;
    int32_t reload_remaining;
    bool firing;
} AvpCombatStatus;

AvpCombat *avp_combat_create(const RifMeshSet *meshes, const RifScene *scene, const RifTopology *topology);
const bool *avp_combat_destroyed(const AvpCombat *combat, int32_t object);
void avp_combat_reset(AvpCombat *combat);
AvpCombatStatus avp_combat_status(const AvpCombat *combat);
/* Returns true when the view needs to redraw a destroyed target. */
bool avp_combat_step(AvpCombat *combat, const AvpCollisionWorld *world, const AvpPlayerMotion *marine,
                     AvpAliens *aliens, const float view[3][4], int32_t dt, bool trigger);

#endif
