#include "level_collision.h"

#include <limits.h>
#include <string.h>

#include "3dc.h"
#include "inline.h"
#include "collision_polygon.h"
#include "extents.h"

static int intersection_fraction(int distance, int direction)
{
    int64_t result = (int64_t)distance * ONE_FIXED / direction;
    return result >= 0 && result <= ONE_FIXED ? (int)result : -1;
}

/* The legacy routine already rejects the zero-normal case after these diagnostics. */
#define LOGDXFMT(args) ((void)0)
#define LOCALASSERT(condition) ((void)0)
#define AVP_NRBB_DIVIDE intersection_fraction
#include "nrbb_polygon.inl"
#undef LOCALASSERT
#undef LOGDXFMT

enum {
    MAX_COLLISION_POLYGONS = 3000,
    MAX_CONTACTS = 4,
    MAX_SUBSTEPS = 32,
    MAX_ALIEN_ROUTE_HOPS = 4,
    POLYGONS_PER_BLOCK = 8,
    MIN_POLYGONS_FOR_BLOCKS = 32,
    ENTRY_NESTED_OR_VERTICAL = 0x02 | 0x04 | 0x08,
    MAX_WORLD_COORDINATE = 1 << 27,
    FLOOR_THRESHOLD = 30000,
    NEARLY_FLAT_FLOOR_THRESHOLD = 60000,
    MODULE_TOLERANCE = 50
};

typedef struct {
    int32_t low[3];
    int32_t high[3];
} Bounds;

typedef struct {
    const RifMesh *mesh;
    const Bounds *blocks;
    int32_t index;
    int32_t origin[3];
    Bounds bounds;
    Bounds volume;
    Bounds motion_volume;
    const int32_t (*pose)[3];
    size_t first_link;
    size_t link_count;
    size_t first_entry;
    size_t entry_count;
} ModuleCollider;

typedef struct {
    uint32_t from;
    uint32_t to;
    int32_t point[3];
} ModuleEntry;

struct AvpCollisionWorld {
    uint32_t module_count;
    uint32_t polygon_count;
    uint32_t capacity;
    uint32_t candidate_count;
    struct ColPolyTag *candidates;
    uint32_t *links;
    ModuleEntry *entries;
    size_t *next_entry;
    uint32_t *route_queue;
    uint32_t route_target;
    Bounds *polygon_blocks;
    ModuleCollider modules[];
};

static void bounds_expand(Bounds *bounds, const int32_t point[3]);

static void build_polygon_blocks(AvpCollisionWorld *world, const RifMeshSet *meshes)
{
    uint32_t block_count[RIF_MESH_SET_LIMIT] = {0};
    size_t count = 0;
    for (uint32_t i = 0; i < meshes->count; ++i) {
        const RifMesh *mesh = meshes->meshes[i];
        if (mesh->polygon_count < MIN_POLYGONS_FOR_BLOCKS)
            continue;
        for (uint32_t m = 0; m < world->module_count; ++m) {
            if (world->modules[m].mesh == mesh) {
                block_count[i] = (mesh->polygon_count - 1) / POLYGONS_PER_BLOCK + 1;
                count += block_count[i];
                break;
            }
        }
    }
    if (count == 0 || count > SIZE_MAX / sizeof world->polygon_blocks[0])
        return;
    Bounds *blocks = malloc(count * sizeof blocks[0]);
    if (blocks == NULL)
        return;
    world->polygon_blocks = blocks;

    for (uint32_t i = 0; i < meshes->count; ++i) {
        if (block_count[i] == 0)
            continue;
        const RifMesh *mesh = meshes->meshes[i];
        for (uint32_t m = 0; m < world->module_count; ++m) {
            if (world->modules[m].mesh == mesh)
                world->modules[m].blocks = blocks;
        }
        for (uint32_t polygon = 0; polygon < mesh->polygon_count; ++polygon) {
            const RifPolygon *face = &mesh->polygons[polygon];
            Bounds *block = &blocks[polygon / POLYGONS_PER_BLOCK];
            const int32_t *first = mesh->positions[face->indices[0]];
            if (polygon % POLYGONS_PER_BLOCK == 0)
                *block = (Bounds){ .low = { first[0], first[1], first[2] },
                                   .high = { first[0], first[1], first[2] } };
            for (unsigned corner = 0; corner < face->corners; ++corner)
                bounds_expand(block, mesh->positions[face->indices[corner]]);
        }
        blocks += block_count[i];
    }
}

