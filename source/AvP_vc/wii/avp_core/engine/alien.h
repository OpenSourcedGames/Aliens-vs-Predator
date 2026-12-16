#ifndef AVP_WII_ALIEN_H
#define AVP_WII_ALIEN_H

#include "player_motion.h"

typedef enum { ALIEN_WAITING, ALIEN_PURSUING, ALIEN_ATTACKING, ALIEN_DEAD } AvpAlienState;

typedef struct {
    const RifAlienSpawn *spawn;
    int32_t feet[3];
    int32_t health;
    int32_t fall_speed;
    int32_t animation_time;
    int32_t sight_timer;
    int32_t module_id;
    int32_t route_next;
    float yaw;
    bool sees_player;
    AvpAlienState state;
} AvpAlien;

typedef struct {
    uint32_t count;
    int32_t attack_duration;
    int32_t strike_time;
    AvpAlien items[];
} AvpAliens;

AvpAliens *avp_aliens_create(const RifAlienSpawns *spawns, int32_t attack_duration, int32_t strike_time);
void avp_aliens_reset(AvpAliens *aliens);
bool avp_aliens_step(AvpAliens *aliens, AvpCollisionWorld *world, AvpPlayerMotion *player, int32_t dt);
AvpAlien *avp_aliens_trace(AvpAliens *aliens, const double from[3], const double ray[3], double limit);
bool avp_alien_bullet_hit(AvpAlien *alien);

#endif
