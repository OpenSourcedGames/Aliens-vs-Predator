#include "fastfile.h"

#include <stdlib.h>
#include <string.h>

#include "asset_bytes.h"

enum { FASTFILE_HEADER_SIZE = 20, FASTFILE_ENTRY_FIELDS = 8, FASTFILE_MIN_ENTRY = 12 };

static unsigned char normalize(unsigned char byte)
{
    if (byte >= 'A' && byte <= 'Z')
        return (unsigned char)(byte + ('a' - 'A'));
    return byte == '\\' ? '/' : byte;
}

bool avp_asset_has_prefix(const char *name, const char *prefix)
{
    while (*prefix != '\0') {
        if (normalize((unsigned char)*name++) != normalize((unsigned char)*prefix++))
            return false;
    }
    return true;
}

static FastFileResult read_header(FILE *stream, FastFileDirectory *directory)
{
    unsigned char header[FASTFILE_HEADER_SIZE];

    if (fseek(stream, 0, SEEK_END) != 0)
        return FASTFILE_IO_ERROR;
    long file_size = ftell(stream);
    if (file_size < 0 || fseek(stream, 0, SEEK_SET) != 0)
        return FASTFILE_IO_ERROR;
    if (fread(header, 1, sizeof header, stream) != sizeof header)
        return ferror(stream) ? FASTFILE_IO_ERROR : FASTFILE_INVALID;
    if (memcmp(header, "RFFL", 4) != 0 || avp_read_le32(header + 4) != 0)
        return FASTFILE_INVALID;

    uint32_t count = avp_read_le32(header + 8);
    uint32_t index_size = avp_read_le32(header + 12);
    uint32_t payload_size = avp_read_le32(header + 16);
    uint64_t payload_start = (uint64_t)FASTFILE_HEADER_SIZE + index_size;
    if (payload_start + payload_size > (uint64_t)file_size ||
        count > index_size / FASTFILE_MIN_ENTRY)
        return FASTFILE_INVALID;
    *directory = (FastFileDirectory){ .size = index_size, .count = count,
                                      .payload_start = (long)payload_start, .payload_size = payload_size };
    return FASTFILE_FOUND;
}

static FastFileResult scan_directory(FILE *stream, const FastFileDirectory *directory,
                                     const char *name, FastFileEntry *entry, bool validated)
{
    const unsigned char *cursor = directory->bytes;
    uint32_t remaining = directory->size;
    FastFileResult result = FASTFILE_MISSING;
    FastFileEntry match;
    for (uint32_t i = 0; i < directory->count; ++i) {
        unsigned char fields[FASTFILE_ENTRY_FIELDS];
        if (remaining < FASTFILE_MIN_ENTRY)
            return FASTFILE_INVALID;
        if (cursor != NULL) {
            memcpy(fields, cursor, sizeof fields);
            cursor += sizeof fields;
        } else if (fread(fields, 1, sizeof fields, stream) != sizeof fields) {
            return ferror(stream) ? FASTFILE_IO_ERROR : FASTFILE_INVALID;
        }

        uint32_t offset = avp_read_le32(fields);
        uint32_t size = avp_read_le32(fields + 4);
        if (offset > directory->payload_size || size > directory->payload_size - offset)
            return FASTFILE_INVALID;

        remaining -= sizeof fields;
        uint32_t name_size;
        bool matches;
        if (cursor != NULL) {
            const unsigned char *end = memchr(cursor, '\0', remaining);
            if (end == NULL)
                return FASTFILE_INVALID;
            name_size = (uint32_t)(end - cursor) + 1;
            matches = result == FASTFILE_MISSING && avp_asset_has_prefix(name, (const char *)cursor) &&
                      name[name_size - 1] == '\0';
            cursor = end + 1;
        } else {
            uint32_t name_start = remaining;
            const char *query = name;
            matches = true;
            int byte;
            do {
                if (remaining == 0)
                    return FASTFILE_INVALID;
                byte = fgetc(stream);
                if (byte == EOF)
                    return ferror(stream) ? FASTFILE_IO_ERROR : FASTFILE_INVALID;
                --remaining;
                if (matches && byte != 0)
                    matches = normalize((unsigned char)byte) == normalize((unsigned char)*query++);
            } while (byte != 0);
            name_size = name_start - remaining;
            remaining = name_start;
            matches = matches && *query == '\0';
        }
        remaining -= name_size;

        uint32_t padding = (4 - name_size % 4) % 4;
        if (name_size == 1 || padding > remaining)
            return FASTFILE_INVALID;
        if (cursor != NULL)
            cursor += padding;
        else if (padding != 0 && fseek(stream, (long)padding, SEEK_CUR) != 0)
            return FASTFILE_IO_ERROR;
        remaining -= padding;

        if (result == FASTFILE_MISSING && matches) {
            match = (FastFileEntry){ directory->payload_start + (long)offset, size };
            result = FASTFILE_FOUND;
            if (validated)
                break;
        }
    }

    if (result == FASTFILE_FOUND)
        *entry = match;
    return result;
}

FastFileResult avp_fastfile_find_cached(FILE *stream, const char *name, FastFileEntry *entry,
                                       FastFileDirectory *cache, uint32_t max_bytes)
{
    if (cache != NULL && cache->bytes != NULL)
        return scan_directory(stream, cache, name, entry, true);
    FastFileDirectory directory;
    FastFileResult result = read_header(stream, &directory);
    if (result != FASTFILE_FOUND)
        return result;
    if (cache != NULL && directory.size != 0 && directory.size <= max_bytes) {
        directory.bytes = malloc(directory.size);
        if (directory.bytes != NULL && fread(directory.bytes, 1, directory.size, stream) != directory.size) {
            result = ferror(stream) ? FASTFILE_IO_ERROR : FASTFILE_INVALID;
            free(directory.bytes);
            return result;
        }
    }
    result = scan_directory(stream, &directory, name, entry, false);
    if (directory.bytes != NULL) {
        if (result == FASTFILE_FOUND || result == FASTFILE_MISSING)
            *cache = directory;
        else
            free(directory.bytes);
    }
    return result;
}

FastFileResult avp_fastfile_find(FILE *stream, const char *name, FastFileEntry *entry)
{
    return avp_fastfile_find_cached(stream, name, entry, NULL, 0);
}
