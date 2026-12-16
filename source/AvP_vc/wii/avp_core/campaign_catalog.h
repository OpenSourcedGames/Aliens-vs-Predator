#ifndef AVP_WII_CAMPAIGN_CATALOG_H
#define AVP_WII_CAMPAIGN_CATALOG_H

typedef enum {
    AVP_CAMPAIGN_MARINE,
    AVP_CAMPAIGN_PREDATOR,
    AVP_CAMPAIGN_ALIEN,
    AVP_CAMPAIGN_COUNT
} AvpCampaignId;

typedef struct {
    const char *rif_name;
    unsigned environment;
} AvpCampaignLevel;

typedef struct {
    const char *name;
    const AvpCampaignLevel *levels;
    unsigned count;
    unsigned basic_count;
} AvpCampaign;

typedef struct {
    AvpCampaignId campaign;
    unsigned level;
} AvpLevelSelection;

extern const AvpCampaign avp_campaigns[AVP_CAMPAIGN_COUNT];

#endif
