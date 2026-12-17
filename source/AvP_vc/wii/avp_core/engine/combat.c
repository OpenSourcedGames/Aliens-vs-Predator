#include "combat.h"

#include <stdlib.h>
#include "../platform.h"

#include "../scene_transform.h"
#include "system.h"
#include "inline.h"

enum {
    STATIC_OBJECT = 0,
    EXPLOSION_FLAGS = 0x30,
    MAGAZINE_ROUNDS = 99,
    MINIMUM_BURST = 4,
    FIRE_RATE = 1000 * ONE_FIXED / 60,
    WEAPON_RANGE = 1000000,
    OBJECT_HEALTH = 10 * ONE_FIXED,
    OBJECT_ARMOUR = 2 * ONE_FIXED,
    IMPACT = 2 * ONE_FIXED,
    PENETRATIVE = 8 * ONE_FIXED,
    PULSE_DAMAGE = IMPACT / 10 + IMPACT - OBJECT_ARMOUR +
                   PENETRATIVE / 10 + PENETRATIVE - (OBJECT_ARMOUR >> 6)
};

typedef struct {
    const RifObject *object;
    const RifMesh *mesh;
    float rotation[3][3];
    int32_t health;
    bool damageable;
    bool destroyed;
} CombatTarget;

struct AvpCombat {
    int32_t rounds;
    int32_t reload;
    unsigned magazines;
    unsigned burst_rounds;
    unsigned burst_wall;
    bool firing;
    uint32_t count;
    CombatTarget targets[];
};

static bool is_static_object(const RifObject *object)
{
    return object->strategy.type == RIF_STRATEGY_SIMPLE_OBJECT && object->strategy.data.simple.kind == STATIC_OBJECT;
}

AvpCombat *avp_combat_create(const RifMeshSet *meshes, const RifScene *scene, const RifTopology *topology)
{
    uint32_t count = 0;
    for (uint32_t i = 0; i < scene->count; ++i)
        count += is_static_object(&scene->objects[i]);
    AvpCombat *combat = calloc(1, sizeof *combat + count * sizeof combat->targets[0]);
    if (combat == NULL)
        return NULL;
    combat->rounds = MAGAZINE_ROUNDS * ONE_FIXED;
    combat->magazines = 4;
    for (uint32_t i = 0; i < scene->count; ++i) {
        const RifObject *object = &scene->objects[i];
        const RifMapObject *map;
        if (!is_static_object(object) ||
            avp_topology_lookup(topology, object->index, &map) != RIF_REFERENCE_RESOLVED || map->has_module)
            continue;
        CombatTarget target = { .object = object };
        if (!avp_object_rotation(object, target.rotation))
            continue;
        const RifStrategy *strategy = &object->strategy;
        unsigned integrity = strategy->data.simple.integrity;
        target.health = (int32_t)integrity * OBJECT_HEALTH;
        target.damageable = integrity <= 20 && (strategy->data.simple.flags & EXPLOSION_FLAGS) == 0 &&
                            strategy->data.simple.target.low == 0 && strategy->data.simple.target.high == 0;
        for (uint32_t j = 0; j < meshes->count; ++j) {
            const RifMesh *mesh = meshes->meshes[j];
            if (mesh->shape_id == object->shape_id && !mesh->ambiguous_id && mesh->polygon_count != 0) {
                target.mesh = mesh;
                combat->targets[combat->count++] = target;
                break;
            }
        }
    }
    if (combat->count != 0)
        avp_report("AVP combate: %u objetos estaticos, %u cartuchos, %u carregadores\n",
                   (unsigned)combat->count, MAGAZINE_ROUNDS, combat->magazines);
    return combat;
}

void avp_combat_reset(AvpCombat *combat)
{
    if (combat == NULL)
        return;
    combat->rounds = MAGAZINE_ROUNDS * ONE_FIXED;
    combat->reload = 0;
    combat->magazines = 4;
    combat->burst_rounds = 0;
    combat->burst_wall = 0;
    combat->firing = false;
    for (uint32_t i = 0; i < combat->count; ++i) {
        CombatTarget *target = &combat->targets[i];
        target->health = target->object->strategy.data.simple.integrity * OBJECT_HEALTH;
        target->destroyed = false;
    }
    avp_report("AVP combate: restaurado, %u cartuchos, %u carregadores\n", MAGAZINE_ROUNDS, combat->magazines);
}

const bool *avp_combat_destroyed(const AvpCombat *combat, int32_t object)
{
    if (combat != NULL) {
        for (uint32_t i = 0; i < combat->count; ++i) {
            if (combat->targets[i].object->index == object)
                return &combat->targets[i].destroyed;
        }
    }
    return NULL;
}

