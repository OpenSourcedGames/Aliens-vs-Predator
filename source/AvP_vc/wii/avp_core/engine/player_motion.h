#ifndef AVP_WII_PLAYER_MOTION_H
#define AVP_WII_PLAYER_MOTION_H

#include "level_collision.h"

typedef struct {
    int32_t feet[3];
    int32_t vertical_speed;
    int32_t module_id;
    int32_t health;
    int32_t armour;
    int32_t forward_speed;
    int32_t strafe_speed;
    AvpPlayerKind kind;
    bool grounded;
    bool can_jump;
    bool crouched;
} AvpPlayerMotion;

const char *avp_player_name(AvpPlayerKind kind);
int avp_player_move_speed(AvpPlayerKind kind);
void avp_player_spawn(AvpPlayerMotion *player, const AvpCollisionWorld *world, const int32_t start[3],
                      AvpPlayerKind kind);
void avp_player_update_stance(AvpPlayerMotion *player, AvpCollisionWorld *world, bool crouch_held);
void avp_player_update_input(AvpPlayerMotion *player, float *forward, float *strafe, int32_t frame_time);
/* Returns the first volume affecting the player, or -1. */
int avp_player_apply_hazards(AvpPlayerMotion *player, const RifDeathVolumes *hazards,
                             unsigned contacts, int32_t frame_time);
unsigned avp_player_step(AvpPlayerMotion *player, AvpCollisionWorld *world, int32_t x, int32_t z,
                          int32_t frame_time, bool jump);

#endif
