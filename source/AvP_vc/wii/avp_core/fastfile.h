#ifndef AVP_WII_FASTFILE_H
#define AVP_WII_FASTFILE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef enum {
    FASTFILE_MISSING,
    FASTFILE_FOUND,
    FASTFILE_INVALID,
    FASTFILE_IO_ERROR
} FastFileResult;

typedef struct {
    long offset;
    uint32_t size;
} FastFileEntry;

typedef struct {
    unsigned char *bytes;
    uint32_t size;
    uint32_t count;
    long payload_start;
    uint32_t payload_size;
} FastFileDirectory;

bool avp_asset_has_prefix(const char *name, const char *prefix);
FastFileResult avp_fastfile_find(FILE *stream, const char *name, FastFileEntry *entry);
/* A zero-initialized directory can retain a validated index up to max_bytes. */
FastFileResult avp_fastfile_find_cached(FILE *stream, const char *name, FastFileEntry *entry,
                                       FastFileDirectory *cache, uint32_t max_bytes);

#endif
