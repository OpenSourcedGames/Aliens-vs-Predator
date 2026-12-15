#include "preview_texture.h"

#include <inttypes.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#include "media_decode.h"

enum { PREVIEW_TEXTURE_DIMENSION = 512 };

static bool open_texture(const char *root, const RifTextureName *name, AssetSource *source, AvpAssetCatalog *catalog)
{
    if ((name->flags & RIF_MATERIAL_RELATIVE) != 0) {
        char path[RIF_MATERIAL_PATH + sizeof "Graphics/"];
        int n = snprintf(path, sizeof path, "Graphics/%s", name->path);
        if (n >= 0 && (size_t)n < sizeof path && avp_open_catalog_asset(catalog, root, path, source) == FASTFILE_FOUND)
            return true;
    }
    return avp_open_catalog_asset(catalog, root, name->path, source) == FASTFILE_FOUND;
}

static unsigned gx_wrap(uint32_t size)
{
    return (size & (size - 1)) == 0 ? GX_REPEAT : GX_CLAMP;
}

static u32 texture_format(const AvpBitmap *bitmap)
{
    if (bitmap->bits > 8 || bitmap->palette_size == 0)
        return GX_TF_RGBA8;
    bool gray = true, rgb565 = true;
    for (unsigned i = 0; i < bitmap->palette_size; ++i) {
        const uint8_t *rgba = bitmap->palette[i];
        gray &= rgba[0] == rgba[1] && rgba[1] == rgba[2];
        rgb565 &= (rgba[0] & 7) == (rgba[0] >> 5) &&
                  (rgba[1] & 3) == (rgba[1] >> 6) &&
                  (rgba[2] & 7) == (rgba[2] >> 5) && rgba[3] == 255;
    }
    return gray ? GX_TF_IA8 : rgb565 ? GX_TF_RGB565 : GX_TF_RGBA8;
}

static void tile_row(unsigned char *pixels, const uint8_t *row, uint32_t width, uint32_t y, u32 format)
{
    uint32_t tiles_per_row = (width + 3) / 4;
    uint32_t tile_bytes = format == GX_TF_RGBA8 ? 64 : 32;
    for (uint32_t x = 0; x < width; ++x, row += 4) {
        uint32_t tile = (y / 4) * tiles_per_row + x / 4;
        uint32_t offset = tile * tile_bytes + 2 * ((y % 4) * 4 + x % 4);
        if (format == GX_TF_RGB565) {
            uint16_t color = (uint16_t)((row[0] >> 3) << 11 | (row[1] >> 2) << 5 | (row[2] >> 3));
            pixels[offset] = (uint8_t)(color >> 8);
            pixels[offset + 1] = (uint8_t)color;
        } else {
            /* IA8 stores alpha then intensity; RGBA8 adds a separate GB plane. */
            pixels[offset] = row[3];
            pixels[offset + 1] = row[0];
            if (format == GX_TF_RGBA8) {
                pixels[offset + 32] = row[1];
                pixels[offset + 33] = row[2];
            }
        }
    }
}

