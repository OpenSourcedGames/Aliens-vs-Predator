#ifndef AVP_WII_RIF_HIERARCHY_H
#define AVP_WII_RIF_HIERARCHY_H

#include "rif_strategy.h"
#include "rif_topology.h"

typedef struct {
    int32_t offset[3];
    float orientation[4];
    uint32_t time;
    uint32_t flags;
} RifHierarchyFrame;

typedef struct {
    int32_t number;
    int32_t sub_number;
    uint32_t milliseconds;
    uint32_t first_frame;
    uint32_t frame_count;
    bool delta;
} RifHierarchySequence;

typedef struct {
    char name[RIF_OBJECT_NAME_BYTES];
    int32_t parent;
    int32_t object_index;
    int32_t shape_id;
    RifReferenceStatus reference;
    uint32_t first_sequence;
    uint32_t sequence_count;
    bool legacy_sequences;
} RifHierarchySection;

typedef struct {
    char name[RIF_OBJECT_NAME_BYTES];
    uint32_t first_section;
    uint32_t section_count;
} RifHierarchyModel;

typedef struct {
    char name[RIF_OBJECT_NAME_BYTES];
    int32_t library_index;
    int32_t position[3];
    float orientation[4];
    RifObjectId id;
} RifHierarchyPlacement;

typedef struct RifHierarchySet {
    RifHierarchyModel *models;
    RifHierarchySection *sections;
    RifHierarchySequence *sequences;
    RifHierarchyFrame *frames;
    RifHierarchyPlacement *placements;
    uint32_t model_count, model_capacity;
    uint32_t section_count, section_capacity;
    uint32_t sequence_count, sequence_capacity;
    uint32_t frame_count, frame_capacity;
    uint32_t placement_count, placement_capacity;
} RifHierarchySet;

/* Start with a zero-initialized set. Reload replaces its contents. */
void avp_hierarchy_dispose(RifHierarchySet *set);

#endif