static CombatTarget *trace_targets(AvpCombat *combat, const double from[3], const double ray[3], double *limit)
{
    CombatTarget *nearest = NULL;
    for (uint32_t i = 0; i < combat->count; ++i) {
        CombatTarget *target = &combat->targets[i];
        if (target->destroyed)
            continue;
        double origin[3] = {0}, direction[3] = {0};
        for (unsigned axis = 0; axis < 3; ++axis) {
            double offset = from[axis] - target->object->position[axis];
            for (unsigned j = 0; j < 3; ++j) {
                origin[j] += target->rotation[axis][j] * offset;
                direction[j] += target->rotation[axis][j] * ray[axis];
            }
        }
        double fraction = avp_collision_trace_mesh(target->mesh, NULL, origin, direction, *limit);
        if (fraction < *limit) {
            nearest = target;
            *limit = fraction;
        }
    }
    return nearest;
}

static bool fire_rounds(AvpCombat *combat, const AvpCollisionWorld *world, const AvpPlayerMotion *marine,
                        AvpAliens *aliens, const float view[3][4], unsigned shots)
{
    const double origin[3] = { marine->feet[0], marine->feet[1] + avp_player_eye_height(marine->kind, marine->crouched),
                               marine->feet[2] };
    const double ray[3] = { -view[2][0] * WEAPON_RANGE, -view[2][1] * WEAPON_RANGE, -view[2][2] * WEAPON_RANGE };
    double wall = avp_collision_trace_world(world, origin, ray, 1.0);
    bool changed = false;
    for (unsigned i = 0; i < shots; ++i) {
        double limit = wall;
        CombatTarget *target = trace_targets(combat, origin, ray, &limit);
        AvpAlien *alien = avp_aliens_trace(aliens, origin, ray, limit);
        if (alien != NULL) {
            changed |= avp_alien_bullet_hit(alien);
            continue;
        }
        if (target == NULL) {
            if (wall < 1.0)
                combat->burst_wall += shots - i;
            break;
        }
        if (!target->damageable)
            break;
        target->health -= PULSE_DAMAGE;
        avp_report("AVP combate: impacto em %s, integridade %d\n", target->object->name,
                   target->health > 0 ? (target->health + ONE_FIXED - 1) / ONE_FIXED : 0);
        if (target->health <= 0) {
            target->destroyed = true;
            changed = true;
            avp_report("AVP combate: %s destruido\n", target->object->name);
        }
    }
    return changed;
}

static unsigned whole_rounds(int32_t rounds)
{
    return (rounds + ONE_FIXED - 1) >> ONE_FIXED_SHIFT;
}

AvpCombatStatus avp_combat_status(const AvpCombat *combat)
{
    return combat != NULL ? (AvpCombatStatus){ .rounds = whole_rounds(combat->rounds),
                                               .magazines = combat->magazines,
                                               .reload_remaining = combat->reload,
                                               .firing = combat->firing } : (AvpCombatStatus){0};
}

bool avp_combat_step(AvpCombat *combat, const AvpCollisionWorld *world, const AvpPlayerMotion *marine,
                     AvpAliens *aliens, const float view[3][4], int32_t dt, bool trigger)
{
    if (combat == NULL || dt <= 0)
        return false;
    if (combat->reload > 0) {
        combat->reload -= dt;
        if (combat->reload <= 0) {
            combat->rounds = MAGAZINE_ROUNDS * ONE_FIXED;
            --combat->magazines;
            avp_report("AVP combate: recarga completa, %u cartuchos, %u carregadores\n",
                       MAGAZINE_ROUNDS, combat->magazines);
        }
        return false;
    }
    if (combat->rounds > 0 && (trigger || (combat->firing && combat->burst_rounds < MINIMUM_BURST))) {
        combat->firing = true;
        unsigned before = whole_rounds(combat->rounds);
        int32_t spent = MUL_FIXED(FIRE_RATE, dt);
        combat->rounds -= spent < combat->rounds ? spent : combat->rounds;
        unsigned shots = before - whole_rounds(combat->rounds);
        combat->burst_rounds += shots;
        return shots != 0 && fire_rounds(combat, world, marine, aliens, view, shots);
    }
    if (combat->firing) {
        avp_report("AVP combate: rajada %u, %u bloqueados, %u cartuchos\n",
                   combat->burst_rounds, combat->burst_wall, whole_rounds(combat->rounds));
        combat->firing = false;
        combat->burst_rounds = 0;
        combat->burst_wall = 0;
    }
    if (combat->rounds == 0 && combat->magazines != 0) {
        combat->reload = ONE_FIXED;
        avp_report("AVP combate: recarregando\n");
    }
    return false;
}