static const RifMesh *find_mesh(const RifMeshSet *meshes, int32_t shape_id)
{
    for (uint32_t i = 0; i < meshes->count; ++i) {
        const RifMesh *mesh = meshes->meshes[i];
        if (mesh->shape_id == shape_id && !mesh->ambiguous_id && mesh->polygon_count != 0)
            return mesh;
    }
    return NULL;
}

static uint32_t module_slot(const AvpCollisionWorld *world, int32_t index)
{
    uint32_t low = 0, high = world->module_count;
    while (low < high) {
        uint32_t mid = low + (high - low) / 2;
        if (world->modules[mid].index < index)
            low = mid + 1;
        else
            high = mid;
    }
    return low < world->module_count && world->modules[low].index == index ? low : world->module_count;
}

static bool linked_slots(const AvpCollisionWorld *world, const RifReference *ref,
                          uint32_t *source, uint32_t *destination)
{
    if (ref->entry || ref->status != RIF_REFERENCE_RESOLVED || ref->source == ref->destination)
        return false;
    *source = module_slot(world, ref->source);
    *destination = module_slot(world, ref->destination);
    return *source < world->module_count && *destination < world->module_count;
}

static bool build_module_links(AvpCollisionWorld *world, const RifTopology *topology)
{
    for (size_t i = 0; i < topology->reference_count; ++i) {
        uint32_t source, destination;
        if (linked_slots(world, &topology->references[i], &source, &destination))
            ++world->modules[source].link_count;
    }
    size_t count = 0;
    for (uint32_t i = 0; i < world->module_count; ++i) {
        ModuleCollider *module = &world->modules[i];
        module->first_link = count;
        count += module->link_count;
        module->link_count = 0;
    }
    if (count == 0)
        return true;
    if (count > SIZE_MAX / sizeof world->links[0])
        return false;
    world->links = malloc(count * sizeof world->links[0]);
    if (world->links == NULL)
        return false;
    for (size_t i = 0; i < topology->reference_count; ++i) {
        uint32_t source, destination;
        if (linked_slots(world, &topology->references[i], &source, &destination)) {
            ModuleCollider *module = &world->modules[source];
            world->links[module->first_link + module->link_count++] = destination;
        }
    }
    return true;
}

static bool set_axis_bounds(Bounds *bounds, unsigned axis, int64_t low, int64_t high)
{
    if (low < -MAX_WORLD_COORDINATE || high > MAX_WORLD_COORDINATE || low > high)
        return false;
    bounds->low[axis] = (int32_t)low;
    bounds->high[axis] = (int32_t)high;
    return true;
}

static bool read_entry(const AvpCollisionWorld *world, const RifReference *ref, ModuleEntry *entry)
{
    if (!ref->entry || ref->status != RIF_REFERENCE_RESOLVED || ref->source == ref->destination ||
        (ref->flags & ENTRY_NESTED_OR_VERTICAL) != 0)
        return false;
    entry->from = module_slot(world, ref->source);
    entry->to = module_slot(world, ref->destination);
    if (entry->from == world->module_count || entry->to == world->module_count)
        return false;
    /* The RIF stores the entry into the adjacent module in world coordinates. */
    for (unsigned axis = 0; axis < 3; ++axis) {
        int32_t point = ref->data.position[axis];
        if (point < -MAX_WORLD_COORDINATE || point > MAX_WORLD_COORDINATE)
            return false;
        entry->point[axis] = point;
    }
    return true;
}

