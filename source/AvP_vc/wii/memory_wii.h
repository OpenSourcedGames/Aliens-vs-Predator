#ifndef AVP_WII_MEMORY_WII_H
#define AVP_WII_MEMORY_WII_H

#include <stddef.h>

typedef struct {
    unsigned cycle;
    size_t baseline;
    size_t peak;
} AvpMemoryTrace;

size_t avp_memory_report(const char *stage, AvpMemoryTrace *trace);
void avp_memory_finish(AvpMemoryTrace *trace);

#endif
