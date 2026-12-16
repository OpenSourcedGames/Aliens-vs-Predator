#include "preview_camera.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const float pitch_limit = 1.553343f;
static const float revolution = 6.283185f;

bool avp_preview_camera_options(FILE *stream, PreviewLookOptions *options)
{
    char data[96];
    size_t length = fread(data, 1, sizeof data - 1, stream);
    if (!feof(stream) || ferror(stream) || memchr(data, '\0', length) != NULL)
        return false;
    data[length] = '\0';
    char sensitivity[4], inverted[2];
    int end = -1;
    if (sscanf(data, "avp-camera 1 sensitivity=%3[0123456789] invert_y=%1[01] %n",
               sensitivity, inverted, &end) != 2 || end < 0 || data[end] != '\0')
        return false;
    unsigned percent = (unsigned)strtoul(sensitivity, NULL, 10);
    if (percent < 25 || percent > 300)
        return false;
    *options = (PreviewLookOptions){ .sensitivity_percent = percent, .invert_y = inverted[0] == '1' };
    return true;
}

static float clamp_pitch(float pitch)
{
    return fmaxf(-pitch_limit, fminf(pitch, pitch_limit));
}

bool avp_preview_camera_start(PreviewCamera *camera, const RifPlayerStart *start,
                              const double center[3], double scale)
{
    const int32_t *forward = start->orientation[2];
    if (!start->present || (forward[0] == 0 && forward[1] == 0 && forward[2] == 0))
        return false;
    for (unsigned i = 0; i < 3; ++i)
        camera->position[i] = (float)((start->position[i] - center[i]) * scale);
    camera->yaw = atan2f(forward[0], forward[2]);
    camera->pitch = clamp_pitch(atan2f(-(float)forward[1], hypotf(forward[0], forward[2])));
    return true;
}

bool avp_preview_camera_step(PreviewCamera *camera, const PreviewMotion *motion, float seconds,
                             float speed)
{
    if (seconds <= 0 ||
        (motion->strafe == 0 && motion->forward == 0 && motion->rise == 0 &&
         motion->turn == 0 && motion->look_up == 0))
        return false;

    seconds = fminf(seconds, 0.05f);
    camera->yaw = remainderf(camera->yaw + motion->turn * 1.8f * seconds, revolution);
    camera->pitch = clamp_pitch(camera->pitch + motion->look_up * 1.6f * seconds);
    float sine = sinf(camera->yaw);
    float cosine = cosf(camera->yaw);
    float strafe = motion->strafe * speed * seconds;
    float forward = motion->forward * speed * seconds;
    float rise = motion->rise * speed * seconds;
    float magnitude = motion->strafe * motion->strafe + motion->forward * motion->forward +
                      motion->rise * motion->rise;
    if (magnitude > 1.0f) {
        float normalize = 1.0f / sqrtf(magnitude);
        strafe *= normalize;
        forward *= normalize;
        rise *= normalize;
    }
    camera->position[0] += cosine * strafe + sine * forward;
    camera->position[1] -= rise;
    camera->position[2] += cosine * forward - sine * strafe;
    return true;
}

void avp_preview_camera_view(const PreviewCamera *camera, float view[3][4])
{
    float sy = sinf(camera->yaw), cy = cosf(camera->yaw);
    float sp = sinf(camera->pitch), cp = cosf(camera->pitch);
    /* AvP looks along +Z with +Y down. GX looks along -Z with +Y up. */
    view[0][0] = cy;
    view[0][1] = 0;
    view[0][2] = -sy;
    view[1][0] = -sy * sp;
    view[1][1] = -cp;
    view[1][2] = -cy * sp;
    view[2][0] = -sy * cp;
    view[2][1] = sp;
    view[2][2] = -cy * cp;
    for (unsigned row = 0; row < 3; ++row) {
        view[row][3] = 0;
        for (unsigned col = 0; col < 3; ++col)
            view[row][3] -= view[row][col] * camera->position[col];
    }
}
