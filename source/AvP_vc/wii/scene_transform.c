#include "scene_transform.h"

#include <math.h>
#include <string.h>

bool avp_quaternion_rotation(const float orientation[4], float matrix[3][3])
{
    float peak = 0;
    for (unsigned i = 0; i < 4; ++i) {
        float value = orientation[i];
        if (!isfinite(value))
            return false;
        peak = fmaxf(peak, fabsf(value));
    }
    if (peak == 0)
        return false;

    /* Follow the conjugation used by the PC map block loading path. */
    float x = -orientation[0] / peak;
    float y = -orientation[1] / peak;
    float z = -orientation[2] / peak;
    float w = orientation[3] / peak;
    float s = 2.0f / (x * x + y * y + z * z + w * w);

    matrix[0][0] = 1 - s * (y * y + z * z);
    matrix[0][1] = s * (x * y - z * w);
    matrix[0][2] = s * (x * z + y * w);
    matrix[1][0] = s * (x * y + z * w);
    matrix[1][1] = 1 - s * (x * x + z * z);
    matrix[1][2] = s * (y * z - x * w);
    matrix[2][0] = s * (x * z - y * w);
    matrix[2][1] = s * (y * z + x * w);
    matrix[2][2] = 1 - s * (x * x + y * y);
    return true;
}

bool avp_object_rotation(const RifObject *object, float matrix[3][3])
{
    return avp_quaternion_rotation(object->orientation, matrix);
}

uint32_t avp_collect_instances(const RifMesh *mesh, const RifScene *scene,
                               RifInstance *instances, uint32_t capacity)
{
    if (mesh->shape_id < 0 || mesh->ambiguous_id)
        return 0;

    uint32_t count = 0;
    for (uint32_t i = 0; i < scene->count && count < capacity; ++i) {
        const RifObject *object = &scene->objects[i];
        if (object->shape_id != mesh->shape_id ||
            !avp_object_rotation(object, instances[count].rotation))
            continue;
        memcpy(instances[count].position, object->position, sizeof object->position);
        instances[count].object = object->index;
        ++count;
    }
    return count;
}
