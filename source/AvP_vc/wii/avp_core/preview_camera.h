#ifndef AVP_WII_PREVIEW_CAMERA_H
#define AVP_WII_PREVIEW_CAMERA_H

#include "rif_probe.h"

typedef struct {
    float position[3];
    float yaw;
    float pitch;
} PreviewCamera;

typedef struct {
    float strafe;
    float forward;
    float rise;
    float turn;
    float look_up;
} PreviewMotion;

typedef struct {
    unsigned sensitivity_percent;
    bool invert_y;
} PreviewLookOptions;

/* On failure, leaves the caller's defaults in place. */
bool avp_preview_camera_options(FILE *stream, PreviewLookOptions *options);

bool avp_preview_camera_start(PreviewCamera *camera, const RifPlayerStart *start,
                              const double center[3], double scale);
bool avp_preview_camera_step(PreviewCamera *camera, const PreviewMotion *motion, float seconds,
                             float speed);
void avp_preview_camera_view(const PreviewCamera *camera, float view[3][4]);

#endif
