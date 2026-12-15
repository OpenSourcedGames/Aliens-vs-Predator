#include "frame_time.h"

#include "3dc.h"
#include "inline.h"

#include <ogc/lwp_watchdog.h>

int FrameRate;
int NormalFrameTime;
int PrevNormalFrameTime;
int RealFrameTime;
int TimeScale = ONE_FIXED;
int GlobalFrameCounter;
/* Avpview.c owns this counter when the original view code is linked. */
int CloakingPhase __attribute__((weak));
int RouteFinder_CallsThisFrame;

static uint32_t last_tick;

uint32_t GetTickCount(void)
{
    return (uint32_t)ticks_to_millisecs(gettime());
}

void avp_rebase_frame_counter_at(uint32_t milliseconds)
{
    last_tick = milliseconds;
}

void avp_reset_frame_counter_at(uint32_t milliseconds)
{
    avp_rebase_frame_counter_at(milliseconds);
    NormalFrameTime = ONE_FIXED / 16;
    PrevNormalFrameTime = NormalFrameTime;
    RealFrameTime = NormalFrameTime;
    FrameRate = 16;
    GlobalFrameCounter = 0;
    CloakingPhase = 0;
    RouteFinder_CallsThisFrame = 0;
}

void avp_update_frame_counter_at(uint32_t milliseconds)
{
    uint32_t elapsed = milliseconds - last_tick;
    last_tick = milliseconds;
    if (elapsed == 0)
        elapsed = 1;
    FrameRate = TimerFrame / elapsed;
    PrevNormalFrameTime = NormalFrameTime;

    int64_t unscaled = (int64_t)elapsed * ONE_FIXED / TimerFrame;
    RealFrameTime = unscaled > INT_MAX ? INT_MAX : (int)unscaled;
    int64_t scaled = (int64_t)RealFrameTime * TimeScale >> ONE_FIXED_SHIFT;
    if (scaled < INT_MIN)
        scaled = INT_MIN;
    NormalFrameTime = scaled > ONE_FIXED / 4 ? ONE_FIXED / 4 : (int)scaled;
    GlobalFrameCounter = avp_signed_word((uint32_t)GlobalFrameCounter + 1);
    CloakingPhase = avp_signed_word((uint32_t)CloakingPhase + (uint32_t)(NormalFrameTime >> 5));
    RouteFinder_CallsThisFrame = 0;
}

void ResetFrameCounter(void)
{
    avp_reset_frame_counter_at(GetTickCount());
}

void FrameCounterHandler(void)
{
    avp_update_frame_counter_at(GetTickCount());
}