static bool build_module_entries(AvpCollisionWorld *world, const RifTopology *topology)
{
    size_t count = 0;
    for (size_t i = 0; i < topology->reference_count; ++i) {
        ModuleEntry entry;
        if (read_entry(world, &topology->references[i], &entry)) {
            ++world->modules[entry.to].entry_count;
            ++count;
        }
    }
    if (count == 0)
        return true;
    if (count > SIZE_MAX / sizeof world->entries[0])
        return false;
    world->entries = malloc(count * sizeof world->entries[0]);
    world->next_entry = malloc(world->module_count * sizeof world->next_entry[0]);
    world->route_queue = malloc(world->module_count * sizeof world->route_queue[0]);
    if (world->entries == NULL || world->next_entry == NULL || world->route_queue == NULL)
        return false;
    world->route_target = world->module_count;
    size_t offset = 0;
    for (uint32_t i = 0; i < world->module_count; ++i) {
        ModuleCollider *module = &world->modules[i];
        module->first_entry = offset;
        offset += module->entry_count;
        module->entry_count = 0;
    }
    for (size_t i = 0; i < topology->reference_count; ++i) {
        ModuleEntry entry;
        if (read_entry(world, &topology->references[i], &entry)) {
            ModuleCollider *module = &world->modules[entry.to];
            world->entries[module->first_entry + module->entry_count++] = entry;
        }
    }
    return true;
}

static void find_routes_to(AvpCollisionWorld *world, uint32_t target)
{
    world->route_target = target;
    for (uint32_t i = 0; i < world->module_count; ++i)
        world->next_entry[i] = SIZE_MAX;
    uint32_t head = 0;
    uint32_t tail = 1;
    world->route_queue[0] = target;
    /* Walk incoming edges once and reuse the resulting next hops for every Alien. */
    for (unsigned hop = 0; hop < MAX_ALIEN_ROUTE_HOPS && head < tail; ++hop) {
        uint32_t layer_end = tail;
        while (head < layer_end) {
            const ModuleCollider *module = &world->modules[world->route_queue[head++]];
            size_t end = module->first_entry + module->entry_count;
            for (size_t i = module->first_entry; i < end; ++i) {
                uint32_t from = world->entries[i].from;
                if (from == target || world->next_entry[from] != SIZE_MAX)
                    continue;
                world->next_entry[from] = i;
                world->route_queue[tail++] = from;
            }
        }
    }
}

int32_t avp_collision_next_alien_module(AvpCollisionWorld *world, int32_t from_id,
                                       int32_t target_id, int32_t point[3])
{
    if (world->entries == NULL || from_id < 0 || target_id < 0 || from_id == target_id)
        return -1;
    uint32_t from = module_slot(world, from_id);
    uint32_t target = module_slot(world, target_id);
    if (from == world->module_count || target == world->module_count)
        return -1;
    if (world->route_target != target)
        find_routes_to(world, target);
    if (world->next_entry[from] == SIZE_MAX)
        return -1;
    const ModuleEntry *entry = &world->entries[world->next_entry[from]];
    memcpy(point, entry->point, sizeof entry->point);
    return world->modules[entry->to].index;
}

static bool build_module(ModuleCollider *module, const RifMeshSet *meshes, const RifMapObject *map)
{
    module->index = map->index;
    const RifMesh *mesh = find_mesh(meshes, map->shape_id);
    bool has_mesh = mesh != NULL;
    bool has_volume = map->has_bounds;
    for (unsigned axis = 0; axis < 3; ++axis) {
        int32_t origin = map->origin[axis];
        module->origin[axis] = origin;
        if (has_mesh)
            has_mesh = set_axis_bounds(&module->bounds, axis, (int64_t)origin + mesh->minimum[axis],
                                        (int64_t)origin + mesh->maximum[axis]);
        if (has_volume)
            has_volume = set_axis_bounds(&module->volume, axis, map->minimum[axis], map->maximum[axis]);
    }
    module->mesh = has_mesh ? mesh : NULL;
    if (!has_volume && has_mesh)
        module->volume = module->bounds;
    module->motion_volume = module->volume;
    return has_volume || has_mesh;
}

