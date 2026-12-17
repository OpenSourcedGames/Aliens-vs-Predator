#ifndef AVP_WII_FRAME_PROFILE_H
#define AVP_WII_FRAME_PROFILE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct AvpFrameProfile AvpFrameProfile;

typedef struct {
    uint64_t simulation;
    uint64_t submission;
    uint64_t gx_wait;
    uint64_t work;
    bool drew;
    bool diagnostic;
} AvpFrameTiming;

AvpFrameProfile *avp_frame_profile_open(const char *root, uint32_t budget_us);
bool avp_frame_profile_recording(const AvpFrameProfile *profile);
void avp_frame_profile_record(AvpFrameProfile *profile, const AvpFrameTiming *timing);
void avp_frame_profile_close(AvpFrameProfile *profile);

#endif
