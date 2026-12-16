#include "cd_tracks.h"

static void read_track_row(FILE *file, AvpCdTracks *row)
{
    unsigned track = 0;
    row->count = 0;
    for (int ch = fgetc(file); ; ch = fgetc(file)) {
        if (ch >= '0' && ch <= '9') {
            if (track <= AVP_CD_MAX_TRACKS)
                track = 10 * track + (unsigned)(ch - '0');
            continue;
        }
        if (track > 0 && track <= AVP_CD_MAX_TRACKS && row->count < AVP_CD_MAX_TRACKS)
            row->track[row->count++] = (uint8_t)track;
        track = 0;
        if (ch == ';' || ch == '\r') {
            while (ch != '\n' && ch != EOF)
                ch = fgetc(file);
        }
        if (ch == '\n' || ch == EOF)
            break;
    }
}

bool avp_cd_tracks_read(FILE *file, AvpLevelSelection selection, AvpCdTracks *playlist)
{
    *playlist = (AvpCdTracks){0};
    if ((unsigned)selection.campaign >= AVP_CAMPAIGN_COUNT)
        return false;
    const AvpCampaign *campaign = &avp_campaigns[selection.campaign];
    if (selection.level >= campaign->count)
        return false;
    unsigned level_row = AVP_CAMPAIGN_COUNT + campaign->levels[selection.level].environment;
    unsigned row = 0;
    AvpCdTracks level = {0};
    for (int ch; (ch = fgetc(file)) != EOF;) {
        if (ch == '#') {
            AvpCdTracks parsed = {0};
            read_track_row(file, &parsed);
            if (row == (unsigned)selection.campaign)
                *playlist = parsed;
            if (row++ == level_row) {
                level = parsed;
                break;
            }
        } else {
            while (ch != '\n' && ch != EOF)
                ch = fgetc(file);
        }
    }
    if (ferror(file)) {
        playlist->count = 0;
        return false;
    }
    if (level.count != 0)
        *playlist = level;
    return playlist->count != 0;
}
