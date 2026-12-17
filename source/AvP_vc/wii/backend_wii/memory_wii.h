#ifndef AVP_WII_MEMORY_WII_H
#define AVP_WII_MEMORY_WII_H

#include <stddef.h>
#include <stdbool.h>

typedef struct {
    unsigned cycle;
    size_t baseline;
    size_t peak;
    size_t asset_baseline;
    size_t asset_peak;
} AvpMemoryTrace;

bool avp_memory_initialize(void);
void *avp_memory_asset_alloc(size_t size);
void avp_memory_asset_free(void *buffer);
size_t avp_memory_asset_used(void);
size_t avp_memory_report(const char *stage, AvpMemoryTrace *trace);
void avp_memory_finish(AvpMemoryTrace *trace);

#endif
