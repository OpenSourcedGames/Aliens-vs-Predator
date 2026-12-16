#ifndef AVP_WII_GX_POSITIONS_H
#define AVP_WII_GX_POSITIONS_H

#include <stdint.h>

/* Center and scale are finite values computed from validated mesh bounds. */
void avp_gx_write_positions(float (*dest)[3], const int32_t (*source)[3], uint32_t vertices,
                             const double center[3], double scale);

#endif
