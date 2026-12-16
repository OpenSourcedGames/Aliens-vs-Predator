#ifndef AVP_WII_MUSIC_WII_H
#define AVP_WII_MUSIC_WII_H

#include "../avp_core/campaign_catalog.h"

void avp_music_open(const char *root, AvpLevelSelection selection);
void avp_music_update(void);
void avp_music_close(void);
/* Called after the DSP is reset and no longer borrows music data. */
void avp_music_dsp_reset(void);

#endif
