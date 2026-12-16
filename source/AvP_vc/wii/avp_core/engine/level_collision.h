#ifndef AVP_WII_LEVEL_COLLISION_H
#define AVP_WII_LEVEL_COLLISION_H

#include "../rif_mesh_set.h"

typedef struct AvpCollisionWorld AvpCollisionWorld;

typedef enum { AVP_PLAYER_MARINE, AVP_PLAYER_PREDATOR } AvpPlayerKind;

typedef enum {
    AVP_COLLISION_NONE = 0,
    AVP_COLLISION_FLOOR = 1,
    AVP_COLLISION_WALL = 2,
    AVP_COLLISION_CEILING = 4,
    AVP_COLLISION_LIMIT = 8,
    AVP_COLLISION_FLAT_FLOOR = 16
} AvpCollisionContact;

AvpCollisionWorld *avp_collision_world_create(const RifMeshSet *meshes, const RifTopology *topology);
void avp_collision_world_free(AvpCollisionWorld *world);
void avp_collision_world_counts(const AvpCollisionWorld *world, uint32_t *modules, uint32_t *polygons);
int32_t avp_collision_module_at(const AvpCollisionWorld *world, const int32_t position[3],
                                 int32_t previous_id);
/* Returns the next horizontal passage and its world position, or -1 when unreachable. */
int32_t avp_collision_next_alien_module(AvpCollisionWorld *world, int32_t from_id,
                                       int32_t target_id, int32_t point[3]);
bool avp_collision_pose(AvpCollisionWorld *world, int32_t module_id, const int32_t (*positions)[3]);
bool avp_collision_door_occupied(const AvpCollisionWorld *world, int32_t module_id,
                                 const int32_t feet[3], AvpPlayerKind kind, bool crouched);
bool avp_collision_visible(const AvpCollisionWorld *world, const int32_t from[3], const int32_t target[3]);
/* The direction spans the finite segment. Returns limit when there is no nearer hit. */
double avp_collision_trace_world(const AvpCollisionWorld *world, const double from[3],
                                 const double direction[3], double limit);
double avp_collision_trace_mesh(const RifMesh *mesh, const int32_t (*pose)[3], const double from[3],
                                const double direction[3], double limit);
int32_t avp_player_eye_height(AvpPlayerKind kind, bool crouched);
bool avp_collision_can_stand(AvpCollisionWorld *world, const int32_t feet[3], AvpPlayerKind kind);
unsigned avp_collision_move_player(AvpCollisionWorld *world, int32_t position[3],
                                    const int32_t displacement[3], AvpPlayerKind kind, bool crouched);
unsigned avp_collision_move_alien(AvpCollisionWorld *world, int32_t position[3], const int32_t displacement[3]);
double avp_collision_trace_alien(const int32_t position[3], const double from[3],
                                 const double direction[3], double limit);

#endif
