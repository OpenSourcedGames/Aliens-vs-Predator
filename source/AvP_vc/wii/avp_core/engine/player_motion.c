#include "player_motion.h"
#include <math.h>
#include "inline.h"
#include "system.h"

enum {
    GRAVITY_STRENGTH = 25000,
    GRAVITY_DISPLACEMENT = 11,
    JUMP_VELOCITY = 9000,
    MARINE_MOVE_SPEED = 15000,
    PREDATOR_MOVE_SPEED = 16000,
    FORWARD_DECAY = 12000,
    STRAFE_DECAY = 10000
};

const char *avp_player_name(AvpPlayerKind kind)
{
    return kind == AVP_PLAYER_PREDATOR ? "Predator" : "Marine";
}

int avp_player_move_speed(AvpPlayerKind kind)
{
    return kind == AVP_PLAYER_PREDATOR ? PREDATOR_MOVE_SPEED : MARINE_MOVE_SPEED;
}

void avp_player_spawn(AvpPlayerMotion *player, const AvpCollisionWorld *world, const int32_t start[3],
                      AvpPlayerKind kind)
{
    *player = (AvpPlayerMotion){
        .feet = { start[0], start[1], start[2] },
        .module_id = avp_collision_module_at(world, start, -1),
        .health = (kind == AVP_PLAYER_PREDATOR ? 450 : 100) * ONE_FIXED,
        .armour = (kind == AVP_PLAYER_PREDATOR ? 0 : 20) * ONE_FIXED,
        .kind = kind
    };
}

void avp_player_update_stance(AvpPlayerMotion *player, AvpCollisionWorld *world, bool crouch_held)
{
    if (crouch_held)
        player->crouched = true;
    else if (player->crouched && avp_collision_can_stand(world, player->feet, player->kind))
        player->crouched = false;
}

static int32_t approach_speed(int32_t speed, int32_t target, int decay, int32_t dt)
{
    if (target == 0) {
        int32_t step = MUL_FIXED(4 * decay, dt);
        if (speed >= 0)
            return speed > step ? speed - step : 0;
        return speed < -step ? speed + step : 0;
    }
    if ((speed < 0) != (target < 0))
        speed = 0;
    speed += MUL_FIXED(4 * target, dt);
    if (target > 0)
        return speed < target ? speed : target;
    return speed > target ? speed : target;
}

void avp_player_update_input(AvpPlayerMotion *player, float *forward, float *strafe, int32_t frame_time)
{
    if (player->kind != AVP_PLAYER_PREDATOR || frame_time <= 0)
        return;
    if (frame_time > ONE_FIXED / 4)
        frame_time = ONE_FIXED / 4;
    int32_t forward_target = (int32_t)lroundf(*forward * PREDATOR_MOVE_SPEED);
    int32_t strafe_target = (int32_t)lroundf(*strafe * PREDATOR_MOVE_SPEED);
    if (player->crouched || forward_target < 0)
        forward_target /= 2;
    if (player->crouched)
        strafe_target /= 2;
    player->forward_speed = approach_speed(player->forward_speed, forward_target, FORWARD_DECAY, frame_time);
    player->strafe_speed = approach_speed(player->strafe_speed, strafe_target, STRAFE_DECAY, frame_time);
    *forward = player->forward_speed / (float)PREDATOR_MOVE_SPEED;
    *strafe = player->strafe_speed / (float)PREDATOR_MOVE_SPEED;
}

int avp_player_apply_hazards(AvpPlayerMotion *player, const RifDeathVolumes *hazards,
                             unsigned contacts, int32_t frame_time)
{
    if (frame_time <= 0)
        return -1;
    int active = -1;
    int64_t top = (int64_t)player->feet[1] + avp_player_eye_height(player->kind, player->crouched);
    bool touching = (contacts & (AVP_COLLISION_FLOOR | AVP_COLLISION_WALL | AVP_COLLISION_CEILING)) != 0;
    for (uint32_t i = 0; i < hazards->count && player->health != 0; ++i) {
        const RifDeathVolume *volume = &hazards->volumes[i];
        if ((volume->flags & RIF_DEATH_VOLUME_STARTS_ON) == 0 ||
            (!touching && (volume->flags & RIF_DEATH_VOLUME_NO_CONTACT) == 0) ||
            player->feet[0] < volume->minimum[0] || player->feet[0] > volume->maximum[0] ||
            player->feet[2] < volume->minimum[2] || player->feet[2] > volume->maximum[2] ||
            top > volume->maximum[1] || player->feet[1] < volume->minimum[1])
            continue;
        if (active < 0)
            active = (int)i;
        if (volume->damage_per_second == 0) {
            player->health = 0;
            break;
        }
        /* Penetrative damage from DamageDamageBlock, using this frame's 16.16 duration. */
        int64_t damage = (int64_t)volume->damage_per_second * frame_time;
        int64_t unblocked = damage - (((int64_t)(player->armour >> 6) * frame_time + ONE_FIXED - 1)
                                      >> ONE_FIXED_SHIFT);
        int64_t health_damage = damage / 10 + (unblocked > 0 ? unblocked : 0);
        int64_t armour_damage = damage >> 4;
        player->health = health_damage < player->health ? player->health - (int32_t)health_damage : 0;
        player->armour = armour_damage < player->armour ? player->armour - (int32_t)armour_damage : 0;
    }
    return active;
}

unsigned avp_player_step(AvpPlayerMotion *player, AvpCollisionWorld *world, int32_t x, int32_t z,
                          int32_t frame_time, bool jump)
{
    if (frame_time <= 0)
        return AVP_COLLISION_NONE;
    if (frame_time > ONE_FIXED / 4)
        frame_time = ONE_FIXED / 4;
    if (jump && player->can_jump)
        player->vertical_speed = -JUMP_VELOCITY;

    int64_t speed = (int64_t)player->vertical_speed + MUL_FIXED(GRAVITY_STRENGTH, frame_time);
    player->vertical_speed = speed > INT32_MAX ? INT32_MAX : (int32_t)speed;
    int32_t y = MUL_FIXED(player->vertical_speed, frame_time);
    if (y > 0)
        y += GRAVITY_DISPLACEMENT;
    const int32_t displacement[] = { x, y, z };
    unsigned contacts = avp_collision_move_player(world, player->feet, displacement, player->kind, player->crouched);
    player->grounded = (contacts & AVP_COLLISION_FLOOR) != 0;
    player->can_jump = (contacts & AVP_COLLISION_FLAT_FLOOR) != 0;
    if ((player->grounded && player->vertical_speed > 0) ||
        ((contacts & AVP_COLLISION_CEILING) != 0 && player->vertical_speed < 0))
        player->vertical_speed = 0;
    player->module_id = avp_collision_module_at(world, player->feet, player->module_id);
    return contacts;
}