AvpCollisionWorld *avp_collision_world_create(const RifMeshSet *meshes, const RifTopology *topology)
{
    size_t capacity = 0;
    for (size_t i = 0; i < topology->object_count; ++i) {
        const RifMapObject *map = &topology->objects[i];
        if (map->has_module && map->shape_id >= 0)
            ++capacity;
    }
    if (capacity == 0 || capacity > (SIZE_MAX - sizeof(AvpCollisionWorld)) / sizeof(ModuleCollider))
        return NULL;
    AvpCollisionWorld *world = calloc(1, sizeof *world + capacity * sizeof world->modules[0]);
    if (world == NULL)
        return NULL;
    for (size_t i = 0; i < topology->object_count; ++i) {
        const RifMapObject *map = &topology->objects[i];
        if (!map->has_module || map->shape_id < 0 ||
            avp_topology_lookup(topology, map->index, NULL) != RIF_REFERENCE_RESOLVED)
            continue;
        ModuleCollider *module = &world->modules[world->module_count];
        if (build_module(module, meshes, map)) {
            ++world->module_count;
            if (module->mesh != NULL)
                world->polygon_count += module->mesh->polygon_count;
        }
    }
    world->capacity = world->polygon_count < MAX_COLLISION_POLYGONS
                    ? world->polygon_count : MAX_COLLISION_POLYGONS;
    if (world->capacity != 0)
        world->candidates = malloc(world->capacity * sizeof world->candidates[0]);
    if (world->candidates == NULL || !build_module_links(world, topology) || !build_module_entries(world, topology)) {
        avp_collision_world_free(world);
        return NULL;
    }
    build_polygon_blocks(world, meshes);
    return world;
}

void avp_collision_world_free(AvpCollisionWorld *world)
{
    if (world != NULL) {
        free(world->candidates);
        free(world->links);
        free(world->entries);
        free(world->next_entry);
        free(world->route_queue);
        free(world->polygon_blocks);
        free(world);
    }
}

void avp_collision_world_counts(const AvpCollisionWorld *world, uint32_t *modules, uint32_t *polygons)
{
    *modules = world->module_count;
    *polygons = world->polygon_count;
}

static bool contains_position(const ModuleCollider *module, const int32_t p[3], int tolerance)
{
    for (unsigned axis = 0; axis < 3; ++axis) {
        if (p[axis] < module->volume.low[axis] - tolerance ||
            p[axis] > module->volume.high[axis] + tolerance)
            return false;
    }
    return true;
}

int32_t avp_collision_module_at(const AvpCollisionWorld *world, const int32_t position[3],
                                 int32_t previous_id)
{
    uint32_t previous_slot = module_slot(world, previous_id);
    for (int tolerance = 0; tolerance <= MODULE_TOLERANCE; tolerance += MODULE_TOLERANCE) {
        if (previous_slot < world->module_count) {
            const ModuleCollider *previous = &world->modules[previous_slot];
            if (contains_position(previous, position, tolerance))
                return previous->index;
            for (size_t i = 0; i < previous->link_count; ++i) {
                const ModuleCollider *linked = &world->modules[world->links[previous->first_link + i]];
                if (contains_position(linked, position, tolerance))
                    return linked->index;
            }
        }
        for (uint32_t i = 0; i < world->module_count; ++i) {
            const ModuleCollider *module = &world->modules[i];
            if (contains_position(module, position, tolerance))
                return module->index;
        }
    }
    return -1;
}

static const COLLISION_EXTENTS *player_extents(AvpPlayerKind kind)
{
    return &CollisionExtents[kind == AVP_PLAYER_PREDATOR ? CE_PREDATOR : CE_MARINE];
}

int32_t avp_player_eye_height(AvpPlayerKind kind, bool crouched)
{
    const COLLISION_EXTENTS *extents = player_extents(kind);
    return crouched ? extents->CrouchingTop : extents->StandingTop;
}

static bool bounds_overlap(const Bounds *a, const Bounds *b)
{
    for (unsigned i = 0; i < 3; ++i) {
        if (a->high[i] < b->low[i] || b->high[i] < a->low[i])
            return false;
    }
    return true;
}

static void bounds_expand(Bounds *bounds, const int32_t p[3])
{
    for (unsigned i = 0; i < 3; ++i) {
        if (p[i] < bounds->low[i])
            bounds->low[i] = p[i];
        if (p[i] > bounds->high[i])
            bounds->high[i] = p[i];
    }
}

