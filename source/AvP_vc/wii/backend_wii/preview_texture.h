#ifndef AVP_WII_PREVIEW_TEXTURE_H
#define AVP_WII_PREVIEW_TEXTURE_H

#include <gccore.h>

#include "../avp_core/asset_source.h"
#include "../avp_core/rif_material.h"

enum {
    PREVIEW_TEXTURE_SLOTS = 16,
    PREVIEW_TEXTURE_BYTES = 2 * 1024 * 1024,
    PREVIEW_TEXTURE_CACHE_SLOTS = 3 * PREVIEW_TEXTURE_SLOTS
};

typedef struct {
    GXTexObj descriptor;
    void *pixels;
    const RifTextureName *name;
    uint16_t width;
    uint16_t height;
} PreviewTexture;

typedef struct {
    const RifTextureName *name;
    PreviewTexture *texture;
} PreviewTextureSlot;

typedef struct {
    PreviewTexture entries[PREVIEW_TEXTURE_CACHE_SLOTS];
    unsigned used;
    unsigned hits;
    uint32_t bytes;
    u8 filter;
} PreviewTextureCache;

typedef struct {
    PreviewTextureSlot slots[PREVIEW_TEXTURE_SLOTS];
    uint32_t budget;
    unsigned used;
    unsigned loaded;
    uint32_t textured_triangles;
} PreviewTextures;

void avp_preview_load_textures(PreviewTextures *textures, int8_t *triangle_slot,
                               const RifMaterials *materials, uint32_t triangles, const char *root,
                               PreviewTextureCache *cache, AvpAssetCatalog *catalog);
void avp_preview_free_texture_cache(PreviewTextureCache *cache);

#endif
