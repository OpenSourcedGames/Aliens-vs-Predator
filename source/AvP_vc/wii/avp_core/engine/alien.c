#include "alien.h"

#include "../platform.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "inline.h"
#include "system.h"

enum {
    ALIEN_SPEED = 12000,
    ALIEN_ATTACK_START = 2000,
    ALIEN_ATTACK_RANGE = 3000,
    ALIEN_SIGHT_RANGE = 20000,
    ALIEN_HEALTH = 30 * ONE_FIXED,
    ALIEN_ARMOUR = 5 * ONE_FIXED,
    PULSE_DAMAGE = 2 * ONE_FIXED / 10 + 8 * ONE_FIXED / 10 + 8 * ONE_FIXED - (ALIEN_ARMOUR >> 6),
    CLAW_CUTTING = 10 * ONE_FIXED,
    CLAW_ACID = 2 * ONE_FIXED,
    GRAVITY = 25000,
    CHECK_SIGHT_INTERVAL = ONE_FIXED / 10
};

static void reset_alien(AvpAlien *alien, const RifAlienSpawn *spawn)
{
    *alien = (AvpAlien){ .spawn = spawn, .health = ALIEN_HEALTH, .module_id = -1, .route_next = -1,
                        .yaw = spawn->orientation * (6.2831853f / 4096.0f) };
    memcpy(alien->feet, spawn->position, sizeof alien->feet);
}

AvpAliens *avp_aliens_create(const RifAlienSpawns *spawns, int32_t attack_duration, int32_t strike_time)
{
    if (spawns->count == 0)
        return NULL;
    AvpAliens *aliens = calloc(1, sizeof *aliens + spawns->count * sizeof aliens->items[0]);
    if (aliens == NULL)
        return NULL;
    aliens->attack_duration = attack_duration;
    aliens->strike_time = strike_time;
    for (uint32_t i = 0; i < spawns->count; ++i) {
        const RifAlienSpawn *spawn = &spawns->spawns[i];
        if ((spawn->flags & UINT32_C(0x80000000)) != 0)
            continue;
        bool valid = true;
        for (unsigned axis = 0; axis < 3; ++axis)
            valid &= spawn->position[axis] >= -(1 << 27) && spawn->position[axis] <= (1 << 27);
        if (!valid)
            continue;
        reset_alien(&aliens->items[aliens->count++], spawn);
    }
    if (aliens->count == 0) {
        free(aliens);
        return NULL;
    }
    avp_report("AVP alien: %u ativos, %u registros, impacto %d de %d\n",
               (unsigned)aliens->count, (unsigned)spawns->count, strike_time, attack_duration);
    return aliens;
}

void avp_aliens_reset(AvpAliens *aliens)
{
    if (aliens == NULL)
        return;
    for (uint32_t i = 0; i < aliens->count; ++i)
        reset_alien(&aliens->items[i], aliens->items[i].spawn);
    avp_report("AVP alien: %u restaurados\n", (unsigned)aliens->count);
}

static void change_state(AvpAlien *alien, AvpAlienState state)
{
    if (alien->state != state) {
        alien->state = state;
        alien->animation_time = 0;
        const char *const names[] = {"espera", "persegue", "ataque", "morreu"};
        avp_report("AVP alien: %s %s\n", alien->spawn->name, names[state]);
    }
}

static bool visible(const AvpAlien *alien, const AvpCollisionWorld *world, const AvpPlayerMotion *player)
{
    int32_t from[] = { alien->feet[0], alien->feet[1] - 1500, alien->feet[2] };
    int32_t to[] = { player->feet[0], player->feet[1] + avp_player_eye_height(player->kind, player->crouched),
                     player->feet[2] };
    return avp_collision_visible(world, from, to);
}

static void hit_player(AvpPlayerMotion *player, const AvpAlien *alien)
{
    int32_t health_damage = CLAW_CUTTING / 4;
    if (CLAW_CUTTING > player->armour)
        health_damage += CLAW_CUTTING - player->armour;
    int32_t armour_damage = CLAW_CUTTING / 8 + CLAW_ACID / 2;
    if (armour_damage > player->armour && CLAW_ACID > player->armour * 2)
        health_damage += CLAW_ACID - player->armour * 2;
    player->health = health_damage < player->health ? player->health - health_damage : 0;
    player->armour = armour_damage < player->armour ? player->armour - armour_damage : 0;
    avp_report("AVP alien: %s atingiu %s, saude %d, armadura %d\n",
               alien->spawn->name, avp_player_name(player->kind), player->health >> ONE_FIXED_SHIFT,
               player->armour >> ONE_FIXED_SHIFT);
}