bool avp_collision_pose(AvpCollisionWorld *world, int32_t module_id, const int32_t (*positions)[3])
{
    uint32_t slot = module_slot(world, module_id);
    if (slot == world->module_count || world->modules[slot].mesh == NULL)
        return false;
    ModuleCollider *module = &world->modules[slot];
    const RifMesh *mesh = module->mesh;
    const int32_t (*points)[3] = positions != NULL ? positions : mesh->positions;
    Bounds bounds;
    for (uint32_t i = 0; i < mesh->vertices; ++i) {
        int32_t point[3];
        for (unsigned axis = 0; axis < 3; ++axis) {
            int64_t value = (int64_t)points[i][axis] + module->origin[axis];
            if (value < -MAX_WORLD_COORDINATE || value > MAX_WORLD_COORDINATE)
                return false;
            point[axis] = (int32_t)value;
        }
        if (i == 0)
            bounds = (Bounds){ .low = {point[0], point[1], point[2]},
                               .high = {point[0], point[1], point[2]} };
        else
            bounds_expand(&bounds, point);
    }
    module->pose = positions;
    module->bounds = bounds;
    bounds_expand(&module->motion_volume, bounds.low);
    bounds_expand(&module->motion_volume, bounds.high);
    return true;
}

static const int32_t *polygon_point(const ModuleCollider *module, uint16_t index)
{
    return module->pose != NULL ? module->pose[index] : module->mesh->positions[index];
}

static VECTORCH polygon_normal(const RifMesh *mesh, const RifPolygon *polygon, VECTORCH points[4])
{
    if (mesh->normals != NULL && polygon->normal_index >= 0 &&
        (uint32_t)polygon->normal_index < mesh->normals->polygon_count) {
        const float *n = mesh->normals->polygons[polygon->normal_index];
        if (fabsf(n[0]) <= 1.01f && fabsf(n[1]) <= 1.01f && fabsf(n[2]) <= 1.01f) {
            VECTORCH fixed = { (int)(n[0] * ONE_FIXED), (int)(n[1] * ONE_FIXED), (int)(n[2] * ONE_FIXED) };
            if (fixed.vx != 0 || fixed.vy != 0 || fixed.vz != 0)
                return fixed;
        }
    }
    VECTORCH normal;
    MakeNormal(&points[0], &points[1], &points[2], &normal);
    return normal;
}

static bool collect_candidates(AvpCollisionWorld *world, const Bounds *swept, VECTORCH *direction)
{
    world->candidate_count = 0;
    for (uint32_t m = 0; m < world->module_count; ++m) {
        const ModuleCollider *module = &world->modules[m];
        if (module->mesh == NULL || !bounds_overlap(swept, &module->bounds))
            continue;
        const RifMesh *mesh = module->mesh;
        const Bounds *blocks = module->pose == NULL ? module->blocks : NULL;
        Bounds local = {0};
        if (blocks != NULL) {
            for (unsigned axis = 0; axis < 3; ++axis) {
                int32_t low = swept->low[axis] > module->bounds.low[axis] ? swept->low[axis] : module->bounds.low[axis];
                int32_t high = swept->high[axis] < module->bounds.high[axis] ? swept->high[axis] : module->bounds.high[axis];
                local.low[axis] = low - module->origin[axis];
                local.high[axis] = high - module->origin[axis];
            }
        }
        for (uint32_t i = 0; i < mesh->polygon_count;) {
            if (blocks != NULL && i % POLYGONS_PER_BLOCK == 0 &&
                !bounds_overlap(&local, &blocks[i / POLYGONS_PER_BLOCK])) {
                i += POLYGONS_PER_BLOCK;
                continue;
            }
            const RifPolygon *polygon = &mesh->polygons[i++];
            struct ColPolyTag candidate = { .NumberOfVertices = polygon->corners };
            Bounds bounds = {0};
            for (unsigned j = 0; j < polygon->corners; ++j) {
                const int32_t *local = polygon_point(module, polygon->indices[j]);
                int32_t point[3] = { local[0] + module->origin[0], local[1] + module->origin[1],
                                     local[2] + module->origin[2] };
                candidate.PolyPoint[j] = (VECTORCH){ point[0], point[1], point[2] };
                if (j == 0)
                    bounds = (Bounds){ .low = { point[0], point[1], point[2] },
                                       .high = { point[0], point[1], point[2] } };
                else
                    bounds_expand(&bounds, point);
            }
            if (!bounds_overlap(swept, &bounds))
                continue;
            candidate.PolyNormal = polygon_normal(mesh, polygon, candidate.PolyPoint);
            int facing = direction != NULL ? DotProduct(direction, &candidate.PolyNormal) : -1;
            if (facing == 0 || (facing > 0 && (polygon->flags & iflag_no_bfc) == 0))
                continue;
            if (facing > 0) {
                candidate.PolyNormal.vx = -candidate.PolyNormal.vx;
                candidate.PolyNormal.vy = -candidate.PolyNormal.vy;
                candidate.PolyNormal.vz = -candidate.PolyNormal.vz;
                for (unsigned j = 0; j < polygon->corners / 2; ++j) {
                    unsigned opposite = polygon->corners - 1 - j;
                    VECTORCH point = candidate.PolyPoint[j];
                    candidate.PolyPoint[j] = candidate.PolyPoint[opposite];
                    candidate.PolyPoint[opposite] = point;
                }
            }
            if (world->candidate_count == world->capacity)
                return false;
            world->candidates[world->candidate_count++] = candidate;
        }
    }
    return true;
}

