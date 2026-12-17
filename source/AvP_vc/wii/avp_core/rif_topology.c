#include "rif_topology.h"

#include <stdlib.h>

static void *grow(void *items, size_t count, size_t *capacity, size_t element_size)
{
    if (count < *capacity)
        return items;
    size_t limit = SIZE_MAX / element_size;
    if (count >= limit)
        return NULL;
    size_t extra = count / 2 + 16;
    size_t size = extra < limit - count ? count + extra : limit;
    void *replacement = realloc(items, size * element_size);
    if (replacement != NULL)
        *capacity = size;
    return replacement;
}

bool avp_topology_add_object(RifTopology *topology, const RifMapObject *object)
{
    RifMapObject *items = grow(topology->objects, topology->object_count,
                               &topology->object_capacity, sizeof *items);
    if (items == NULL)
        return false;
    topology->objects = items;
    items[topology->object_count++] = *object;
    return true;
}

bool avp_topology_add_shape(RifTopology *topology, const RifMapShape *shape)
{
    RifMapShape *items = grow(topology->shapes, topology->shape_count,
                             &topology->shape_capacity, sizeof *items);
    if (items == NULL)
        return false;
    topology->shapes = items;
    items[topology->shape_count++] = *shape;
    return true;
}

bool avp_topology_add_reference(RifTopology *topology, const RifReference *reference)
{
    RifReference *items = grow(topology->references, topology->reference_count,
                               &topology->reference_capacity, sizeof *items);
    if (items == NULL)
        return false;
    topology->references = items;
    items[topology->reference_count++] = *reference;
    return true;
}

static int compare_objects(const void *left, const void *right)
{
    const RifMapObject *a = left, *b = right;
    return (a->index > b->index) - (a->index < b->index);
}

static int compare_shapes(const void *left, const void *right)
{
    const RifMapShape *a = left, *b = right;
    return (a->id > b->id) - (a->id < b->id);
}

const RifMapShape *avp_topology_find_shape(const RifTopology *topology, int32_t id)
{
    size_t low = 0, high = topology->shape_count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (topology->shapes[mid].id < id)
            low = mid + 1;
        else
            high = mid;
    }
    if (low == topology->shape_count || topology->shapes[low].id != id ||
        (low + 1 < topology->shape_count && topology->shapes[low + 1].id == id))
        return NULL;
    return &topology->shapes[low];
}

RifReferenceStatus avp_topology_lookup(const RifTopology *topology, int32_t index,
                                       const RifMapObject **object)
{
    if (object != NULL)
        *object = NULL;
    if (index < 0)
        return RIF_REFERENCE_UNASSIGNED;

    size_t low = 0, high = topology->object_count;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (topology->objects[mid].index < index)
            low = mid + 1;
        else
            high = mid;
    }
    if (low == topology->object_count || topology->objects[low].index != index)
        return RIF_REFERENCE_MISSING;
    if (low + 1 < topology->object_count && topology->objects[low + 1].index == index)
        return RIF_REFERENCE_AMBIGUOUS;
    if (object != NULL)
        *object = &topology->objects[low];
    return RIF_REFERENCE_RESOLVED;
}

void avp_topology_resolve(RifTopology *topology)
{
    if (topology->object_count > 1)
        qsort(topology->objects, topology->object_count, sizeof *topology->objects,
              compare_objects);
    if (topology->shape_count > 1)
        qsort(topology->shapes, topology->shape_count, sizeof *topology->shapes, compare_shapes);
    for (size_t i = 0; i < topology->object_count; ++i) {
        RifMapObject *object = &topology->objects[i];
        if (!object->has_module || object->shape_id < 0)
            continue;
        const RifMapShape *shape = avp_topology_find_shape(topology, object->shape_id);
        if (shape == NULL)
            continue;
        object->has_bounds = true;
        for (unsigned axis = 0; axis < 3; ++axis) {
            if (shape->minimum[axis] > shape->maximum[axis])
                object->has_bounds = false;
            object->minimum[axis] = (int64_t)object->origin[axis] + shape->minimum[axis];
            object->maximum[axis] = (int64_t)object->origin[axis] + shape->maximum[axis];
        }
    }
    for (size_t i = 0; i < topology->reference_count; ++i) {
        RifReference *reference = &topology->references[i];
        reference->status = avp_topology_lookup(topology, reference->destination, NULL);
    }
}

void avp_topology_dispose(RifTopology *topology)
{
    free(topology->references);
    free(topology->objects);
    free(topology->shapes);
    *topology = (RifTopology){ 0 };
}
