#ifndef AVP_WII_FRAME_TIME_H
#define AVP_WII_FRAME_TIME_H

#include <stdint.h>

extern int FrameRate;
extern int NormalFrameTime;
extern int PrevNormalFrameTime;
extern int RealFrameTime;
extern int TimeScale;
extern int GlobalFrameCounter;
extern int CloakingPhase;
extern int RouteFinder_CallsThisFrame;

void ResetFrameCounter(void);
void FrameCounterHandler(void);
void avp_reset_frame_counter_at(uint32_t milliseconds);
void avp_rebase_frame_counter_at(uint32_t milliseconds);
void avp_update_frame_counter_at(uint32_t milliseconds);

#endif
