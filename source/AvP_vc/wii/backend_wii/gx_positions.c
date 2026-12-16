#include "gx_positions.h"

void avp_gx_write_positions(float (*dest)[3], const int32_t (*source)[3], uint32_t vertices,
                             const double center[3], double scale)
{
    for (uint32_t i = 0; i < vertices; ++i) {
        for (unsigned axis = 0; axis < 3; ++axis)
            dest[i][axis] = (float)((source[i][axis] - center[axis]) * scale);
    }
}