static Bounds actor_bounds(const int32_t position[3], const COLLISION_EXTENTS *extents, bool crouched)
{
    int radius = extents->CollisionRadius;
    int top = crouched ? extents->CrouchingTop : extents->StandingTop;
    return (Bounds){ .low = { position[0] - radius, position[1] + top, position[2] - radius },
                     .high = { position[0] + radius, position[1] + extents->Bottom, position[2] + radius } };
}

bool avp_collision_door_occupied(const AvpCollisionWorld *world, int32_t module_id,
                                 const int32_t feet[3], AvpPlayerKind kind, bool crouched)
{
    uint32_t slot = module_slot(world, module_id);
    Bounds box = actor_bounds(feet, player_extents(kind), crouched);
    return slot < world->module_count && bounds_overlap(&box, &world->modules[slot].motion_volume);
}

static double dot3(const double a[3], const double b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void cross3(double out[3], const double a[3], const double b[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static double ray_hits_triangle(const double direction[3], const double a[3],
                                const double b[3], const double c[3], double limit)
{
    double u[3], v[3], offset[3], cross[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        u[axis] = b[axis] - a[axis];
        v[axis] = c[axis] - a[axis];
        offset[axis] = -a[axis];
    }
    cross3(cross, direction, v);
    double determinant = dot3(u, cross);
    if (determinant == 0)
        return limit;
    double first = dot3(offset, cross) / determinant;
    if (first < 0 || first > 1)
        return limit;
    cross3(cross, offset, u);
    double second = dot3(direction, cross) / determinant;
    if (second < 0 || first + second > 1)
        return limit;
    double fraction = dot3(v, cross) / determinant;
    return fraction > 0 && fraction < limit ? fraction : limit;
}

static double ray_bounds_entry(const double from[3], const double direction[3], const int32_t low[3],
                                const int32_t high[3], double limit)
{
    double first = 0, last = limit;
    for (unsigned axis = 0; axis < 3; ++axis) {
        if (direction[axis] == 0) {
            if (from[axis] < low[axis] || from[axis] > high[axis])
                return limit;
            continue;
        }
        double entry = (low[axis] - from[axis]) / direction[axis];
        double exit = (high[axis] - from[axis]) / direction[axis];
        first = fmax(first, fmin(entry, exit));
        last = fmin(last, fmax(entry, exit));
        if (first > last)
            return limit;
    }
    return first;
}

double avp_collision_trace_alien(const int32_t position[3], const double from[3],
                                 const double direction[3], double limit)
{
    Bounds box = actor_bounds(position, &CollisionExtents[CE_ALIEN], false);
    return ray_bounds_entry(from, direction, box.low, box.high, limit);
}

static bool overlaps_ray_segment(const Bounds *bounds, const double low[3], const double high[3])
{
    for (unsigned axis = 0; axis < 3; ++axis) {
        if (bounds->high[axis] < low[axis] || bounds->low[axis] > high[axis])
            return false;
    }
    return true;
}

static double trace_mesh(const RifMesh *mesh, const int32_t (*pose)[3], const Bounds *blocks,
                          const double from[3], const double direction[3], double limit)
{
    if (pose == NULL && ray_bounds_entry(from, direction, mesh->minimum, mesh->maximum, limit) == limit)
        return limit;
    double low[3], high[3];
    if (blocks != NULL) {
        for (unsigned axis = 0; axis < 3; ++axis) {
            double end = from[axis] + direction[axis] * limit;
            /* Keep boundary triangles for the exact test, even after rounding the ray endpoint. */
            low[axis] = fmin(from[axis], end) - 1;
            high[axis] = fmax(from[axis], end) + 1;
        }
    }
    const int32_t (*positions)[3] = pose != NULL ? pose : mesh->positions;
    for (uint32_t i = 0; i < mesh->polygon_count;) {
        if (blocks != NULL && i % POLYGONS_PER_BLOCK == 0 &&
            !overlaps_ray_segment(&blocks[i / POLYGONS_PER_BLOCK], low, high)) {
            i += POLYGONS_PER_BLOCK;
            continue;
        }
        const RifPolygon *polygon = &mesh->polygons[i++];
        double points[4][3];
        for (unsigned corner = 0; corner < polygon->corners; ++corner) {
            const int32_t *point = positions[polygon->indices[corner]];
            for (unsigned axis = 0; axis < 3; ++axis)
                points[corner][axis] = (double)point[axis] - from[axis];
        }
        for (unsigned corner = 2; corner < polygon->corners; ++corner)
            limit = ray_hits_triangle(direction, points[0], points[corner - 1], points[corner], limit);
    }
    return limit;
}

double avp_collision_trace_mesh(const RifMesh *mesh, const int32_t (*pose)[3], const double from[3],
                                const double direction[3], double limit)
{
    return trace_mesh(mesh, pose, NULL, from, direction, limit);
}

double avp_collision_trace_world(const AvpCollisionWorld *world, const double from[3],
                                 const double direction[3], double limit)
{
    for (uint32_t m = 0; m < world->module_count; ++m) {
        const ModuleCollider *module = &world->modules[m];
        if (module->mesh == NULL || ray_bounds_entry(from, direction, module->bounds.low,
                                                       module->bounds.high, limit) == limit)
            continue;
        double local[3];
        for (unsigned axis = 0; axis < 3; ++axis)
            local[axis] = from[axis] - module->origin[axis];
        const Bounds *blocks = module->pose == NULL ? module->blocks : NULL;
        limit = trace_mesh(module->mesh, module->pose, blocks, local, direction, limit);
    }
    return limit;
}

bool avp_collision_visible(const AvpCollisionWorld *world, const int32_t from[3], const int32_t target[3])
{
    double origin[3], direction[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        origin[axis] = from[axis];
        direction[axis] = (double)target[axis] - from[axis];
    }
    return avp_collision_trace_world(world, origin, direction, 1.0) == 1.0;
}

static VECTORCH scale_vector(VECTORCH v, int scale)
{
    return (VECTORCH){ MUL_FIXED(v.vx, scale), MUL_FIXED(v.vy, scale), MUL_FIXED(v.vz, scale) };
}

static struct ColPolyTag *interference_at(AvpCollisionWorld *world, const Bounds *box,
                                          VECTORCH displacement, int fraction)
{
    VECTORCH offset = scale_vector(displacement, fraction);
    VECTORCH vertices[8] = {
        [0] = { box->high[0] + offset.vx, box->high[1] + offset.vy, box->high[2] + offset.vz },
        [7] = { box->low[0] + offset.vx, box->low[1] + offset.vy, box->low[2] + offset.vz }
    };
    for (uint32_t i = 0; i < world->candidate_count; ++i) {
        if (DoesPolygonIntersectNRBB(&world->candidates[i], vertices))
            return &world->candidates[i];
    }
    return NULL;
}

bool avp_collision_can_stand(AvpCollisionWorld *world, const int32_t feet[3], AvpPlayerKind kind)
{
    for (unsigned axis = 0; axis < 3; ++axis) {
        if (feet[axis] < -MAX_WORLD_COORDINATE || feet[axis] > MAX_WORLD_COORDINATE)
            return false;
    }
    /* Query only the extra volume above the crouched box. */
    const COLLISION_EXTENTS *extents = player_extents(kind);
    Bounds headroom = actor_bounds(feet, extents, false);
    headroom.high[1] = feet[1] + extents->CrouchingTop - 1;
    return collect_candidates(world, &headroom, NULL) &&
           interference_at(world, &headroom, (VECTORCH){0, 0, 0}, 0) == NULL;
}

static unsigned move_actor(AvpCollisionWorld *world, int32_t position[3], const int32_t displacement[3],
                            const COLLISION_EXTENTS *extents, bool crouched)
{
    for (unsigned i = 0; i < 3; ++i) {
        int64_t target = (int64_t)position[i] + displacement[i];
        if (position[i] < -MAX_WORLD_COORDINATE || position[i] > MAX_WORLD_COORDINATE ||
            target < -MAX_WORLD_COORDINATE || target > MAX_WORLD_COORDINATE)
            return AVP_COLLISION_LIMIT;
    }
    VECTORCH remaining = { displacement[0], displacement[1], displacement[2] };
    unsigned contact = AVP_COLLISION_NONE;
    unsigned impacts = 0;
    int max_step = extents->CollisionRadius * 2;
    for (unsigned substep = 0; substep < MAX_SUBSTEPS; ++substep) {
        int distance = Magnitude(&remaining);
        if (distance == 0)
            return contact;
        int end = distance > max_step ? DIV_FIXED(max_step, distance) : ONE_FIXED;
        if (end == 0)
            return contact | AVP_COLLISION_LIMIT;

        Bounds box = actor_bounds(position, extents, crouched);
        Bounds swept = box;
        VECTORCH step = scale_vector(remaining, end);
        const int32_t target[] = { position[0] + step.vx, position[1] + step.vy, position[2] + step.vz };
        Bounds moved = actor_bounds(target, extents, crouched);
        bounds_expand(&swept, moved.low);
        bounds_expand(&swept, moved.high);
        VECTORCH direction = remaining;
        Normalise(&direction);
        if (!collect_candidates(world, &swept, &direction))
            return contact | AVP_COLLISION_LIMIT;

        struct ColPolyTag *obstacle = interference_at(world, &box, remaining, end);
        int safe = end;
        if (obstacle != NULL) {
            safe = 0;
            int blocked = end;
            /* Match the original MoveObject search for the last clear displacement. */
            while (MUL_FIXED(blocked - safe, distance) > 16) {
                int test = (safe + blocked) / 2;
                struct ColPolyTag *hit = interference_at(world, &box, remaining, test);
                if (hit != NULL) {
                    blocked = test;
                    obstacle = hit;
                } else {
                    safe = test;
                }
            }
        }
        VECTORCH offset = scale_vector(remaining, safe);
        position[0] += offset.vx;
        position[1] += offset.vy;
        position[2] += offset.vz;
        remaining.vx -= offset.vx;
        remaining.vy -= offset.vy;
        remaining.vz -= offset.vz;
        if (obstacle != NULL) {
            VECTORCH normal = obstacle->PolyNormal;
            contact |= normal.vy < -FLOOR_THRESHOLD ? AVP_COLLISION_FLOOR :
                       normal.vy > FLOOR_THRESHOLD ? AVP_COLLISION_CEILING : AVP_COLLISION_WALL;
            if (normal.vy < -NEARLY_FLAT_FLOOR_THRESHOLD)
                contact |= AVP_COLLISION_FLAT_FLOOR;
            int inward = DotProduct(&remaining, &normal);
            if (inward < 0) {
                VECTORCH rejected = scale_vector(normal, inward);
                remaining.vx -= rejected.vx;
                remaining.vy -= rejected.vy;
                remaining.vz -= rejected.vz;
            }
            if (++impacts == MAX_CONTACTS)
                return contact;
        }
    }
    return contact | AVP_COLLISION_LIMIT;
}

unsigned avp_collision_move_player(AvpCollisionWorld *world, int32_t position[3],
                                    const int32_t displacement[3], AvpPlayerKind kind, bool crouched)
{
    return move_actor(world, position, displacement, player_extents(kind), crouched);
}

unsigned avp_collision_move_alien(AvpCollisionWorld *world, int32_t position[3], const int32_t displacement[3])
{
    return move_actor(world, position, displacement, &CollisionExtents[CE_ALIEN], false);
}
