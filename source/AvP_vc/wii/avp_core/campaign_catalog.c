#include "campaign_catalog.h"
#include "../../3dc/avp/win95/Frontend/AvP_EnvInfo.h"

/* AvP_EnvInfo.c indexes RifNamesForEnvironments in its episode-list order. */
static const AvpCampaignLevel marine_levels[] = {
    {"derelict", AVP_ENVIRONMENT_DERELICT}, {"genshd1", AVP_ENVIRONMENT_COLONY},
    {"invasion", AVP_ENVIRONMENT_INVASION}, {"odobenus", AVP_ENVIRONMENT_ORBITAL},
    {"sulaco", AVP_ENVIRONMENT_TYRARGO}, {"hangar", AVP_ENVIRONMENT_TYRARGOHANGAR},
    {"temple_m", AVP_ENVIRONMENT_TEMPLE_M}, {"vaults_m", AVP_ENVIRONMENT_VAULTS_M},
    {"nost03_m", AVP_ENVIRONMENT_FERARCO_M}, {"stat101_m", AVP_ENVIRONMENT_GATEWAY_M},
    {"fall_m", AVP_ENVIRONMENT_WATERFALL_M}
};

static const AvpCampaignLevel predator_levels[] = {
    {"fall", AVP_ENVIRONMENT_WATERFALL}, {"area52", AVP_ENVIRONMENT_AREA52},
    {"vaults", AVP_ENVIRONMENT_VAULTS}, {"furyall", AVP_ENVIRONMENT_FURY161},
    {"caverns", AVP_ENVIRONMENT_CAVERNS}, {"battle", AVP_ENVIRONMENT_CAVERNSEND},
    {"invasion_p", AVP_ENVIRONMENT_INVASION_P}, {"escape_p", AVP_ENVIRONMENT_ESCAPE_P},
    {"temple_p", AVP_ENVIRONMENT_TEMPLE_P}, {"breakout_p", AVP_ENVIRONMENT_EARTHBOUND_P},
    {"sulaco_p", AVP_ENVIRONMENT_TYRARGO_P}
};

static const AvpCampaignLevel alien_levels[] = {
    {"temple", AVP_ENVIRONMENT_TEMPLE}, {"escape", AVP_ENVIRONMENT_ESCAPE},
    {"nost03", AVP_ENVIRONMENT_FERARCO}, {"stat101", AVP_ENVIRONMENT_GATEWAY},
    {"breakout", AVP_ENVIRONMENT_EARTHBOUND}, {"invasion_a", AVP_ENVIRONMENT_INVASION_A},
    {"derelict_a", AVP_ENVIRONMENT_DERELICT_A}, {"sulaco_a", AVP_ENVIRONMENT_TYRARGO_A},
    {"caverns_a", AVP_ENVIRONMENT_CAVERNS_A}, {"furyall_a", AVP_ENVIRONMENT_FURY161_A}
};

const AvpCampaign avp_campaigns[AVP_CAMPAIGN_COUNT] = {
    [AVP_CAMPAIGN_MARINE] = { "Marine", marine_levels, sizeof marine_levels / sizeof marine_levels[0], 6 },
    [AVP_CAMPAIGN_PREDATOR] = { "Predator", predator_levels, sizeof predator_levels / sizeof predator_levels[0], 6 },
    [AVP_CAMPAIGN_ALIEN] = { "Alien", alien_levels, sizeof alien_levels / sizeof alien_levels[0], 5 }
};
