#include "campaign_catalog.h"

/* AvP_EnvInfo.c indexes RifNamesForEnvironments in its episode-list order. */
static const char *const marine_levels[] = {
    "derelict", "genshd1", "invasion", "odobenus", "sulaco", "hangar",
    "temple_m", "vaults_m", "nost03_m", "stat101_m", "fall_m"
};

static const char *const predator_levels[] = {
    "fall", "area52", "vaults", "furyall", "caverns", "battle",
    "invasion_p", "escape_p", "temple_p", "breakout_p", "sulaco_p"
};

static const char *const alien_levels[] = {
    "temple", "escape", "nost03", "stat101", "breakout",
    "invasion_a", "derelict_a", "sulaco_a", "caverns_a", "furyall_a"
};

const AvpCampaign avp_campaigns[AVP_CAMPAIGN_COUNT] = {
    [AVP_CAMPAIGN_MARINE] = { "Marine", marine_levels, sizeof marine_levels / sizeof marine_levels[0], 6 },
    [AVP_CAMPAIGN_PREDATOR] = { "Predator", predator_levels, sizeof predator_levels / sizeof predator_levels[0], 6 },
    [AVP_CAMPAIGN_ALIEN] = { "Alien", alien_levels, sizeof alien_levels / sizeof alien_levels[0], 5 }
};