static bool step_alien(AvpAliens *aliens, AvpAlien *alien, AvpCollisionWorld *world,
                       AvpPlayerMotion *player, int32_t dt)
{
    if (alien->state == ALIEN_DEAD)
        return false;
    const float x = (float)player->feet[0] - alien->feet[0];
    const float y = (float)player->feet[1] - alien->feet[1];
    const float z = (float)player->feet[2] - alien->feet[2];
    const float distance_squared = x * x + y * y + z * z;
    AvpAlienState previous = alien->state;
    if (distance_squared >= ALIEN_SIGHT_RANGE * ALIEN_SIGHT_RANGE) {
        alien->sees_player = false;
        alien->sight_timer = 0;
        alien->route_next = -1;
        change_state(alien, ALIEN_WAITING);
        return previous != ALIEN_WAITING;
    }
    int32_t before[3];
    memcpy(before, alien->feet, sizeof before);
    int32_t displacement[3] = {0};
    if (alien->state == ALIEN_ATTACKING) {
        int32_t time = alien->animation_time;
        alien->animation_time += dt;
        if (time < aliens->strike_time && alien->animation_time >= aliens->strike_time &&
            distance_squared < ALIEN_ATTACK_RANGE * ALIEN_ATTACK_RANGE && visible(alien, world, player))
            hit_player(player, alien);
        if (alien->animation_time >= aliens->attack_duration)
            change_state(alien, ALIEN_PURSUING);
    } else {
        alien->sight_timer -= dt;
        if (alien->sight_timer <= 0) {
            alien->sees_player = visible(alien, world, player);
            alien->sight_timer = CHECK_SIGHT_INTERVAL;
        }
        int32_t next = -1;
        float steer_x = x, steer_z = z;
        if (!alien->sees_player || alien->route_next >= 0) {
            int32_t point[3];
            int32_t previous_module = alien->module_id;
            alien->module_id = avp_collision_module_at(world, alien->feet, alien->module_id);
            /* Finish crossing the passage before steering toward a glimpse around a corner. */
            if (!alien->sees_player || alien->module_id == previous_module)
                next = avp_collision_next_alien_module(world, alien->module_id, player->module_id, point);
            if (next >= 0) {
                steer_x = (float)point[0] - alien->feet[0];
                steer_z = (float)point[2] - alien->feet[2];
                if (next != alien->route_next)
                    avp_report("AVP alien: %s rota %d -> %d\n", alien->spawn->name, alien->module_id, next);
            }
        }
        alien->route_next = next;
        if (!alien->sees_player && next < 0) {
            change_state(alien, ALIEN_WAITING);
        } else if (next < 0 && distance_squared <= ALIEN_ATTACK_START * ALIEN_ATTACK_START) {
            change_state(alien, ALIEN_ATTACKING);
        } else {
            change_state(alien, ALIEN_PURSUING);
            float horizontal = sqrtf(steer_x * steer_x + steer_z * steer_z);
            if (horizontal > 0) {
                float distance = fminf((float)MUL_FIXED(ALIEN_SPEED, dt), horizontal);
                displacement[0] = (int32_t)lroundf(distance * steer_x / horizontal);
                displacement[2] = (int32_t)lroundf(distance * steer_z / horizontal);
            }
        }
        if ((alien->sees_player || next >= 0) && (steer_x != 0 || steer_z != 0))
            alien->yaw = atan2f(steer_x, steer_z);
        if (alien->state != ALIEN_ATTACKING)
            alien->animation_time = alien->animation_time <= INT32_MAX - dt ? alien->animation_time + dt : dt;
    }
    int64_t speed = (int64_t)alien->fall_speed + MUL_FIXED(GRAVITY, dt);
    alien->fall_speed = speed > INT32_MAX ? INT32_MAX : (int32_t)speed;
    displacement[1] = MUL_FIXED(alien->fall_speed, dt) + 11;
    if ((avp_collision_move_alien(world, alien->feet, displacement) & AVP_COLLISION_FLOOR) != 0)
        alien->fall_speed = 0;
    return previous != alien->state || alien->state == ALIEN_PURSUING || alien->state == ALIEN_ATTACKING ||
           memcmp(before, alien->feet, sizeof before) != 0;
}

bool avp_aliens_step(AvpAliens *aliens, AvpCollisionWorld *world, AvpPlayerMotion *player, int32_t dt)
{
    if (aliens == NULL || dt <= 0)
        return false;
    bool changed = false;
    for (uint32_t i = 0; i < aliens->count && player->health > 0; ++i)
        changed |= step_alien(aliens, &aliens->items[i], world, player, dt);
    return changed;
}

AvpAlien *avp_aliens_trace(AvpAliens *aliens, const double from[3], const double ray[3], double limit)
{
    AvpAlien *nearest = NULL;
    if (aliens != NULL) {
        for (uint32_t i = 0; i < aliens->count; ++i) {
            AvpAlien *alien = &aliens->items[i];
            if (alien->state == ALIEN_DEAD)
                continue;
            double hit = avp_collision_trace_alien(alien->feet, from, ray, limit);
            if (hit < limit) {
                nearest = alien;
                limit = hit;
            }
        }
    }
    return nearest;
}

bool avp_alien_bullet_hit(AvpAlien *alien)
{
    alien->health -= PULSE_DAMAGE;
    if (alien->health < 0)
        alien->health = 0;
    avp_report("AVP alien: %s levou tiro, saude %d\n", alien->spawn->name, alien->health >> ONE_FIXED_SHIFT);
    if (alien->health != 0)
        return false;
    change_state(alien, ALIEN_DEAD);
    return true;
}