static uint32_t load_texture(PreviewTexture *texture, const RifTextureName *name,
                             const char *root, uint32_t budget, AvpAssetCatalog *catalog)
{
    AssetSource source;
    if (!open_texture(root, name, &source, catalog))
        return 0;
    AvpBitmap bitmap;
    if (avp_bitmap_open(&source.reader, &bitmap) != MEDIA_OK ||
        bitmap.width > PREVIEW_TEXTURE_DIMENSION || bitmap.height > PREVIEW_TEXTURE_DIMENSION) {
        avp_close_asset(&source);
        return 0;
    }

    u32 format = texture_format(&bitmap);
    uint32_t size = GX_GetTexBufferSize(bitmap.width, bitmap.height, format, GX_FALSE, 0);
    unsigned char *pixels = size <= budget ? memalign(32, size) : NULL;
    if (pixels == NULL) {
        avp_close_asset(&source);
        return 0;
    }
    memset(pixels, 0, size);
    uint8_t row[PREVIEW_TEXTURE_DIMENSION * 4];
    for (uint32_t y = 0; y < bitmap.height; ++y) {
        if (avp_bitmap_row(&source.reader, &bitmap, y, row, sizeof row) != MEDIA_OK) {
            avp_close_asset(&source);
            free(pixels);
            return 0;
        }
        tile_row(pixels, row, bitmap.width, y, format);
    }
    avp_close_asset(&source);
    DCFlushRange(pixels, size);
    GX_InitTexObj(&texture->descriptor, pixels, bitmap.width, bitmap.height, format,
                  gx_wrap(bitmap.width), gx_wrap(bitmap.height), GX_FALSE);
    GX_InitTexObjFilterMode(&texture->descriptor, GX_NEAR, GX_NEAR);
    texture->pixels = pixels;
    texture->name = name;
    texture->width = (uint16_t)bitmap.width;
    texture->height = (uint16_t)bitmap.height;
    const char *label = format == GX_TF_RGBA8 ? "RGBA8" : format == GX_TF_RGB565 ? "RGB565" : "IA8";
    SYS_Report("AVP GX: upload %" PRIu32 "x%" PRIu32 " %s, %" PRIu32
               " bytes, alinhamento %u\n", bitmap.width, bitmap.height, label, size,
               (unsigned)((uintptr_t)pixels % 32));
    return size;
}

static bool same_texture(const RifTextureName *a, const RifTextureName *b)
{
    return ((a->flags ^ b->flags) & RIF_MATERIAL_RELATIVE) == 0 &&
           avp_asset_has_prefix(a->path, b->path) && avp_asset_has_prefix(b->path, a->path);
}

static PreviewTexture *get_texture(PreviewTextureCache *cache, const RifTextureName *name,
                                    const char *root, uint32_t *budget, AvpAssetCatalog *catalog)
{
    for (unsigned i = 0; i < cache->used; ++i) {
        if (same_texture(cache->entries[i].name, name)) {
            ++cache->hits;
            return &cache->entries[i];
        }
    }
    if (cache->used == PREVIEW_TEXTURE_CACHE_SLOTS)
        return NULL;
    PreviewTexture *texture = &cache->entries[cache->used];
    uint32_t bytes = load_texture(texture, name, root, *budget, catalog);
    if (bytes == 0)
        return NULL;
    ++cache->used;
    cache->bytes += bytes;
    *budget -= bytes;
    return texture;
}

void avp_preview_load_textures(PreviewTextures *textures, int8_t *triangle_slot,
                               const RifMaterials *materials, uint32_t triangles, const char *root,
                               PreviewTextureCache *cache, AvpAssetCatalog *catalog)
{
    memset(triangle_slot, -1, triangles);
    if (materials == NULL)
        return;

    for (uint32_t i = 0; i < triangles; ++i) {
        const RifTriangleMaterial *triangle = &materials->triangles[i];
        if (avp_rif_material_uv(materials, triangle) == NULL)
            continue;
        const RifTextureName *name = avp_rif_texture_name(materials, triangle->image);
        if (name == NULL || (name->flags & RIF_MATERIAL_TRANSPARENT) != 0)
            continue;
        unsigned slot = 0;
        while (slot < textures->used && !same_texture(textures->slots[slot].name, name))
            ++slot;
        if (slot == textures->used && slot < PREVIEW_TEXTURE_SLOTS) {
            textures->slots[slot].name = name;
            ++textures->used;
            textures->slots[slot].texture = get_texture(cache, name, root, &textures->budget, catalog);
            if (textures->slots[slot].texture != NULL)
                ++textures->loaded;
        }
        if (slot < textures->used && textures->slots[slot].texture != NULL) {
            triangle_slot[i] = (int8_t)slot;
            ++textures->textured_triangles;
        }
    }
}

void avp_preview_free_texture_cache(PreviewTextureCache *cache)
{
    for (unsigned i = 0; i < cache->used; ++i)
        free(cache->entries[i].pixels);
}
