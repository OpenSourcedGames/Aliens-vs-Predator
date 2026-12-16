#include "initialize.h"

#include "3dc.h"
#include "frame_time.h"

void ConstructOneOverSinTable(void);

void avp_initialize_engine_math(void)
{
    ConstructOneOverSinTable();
    SetFastRandom();
    ResetFrameCounter();
}
