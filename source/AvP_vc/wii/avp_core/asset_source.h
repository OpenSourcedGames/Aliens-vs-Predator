#ifndef AVP_WII_ASSET_SOURCE_H
#define AVP_WII_ASSET_SOURCE_H

#include "asset_reader.h"

typedef struct {
    AssetReader reader;
    bool archived;
    bool loose_unreadable;
    char path[512];
} AssetSource;

enum { AVP_ASSET_INDEX_SLOTS = 4, AVP_ASSET_INDEX_BUDGET = 512 * 1024 };

typedef struct {
    char path[512];
    FastFileDirectory directory;
} AvpAssetIndex;

typedef struct {
    AvpAssetIndex entries[AVP_ASSET_INDEX_SLOTS];
    unsigned used;
    unsigned reused;
    uint32_t bytes;
    uint64_t reused_bytes;
} AvpAssetCatalog;

FastFileResult avp_open_asset(const char *root, const char *name, AssetSource *source);
FastFileResult avp_open_loose_asset(const char *root, const char *name, AssetSource *source);
FastFileResult avp_open_catalog_asset(AvpAssetCatalog *catalog, const char *root, const char *name,
                                     AssetSource *source);
void avp_asset_catalog_release(AvpAssetCatalog *catalog);
void avp_close_asset(AssetSource *source);

#endif
