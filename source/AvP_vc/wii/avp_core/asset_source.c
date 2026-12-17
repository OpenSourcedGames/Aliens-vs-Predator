#include "asset_source.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

static bool normalize_relative_name(const char *name, char *result, size_t capacity)
{
    if (*name == '/' || *name == '\\')
        return false;

    size_t written = 0;
    while (*name != '\0') {
        size_t length = strcspn(name, "/\\");
        if (memchr(name, ':', length) != NULL ||
            (length == 2 && memcmp(name, "..", 2) == 0))
            return false;
        if (length != 0 && !(length == 1 && name[0] == '.')) {
            size_t separator = written != 0;
            if (length >= capacity - written || separator >= capacity - written - length)
                return false;
            if (separator != 0)
                result[written++] = '/';
            memcpy(result + written, name, length);
            written += length;
        }
        name += length;
        if (*name != '\0')
            ++name;
    }
    result[written] = '\0';
    return written != 0;
}

static bool missing_path(int error)
{
    return error == ENOENT || error == ENOTDIR || error == ENODEV || error == ENXIO;
}

static FastFileResult adopt_stream(AssetSource *source, FILE *stream,
                                  const FastFileEntry *region)
{
    AssetReadResult opened = avp_asset_reader_open(&source->reader, stream, region);
    if (opened != ASSET_READ_OK) {
        fclose(stream);
        return opened == ASSET_READ_BOUNDS ? FASTFILE_INVALID : FASTFILE_IO_ERROR;
    }
    source->archived = region != NULL;
    return FASTFILE_FOUND;
}

static FastFileResult search_archive(AvpAssetCatalog *catalog, const char *path, FILE *stream,
                                     const char *name, FastFileEntry *entry)
{
    if (catalog == NULL)
        return avp_fastfile_find(stream, name, entry);
    for (unsigned i = 0; i < catalog->used; ++i) {
        AvpAssetIndex *cached = &catalog->entries[i];
        if (strcmp(path, cached->path) == 0) {
            ++catalog->reused;
            catalog->reused_bytes += cached->directory.size;
            return avp_fastfile_find_cached(stream, name, entry, &cached->directory, 0);
        }
    }
    if (catalog->used == AVP_ASSET_INDEX_SLOTS)
        return avp_fastfile_find(stream, name, entry);
    AvpAssetIndex *slot = &catalog->entries[catalog->used];
    FastFileResult result = avp_fastfile_find_cached(stream, name, entry, &slot->directory,
                                                    AVP_ASSET_INDEX_BUDGET - catalog->bytes);
    if (slot->directory.bytes != NULL) {
        memcpy(slot->path, path, strlen(path) + 1);
        catalog->bytes += slot->directory.size;
        ++catalog->used;
    }
    return result;
}

static bool loose_path(const char *root, const char *relative, AssetSource *source)
{
    int length = snprintf(source->path, sizeof source->path, "%s/%s", root, relative);
    return length >= 0 && (size_t)length < sizeof source->path;
}

static FastFileResult open_loose_file(AssetSource *source)
{
    FILE *loose = fopen(source->path, "rb");
    FastFileResult result = FASTFILE_MISSING;
    if (loose != NULL) {
        result = adopt_stream(source, loose, NULL);
        if (result == FASTFILE_FOUND)
            return result;
        source->loose_unreadable = true;
    } else if (!missing_path(errno)) {
        source->loose_unreadable = true;
        result = FASTFILE_IO_ERROR;
    }

    return result;
}

FastFileResult avp_open_loose_asset(const char *root, const char *name, AssetSource *source)
{
    char relative[512];
    *source = (AssetSource){ 0 };
    if (!normalize_relative_name(name, relative, sizeof relative) || !loose_path(root, relative, source))
        return FASTFILE_INVALID;
    return open_loose_file(source);
}

FastFileResult avp_open_catalog_asset(AvpAssetCatalog *catalog, const char *root, const char *name,
                                     AssetSource *source)
{
    char relative[512];
    *source = (AssetSource){ 0 };
    if (!normalize_relative_name(name, relative, sizeof relative) || !loose_path(root, relative, source))
        return FASTFILE_INVALID;
    FastFileResult result = open_loose_file(source);
    if (result == FASTFILE_FOUND)
        return result;
    int length = snprintf(source->path, sizeof source->path, "%s/fastfile/ffinfo.txt", root);
    if (length < 0 || (size_t)length >= sizeof source->path)
        return FASTFILE_INVALID;
    FILE *list = fopen(source->path, "r");
    if (list == NULL)
        return missing_path(errno) ? result : FASTFILE_IO_ERROR;

    char line[512];
    char archive_relative[512];
    while (fgets(line, sizeof line, list) != NULL) {
        size_t end = strcspn(line, "\r\n");
        if (end == sizeof line - 1) {
            int byte;
            do {
                byte = fgetc(list);
            } while (byte != '\n' && byte != EOF);
            continue;
        }
        line[end] = '\0';
        if (!((line[0] >= 'A' && line[0] <= 'Z') ||
              (line[0] >= 'a' && line[0] <= 'z')))
            continue;

        char *archive = strchr(line, ';');
        if (archive == NULL)
            continue;
        *archive++ = '\0';
        if (!avp_asset_has_prefix(relative, line))
            continue;
        if (!normalize_relative_name(archive, archive_relative, sizeof archive_relative)) {
            if (result == FASTFILE_MISSING)
                result = FASTFILE_INVALID;
            continue;
        }

        length = snprintf(source->path, sizeof source->path, "%s/fastfile/%s", root, archive_relative);
        if (length < 0 || (size_t)length >= sizeof source->path) {
            result = FASTFILE_INVALID;
            continue;
        }
        FILE *file = fopen(source->path, "rb");
        if (file == NULL) {
            if (!missing_path(errno))
                result = FASTFILE_IO_ERROR;
            continue;
        }
        FastFileEntry entry;
        FastFileResult candidate = search_archive(catalog, source->path, file, relative, &entry);
        if (candidate == FASTFILE_FOUND) {
            candidate = adopt_stream(source, file, &entry);
            if (candidate == FASTFILE_FOUND) {
                result = candidate;
                break;
            }
        } else {
            fclose(file);
        }
        if (candidate == FASTFILE_IO_ERROR ||
            (candidate == FASTFILE_INVALID && result == FASTFILE_MISSING))
            result = candidate;
    }
    if (result != FASTFILE_FOUND && ferror(list))
        result = FASTFILE_IO_ERROR;
    fclose(list);
    return result;
}

FastFileResult avp_open_asset(const char *root, const char *name, AssetSource *source)
{
    return avp_open_catalog_asset(NULL, root, name, source);
}

void avp_asset_catalog_release(AvpAssetCatalog *catalog)
{
    for (unsigned i = 0; i < catalog->used; ++i)
        free(catalog->entries[i].directory.bytes);
    *catalog = (AvpAssetCatalog){0};
}

void avp_close_asset(AssetSource *source)
{
    if (source->reader.stream != NULL)
        fclose(source->reader.stream);
    source->reader = (AssetReader){ 0 };
}
