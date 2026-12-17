#ifndef AVP_WII_ASSET_READER_H
#define AVP_WII_ASSET_READER_H

#include "fastfile.h"

typedef enum {
    ASSET_READ_OK,
    ASSET_READ_BOUNDS,
    ASSET_READ_IO
} AssetReadResult;

/* Exclusively borrows the stream cursor. The owner remains responsible for closing it. */
typedef struct {
    FILE *stream;
    long origin;
    uint32_t size;
    uint32_t position;
    uint64_t bytes_read;
    uint32_t reads;
    uint32_t seeks;
} AssetReader;

AssetReadResult avp_asset_reader_open(AssetReader *reader, FILE *stream,
                                      const FastFileEntry *region);
AssetReadResult avp_asset_seek(AssetReader *reader, uint32_t position);
/* Exact read. A request beyond the region leaves the cursor unchanged. */
AssetReadResult avp_asset_read(AssetReader *reader, void *dest, uint32_t size);

#endif
