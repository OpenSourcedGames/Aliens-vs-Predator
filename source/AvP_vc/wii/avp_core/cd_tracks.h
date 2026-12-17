#ifndef AVP_CORE_CD_TRACKS_H
#define AVP_CORE_CD_TRACKS_H

#include "campaign_catalog.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum { AVP_CD_MAX_TRACKS = 99 };

typedef struct {
    uint8_t track[AVP_CD_MAX_TRACKS];
    unsigned count;
} AvpCdTracks;

bool avp_cd_tracks_read(FILE *file, AvpLevelSelection selection, AvpCdTracks *playlist);

#endif
