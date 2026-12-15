#ifndef AVP_WII_SCENE_TRANSFORM_H
#define AVP_WII_SCENE_TRANSFORM_H

#include "rif_probe.h"

bool avp_quaternion_rotation(const float orientation[4], float matrix[3][3]);
bool avp_object_rotation(const RifObject *object, float matrix[3][3]);

typedef struct {
    float rotation[3][3];
    int32_t position[3];
    int32_t object;
} RifInstance;

uint32_t avp_collect_instances(const RifMesh *mesh, const RifScene *scene,
                               RifInstance *instances, uint32_t capacity);

#endif
