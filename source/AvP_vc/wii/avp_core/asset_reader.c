#include "asset_reader.h"

AssetReadResult avp_asset_reader_open(AssetReader *reader, FILE *stream,
                                      const FastFileEntry *region)
{
    *reader = (AssetReader){ 0 };
    if (fseek(stream, 0, SEEK_END) != 0)
        return ASSET_READ_IO;
    long size = ftell(stream);
    if (size < 0)
        return ASSET_READ_IO;

    long origin = region != NULL ? region->offset : 0;
    if (origin < 0 || origin > size)
        return ASSET_READ_BOUNDS;
    uint64_t available = (uint64_t)(size - origin);
    uint64_t length = region != NULL ? region->size : available;
    if (length > available || length > UINT32_MAX)
        return ASSET_READ_BOUNDS;
    if (fseek(stream, origin, SEEK_SET) != 0)
        return ASSET_READ_IO;

    *reader = (AssetReader){ .stream = stream, .origin = origin, .size = (uint32_t)length };
    return ASSET_READ_OK;
}

AssetReadResult avp_asset_seek(AssetReader *reader, uint32_t position)
{
    if (position > reader->size)
        return ASSET_READ_BOUNDS;
    if (position == reader->position)
        return ASSET_READ_OK;
    ++reader->seeks;
    if (fseek(reader->stream, reader->origin + (long)position, SEEK_SET) != 0)
        return ASSET_READ_IO;
    reader->position = position;
    return ASSET_READ_OK;
}

AssetReadResult avp_asset_read(AssetReader *reader, void *dest, uint32_t size)
{
    if (size > reader->size - reader->position)
        return ASSET_READ_BOUNDS;
    if (size == 0)
        return ASSET_READ_OK;
    size_t received = fread(dest, 1, size, reader->stream);
    ++reader->reads;
    reader->bytes_read += received;
    reader->position += (uint32_t)received;
    return received == size ? ASSET_READ_OK : ASSET_READ_IO;
}
