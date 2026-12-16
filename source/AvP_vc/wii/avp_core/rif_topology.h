#ifndef AVP_WII_RIF_TOPOLOGY_H
#define AVP_WII_RIF_TOPOLOGY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    RIF_REFERENCE_UNASSIGNED,
    RIF_REFERENCE_MISSING,
    RIF_REFERENCE_AMBIGUOUS,
    RIF_REFERENCE_RESOLVED,
    RIF_REFERENCE_STATUS_COUNT
} RifReferenceStatus;

typedef struct {
    int32_t index;
    int32_t shape_id;
    int32_t origin[3];
    int64_t minimum[3];
    int64_t maximum[3];
    uint32_t flags;
    int32_t acoustic_environment;
    float reverb;
    bool has_module;
    bool has_flags;
    bool has_acoustics;
    bool has_bounds;
} RifMapObject;

typedef struct {
    int32_t id;
    int32_t minimum[3];
    int32_t maximum[3];
} RifMapShape;

typedef struct {
    int32_t source;
    int32_t destination;
    uint32_t flags;
    union {
        struct {
            int32_t branch;
            uint32_t spare;
        } link;
        int32_t position[3];
    } data;
    RifReferenceStatus status;
    bool entry;
} RifReference;

typedef struct RifTopology {
    RifMapObject *objects;
    RifMapShape *shapes;
    RifReference *references;
    size_t object_count;
    size_t reference_count;
    size_t shape_count;
    size_t object_capacity;
    size_t reference_capacity;
    size_t shape_capacity;
} RifTopology;

/* A zero-initialized topology may be reused across probes and must be disposed. */
void avp_topology_dispose(RifTopology *topology);
bool avp_topology_add_object(RifTopology *topology, const RifMapObject *object);
bool avp_topology_add_shape(RifTopology *topology, const RifMapShape *shape);
bool avp_topology_add_reference(RifTopology *topology, const RifReference *reference);
void avp_topology_resolve(RifTopology *topology);
const RifMapShape *avp_topology_find_shape(const RifTopology *topology, int32_t id);
/* Call after resolution. The returned pointer is valid until the next probe or disposal. */
RifReferenceStatus avp_topology_lookup(const RifTopology *topology, int32_t index,
                                       const RifMapObject **object);

#endif
