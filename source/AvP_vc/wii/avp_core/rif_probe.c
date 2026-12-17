#include "rif_probe.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "asset_bytes.h"
#include "rif_material.h"
#include "rif_hierarchy.h"
#include "rif_topology.h"
#include "rif_mesh_set.h"
#include "../../3dc/win95/huffman.hpp"

enum {
    RIF_HEADER_SIZE = 12,
    HUFFMAN_SYMBOLS = 256,
    HUFFMAN_TABLE_SIZE = 1 << MAX_DEPTH,
    HUFFMAN_HEADER_SIZE = AVP_RIF_ID_SIZE + 4 * (2 + MAX_DEPTH) + HUFFMAN_SYMBOLS,
    HUFFMAN_BITS_MASK = 15
};

typedef struct {
    uint16_t table[HUFFMAN_TABLE_SIZE];
    unsigned char buffer[4096];
    size_t next;
    size_t end;
    uint32_t packed_remaining;
    uint32_t bits;
    unsigned bit_count;
} RifHuffman;

typedef struct {
    FILE *stream;
    RifHuffman *decoder;
    bool io_error;
    bool no_memory;
} RifInput;

static bool build_huffman_table(RifHuffman *decoder, const unsigned char *counts)
{
    const unsigned char *symbols = counts + 4 * MAX_DEPTH;
    unsigned code = 0;
    unsigned assigned = 0;

    for (unsigned width = 1; width <= MAX_DEPTH; ++width) {
        uint32_t count = avp_read_le32(counts + 4 * (width - 1));
        unsigned limit = 1u << width;
        code <<= 1;
        if (count > limit - code || count > HUFFMAN_SYMBOLS + 1 - assigned)
            return false;

        for (uint32_t i = 0; i < count; ++i, ++code, ++assigned) {
            unsigned reversed = 0;
            for (unsigned bit = 0; bit < width; ++bit)
                reversed = (reversed << 1) | ((code >> bit) & 1u);

            /* The original encoder emits low bits first and omits its last
               code's symbol from the 256-byte assignment table. */
            unsigned symbol = assigned < HUFFMAN_SYMBOLS
                            ? symbols[HUFFMAN_SYMBOLS - 1 - assigned]
                            : HUFFMAN_SYMBOLS;
            uint16_t entry = (uint16_t)((symbol << 4) | width);
            for (unsigned slot = reversed; slot < HUFFMAN_TABLE_SIZE; slot += limit)
                decoder->table[slot] = entry;
        }
    }

    return code == HUFFMAN_TABLE_SIZE && assigned == HUFFMAN_SYMBOLS + 1;
}

static bool refill_huffman(FILE *stream, RifHuffman *decoder)
{
    size_t size = sizeof decoder->buffer;
    if (size > decoder->packed_remaining)
        size = decoder->packed_remaining;

    if (size == 0 || fread(decoder->buffer, 1, size, stream) != size)
        return false;

    decoder->next = 0;
    decoder->end = size;
    decoder->packed_remaining -= (uint32_t)size;
    return true;
}

static bool read_huffman(FILE *stream, RifHuffman *decoder,
                         unsigned char *dest, uint32_t size)
{
    while (size-- != 0) {
        while (decoder->bit_count < MAX_DEPTH) {
            if (decoder->next == decoder->end && !refill_huffman(stream, decoder))
                break;
            /* The original packs bytes into little-endian 32-bit words. */
            decoder->bits |= (uint32_t)decoder->buffer[decoder->next++] << decoder->bit_count;
            decoder->bit_count += 8;
        }

        uint16_t entry = decoder->table[decoder->bits & (HUFFMAN_TABLE_SIZE - 1)];
        unsigned width = entry & HUFFMAN_BITS_MASK;
        unsigned symbol = entry >> 4;
        if (width > decoder->bit_count || symbol == HUFFMAN_SYMBOLS)
            return false;

        if (dest != NULL)
            *dest++ = (unsigned char)symbol;
        decoder->bits >>= width;
        decoder->bit_count -= width;
    }

    return true;
}

static bool read_bytes(RifInput *input, unsigned char *dest, uint32_t size)
{
    if (input->decoder != NULL)
        return read_huffman(input->stream, input->decoder, dest, size);
    if (dest != NULL)
        return fread(dest, 1, size, input->stream) == size;
    if (fseek(input->stream, (long)size, SEEK_CUR) != 0) {
        input->io_error = true;
        return false;
    }
    return true;
}

static bool read_vertices(RifInput *input, RifGeometry *geometry, uint32_t size,
                          int32_t (*positions)[3])
{
    enum { VERTEX_BYTES = 12, BATCH_VERTICES = 64 };
    unsigned char buffer[VERTEX_BYTES * BATCH_VERTICES];
    if (size % VERTEX_BYTES != 0)
        return false;

    while (size != 0) {
        uint32_t bytes = size < sizeof buffer ? size : sizeof buffer;
        if (!read_bytes(input, buffer, bytes))
            return false;

        for (uint32_t i = 0; i < bytes; i += VERTEX_BYTES) {
            for (unsigned axis = 0; axis < 3; ++axis) {
                int32_t position = avp_read_le_i32(buffer + i + 4 * axis);
                if (positions != NULL)
                    (*positions)[axis] = position;
                if (geometry->vertices == 0 || position < geometry->minimum[axis])
                    geometry->minimum[axis] = position;
                if (geometry->vertices == 0 || position > geometry->maximum[axis])
                    geometry->maximum[axis] = position;
            }
            ++geometry->vertices;
            if (positions != NULL)
                ++positions;
        }
        size -= bytes;
    }
    return true;
}

typedef struct {
    RifMesh *mesh;
    RifMaterials *materials;
    RifNormals *normals;
    uint32_t vertex_count;
    uint32_t triangle_count;
    uint32_t polygon_count;
    uint32_t index_limit;
    unsigned vertex_blocks;
    bool fits;
    int32_t id;
    bool has_header;
} ShapeScan;

static bool read_polygons(RifInput *input, RifGeometry *geometry, uint32_t size,
                          ShapeScan *shape)
{
    enum { POLYGON_BYTES = 36, BATCH_POLYGONS = 16, INDEX_OFFSET = 16, INDEX_SLOTS = 5 };
    unsigned char buffer[POLYGON_BYTES * BATCH_POLYGONS];
    if (size % POLYGON_BYTES != 0)
        return false;

    geometry->polygons += size / POLYGON_BYTES;
    while (size != 0) {
        uint32_t bytes = size < sizeof buffer ? size : sizeof buffer;
        if (!read_bytes(input, buffer, bytes))
            return false;
        for (uint32_t offset = 0; offset < bytes; offset += POLYGON_BYTES) {
            uint32_t indices[INDEX_SLOTS - 1];
            unsigned count = 0;
            for (; count < INDEX_SLOTS; ++count) {
                uint32_t index = avp_read_le32(buffer + offset + INDEX_OFFSET + 4 * count);
                if (index == UINT32_MAX)
                    break;
                if (count == INDEX_SLOTS - 1 || index > INT32_MAX)
                    return false;
                indices[count] = index;
                if (index >= shape->index_limit)
                    shape->index_limit = index + 1;
            }
            if (!shape->fits)
                continue;
            if (count >= 3 && shape->index_limit <= UINT16_MAX + 1u &&
                shape->polygon_count < shape->mesh->triangle_capacity && shape->mesh->polygons != NULL) {
                RifPolygon *polygon = &shape->mesh->polygons[shape->polygon_count++];
                *polygon = (RifPolygon){ .normal_index = avp_read_le_i32(buffer + offset + 4),
                                         .flags = avp_read_le32(buffer + offset + 8),
                                         .corners = (uint8_t)count };
                for (unsigned i = 0; i < count; ++i)
                    polygon->indices[i] = (uint16_t)indices[i];
            }
            for (unsigned i = 2; i < count; ++i) {
                if (shape->triangle_count == shape->mesh->triangle_capacity ||
                    (shape->materials != NULL && shape->triangle_count == RIF_MATERIAL_TRIANGLES) ||
                    shape->index_limit > UINT16_MAX + 1u) {
                    shape->fits = false;
                    break;
                }
                uint32_t slot = shape->triangle_count++;
                uint16_t *triangle = shape->mesh->triangles[slot];
                triangle[0] = (uint16_t)indices[0];
                triangle[1] = (uint16_t)indices[i - 1];
                triangle[2] = (uint16_t)indices[i];
                if (shape->materials != NULL) {
                    RifTriangleMaterial *material = &shape->materials->triangles[slot];
                    *material = avp_rif_triangle_material(
                        avp_read_le32(buffer + offset), avp_read_le32(buffer + offset + 8),
                        avp_read_le32(buffer + offset + 12), i);
                    material->normal_index = avp_read_le_i32(buffer + offset + 4);
                }
            }
        }
        size -= bytes;
    }
    return true;
}

static bool read_normals(RifInput *input, uint32_t size, uint32_t *total, float (*normals)[3],
                         uint32_t *captured)
{
    enum { NORMAL_BYTES = 12, BATCH_NORMALS = 32 };
    if (size % NORMAL_BYTES != 0)
        return false;
    *total += size / NORMAL_BYTES;
    uint32_t index = 0;
    unsigned char buffer[NORMAL_BYTES * BATCH_NORMALS];
    while (size != 0) {
        uint32_t bytes = size < sizeof buffer ? size : sizeof buffer;
        if (!read_bytes(input, buffer, bytes))
            return false;
        for (uint32_t offset = 0; offset < bytes; offset += NORMAL_BYTES, ++index) {
            for (unsigned axis = 0; axis < 3; ++axis) {
                float component = avp_read_le_f32(buffer + offset + 4 * axis);
                if (!isfinite(component))
                    return false;
                if (normals != NULL && index < RIF_PREVIEW_NORMALS)
                    normals[index][axis] = component;
            }
        }
        size -= bytes;
    }
    if (captured != NULL)
        *captured = index <= RIF_PREVIEW_NORMALS ? index : 0;
    return true;
}

static bool scan_uv_groups(RifInput *input, uint32_t remaining, RifMaterials *materials)
{
    unsigned char fields[4];
    if (remaining < sizeof fields || !read_bytes(input, fields, sizeof fields))
        return false;
    uint32_t count = avp_read_le32(fields);
    remaining -= sizeof fields;
    if (count > remaining / sizeof fields)
        return false;
    if (materials != NULL)
        materials->uv_count = count < RIF_MATERIAL_UV_GROUPS ? count : RIF_MATERIAL_UV_GROUPS;
    for (uint32_t i = 0; i < count; ++i) {
        if (remaining < sizeof fields || !read_bytes(input, fields, sizeof fields))
            return false;
        uint32_t corners = avp_read_le32(fields);
        remaining -= sizeof fields;
        if (corners > 4 || corners > remaining / 8)
            return false;
        uint32_t bytes = corners * 8;
        unsigned char coords[32];
        if (!read_bytes(input, coords, bytes))
            return false;
        if (materials != NULL && i < materials->uv_count) {
            RifUVGroup *group = &materials->uvs[i];
            group->corners = (uint8_t)corners;
            for (uint32_t j = 0; j < corners; ++j) {
                group->values[j][0] = avp_read_le_f32(coords + 8 * j);
                group->values[j][1] = avp_read_le_f32(coords + 8 * j + 4);
            }
        }
        remaining -= bytes;
    }
    return remaining == 0;
}

static bool scan_texture_names(RifInput *input, uint32_t remaining, bool indexed,
                                RifTextureName *names, uint32_t *stored_count)
{
    unsigned char fields[20];
    if (remaining < 4 || !read_bytes(input, fields, 4))
        return false;
    uint32_t count = avp_read_le32(fields);
    if (indexed)
        count &= 0xffff;
    remaining -= 4;
    uint32_t entry_prefix = indexed ? sizeof fields : 0;
    if (count > remaining / (entry_prefix + 1))
        return false;
    if (stored_count != NULL)
        *stored_count = count < RIF_MATERIAL_NAMES ? count : RIF_MATERIAL_NAMES;
    for (uint32_t i = 0; i < count; ++i) {
        if (remaining <= entry_prefix || !read_bytes(input, fields, entry_prefix))
            return false;
        remaining -= entry_prefix;
        RifTextureName *name = names != NULL && i < *stored_count ? &names[i] : NULL;
        if (name != NULL) {
            name->flags = indexed ? avp_read_le32(fields) : 0;
            name->index = indexed ? avp_read_le32(fields + 4) : i;
        }

        uint32_t length = 0;
        unsigned char byte;
        do {
            if (remaining == 0 || !read_bytes(input, &byte, 1))
                return false;
            --remaining;
            if (name != NULL && length < sizeof name->path)
                name->path[length] = (char)byte;
            ++length;
        } while (byte != 0);
        if (name != NULL && length > sizeof name->path)
            name->path[0] = '\0';
        uint32_t padding = indexed ? (4 - length % 4) % 4 : 0;
        if (padding > remaining || !read_bytes(input, NULL, padding))
            return false;
        remaining -= padding;
    }
    return remaining <= (indexed ? 0u : 3u) && read_bytes(input, NULL, remaining);
}

static bool scan_name(RifInput *input, uint32_t remaining, char *name, size_t capacity);

enum {
    HIERARCHY_DEPTH_LIMIT = 64,
    HIERARCHY_MODELS_LIMIT = 128,
    HIERARCHY_SECTIONS_LIMIT = 2048,
    HIERARCHY_SEQUENCES_LIMIT = 4096,
    HIERARCHY_FRAMES_LIMIT = 32768,
    HIERARCHY_PLACEMENTS_LIMIT = 256
};

void avp_hierarchy_dispose(RifHierarchySet *set)
{
    if (set == NULL)
        return;
    free(set->models);
    free(set->sections);
    free(set->sequences);
    free(set->frames);
    free(set->placements);
    *set = (RifHierarchySet){0};
}

static void *reserve_hierarchy(RifInput *input, void *records, uint32_t *capacity, uint32_t required,
                               uint32_t limit, size_t element_size)
{
    if (required <= *capacity)
        return records;
    if (required <= limit) {
        uint32_t expanded = *capacity + *capacity / 2 + 8;
        uint32_t size = expanded > required ? expanded : required;
        if (size > limit)
            size = limit;
        void *replacement = realloc(records, size * element_size);
        if (replacement != NULL) {
            *capacity = size;
            return replacement;
        }
    }
    input->no_memory = true;
    return NULL;
}

static bool read_child(RifInput *input, uint32_t *remaining, unsigned char tag[RIF_HEADER_SIZE],
                        uint32_t *payload)
{
    if (*remaining < RIF_HEADER_SIZE || !read_bytes(input, tag, RIF_HEADER_SIZE))
        return false;
    uint32_t size = avp_read_le32(tag + AVP_RIF_ID_SIZE);
    if (size < RIF_HEADER_SIZE || size > *remaining)
        return false;
    *remaining -= size;
    *payload = size - RIF_HEADER_SIZE;
    return true;
}

static bool scan_section_name(RifInput *input, uint32_t payload, char name[RIF_OBJECT_NAME_BYTES])
{
    unsigned char header[4];
    if (payload < 8 || !read_bytes(input, header, sizeof header))
        return false;
    uint32_t extra = avp_read_le32(header);
    if (extra > (payload - 8) / 4 || !read_bytes(input, NULL, extra * 4))
        return false;
    return scan_name(input, payload - 4 - extra * 4, name, RIF_OBJECT_NAME_BYTES);
}

static bool scan_hierarchy_sequences(RifInput *input, uint32_t remaining, RifHierarchySet *set,
                                      RifHierarchySection *section)
{
    enum { FRAME_BYTES = 36 };
    unsigned char count[4];
    if (remaining < sizeof count || !read_bytes(input, count, sizeof count))
        return false;
    remaining -= sizeof count;
    uint32_t count_sequences = avp_read_le32(count);
    if (count_sequences > remaining / 16)
        return false;
    section->first_sequence = set->sequence_count;
    section->sequence_count = count_sequences;
    if (count_sequences == 0)
        return remaining == 0;
    RifHierarchySequence *sequences = reserve_hierarchy(input, set->sequences, &set->sequence_capacity,
                                                        set->sequence_count + count_sequences,
                                                        HIERARCHY_SEQUENCES_LIMIT, sizeof *sequences);
    if (sequences == NULL)
        return false;
    set->sequences = sequences;
    for (uint32_t i = 0; i < count_sequences; ++i) {
        unsigned char header[16];
        if (remaining < sizeof header || !read_bytes(input, header, sizeof header))
            return false;
        remaining -= sizeof header;
        uint32_t frames = avp_read_le32(header);
        if (frames > remaining / FRAME_BYTES)
            return false;
        RifHierarchySequence *sequence = &sequences[set->sequence_count++];
        *sequence = (RifHierarchySequence){
            .number = avp_read_le_i32(header + 4), .sub_number = avp_read_le_i32(header + 8),
            .milliseconds = avp_read_le32(header + 12), .first_frame = set->frame_count, .frame_count = frames
        };
        if (frames == 0)
            continue;
        RifHierarchyFrame *records = reserve_hierarchy(input, set->frames, &set->frame_capacity,
                                                       set->frame_count + frames, HIERARCHY_FRAMES_LIMIT,
                                                       sizeof *records);
        if (records == NULL)
            return false;
        set->frames = records;
        uint32_t previous = 0;
        for (uint32_t j = 0; j < frames; ++j) {
            unsigned char frame[FRAME_BYTES];
            if (!read_bytes(input, frame, sizeof frame))
                return false;
            RifHierarchyFrame *record = &records[set->frame_count++];
            for (unsigned axis = 0; axis < 4; ++axis) {
                record->orientation[axis] = avp_read_le_f32(frame + 4 * axis);
                if (!isfinite(record->orientation[axis]))
                    return false;
            }
            for (unsigned axis = 0; axis < 3; ++axis)
                record->offset[axis] = avp_read_le_i32(frame + 16 + 4 * axis);
            record->time = avp_read_le32(frame + 28);
            record->flags = avp_read_le32(frame + 32);
            sequence->delta |= (record->flags & UINT32_C(0x80000000)) != 0;
            if (record->time > 65536 || record->time < previous)
                return false;
            previous = record->time;
        }
        remaining -= frames * FRAME_BYTES;
    }
    return remaining == 0;
}

static bool scan_hierarchy_section(RifInput *input, uint32_t remaining, RifHierarchySet *set,
                                    int32_t parent, unsigned depth)
{
    if (depth == HIERARCHY_DEPTH_LIMIT)
        return false;
    RifHierarchySection *sections = reserve_hierarchy(input, set->sections, &set->section_capacity,
                                                       set->section_count + 1, HIERARCHY_SECTIONS_LIMIT,
                                                       sizeof *sections);
    if (sections == NULL)
        return false;
    set->sections = sections;
    uint32_t index = set->section_count++;
    RifHierarchySection section = { .parent = parent, .object_index = -1, .shape_id = -1 };
    bool has_name = false;
    bool has_sequences = false;
    while (remaining != 0) {
        unsigned char child[RIF_HEADER_SIZE];
        uint32_t payload;
        if (!read_child(input, &remaining, child, &payload))
            return false;
        if (memcmp(child, "OBJCHIER", AVP_RIF_ID_SIZE) == 0) {
            if (!scan_hierarchy_section(input, payload, set, (int32_t)index, depth + 1))
                return false;
        } else if (memcmp(child, "OBJHIERD", AVP_RIF_ID_SIZE) == 0 && !has_name) {
            if (!scan_section_name(input, payload, section.name))
                return false;
            has_name = true;
        } else if (memcmp(child, "OBANALLS", AVP_RIF_ID_SIZE) == 0 && !has_sequences) {
            if (!scan_hierarchy_sequences(input, payload, set, &section))
                return false;
            has_sequences = true;
        } else {
            if (memcmp(child, "OBANSEQS", AVP_RIF_ID_SIZE) == 0)
                section.legacy_sequences = true;
            if (!read_bytes(input, NULL, payload))
                return false;
        }
    }
    set->sections[index] = section;
    return has_name;
}

static bool scan_hierarchy_model(RifInput *input, uint32_t remaining, RifHierarchySet *set)
{
    RifHierarchyModel model = { .name = "Template", .first_section = set->section_count };
    bool has_name = false;
    while (remaining != 0) {
        unsigned char child[RIF_HEADER_SIZE];
        uint32_t payload;
        if (!read_child(input, &remaining, child, &payload))
            return false;
        if (memcmp(child, "OBJCHIER", AVP_RIF_ID_SIZE) == 0) {
            if (!scan_hierarchy_section(input, payload, set, -1, 0))
                return false;
        } else if (memcmp(child, "OBHIERNM", AVP_RIF_ID_SIZE) == 0 && !has_name) {
            if (!scan_name(input, payload, model.name, sizeof model.name))
                return false;
            has_name = true;
        } else if (!read_bytes(input, NULL, payload)) {
            return false;
        }
    }
    model.section_count = set->section_count - model.first_section;
    RifHierarchyModel *models = reserve_hierarchy(input, set->models, &set->model_capacity,
                                                   set->model_count + 1, HIERARCHY_MODELS_LIMIT, sizeof *models);
    if (models == NULL)
        return false;
    set->models = models;
    models[set->model_count++] = model;
    return true;
}

static bool scan_hierarchy_placement_data(RifInput *input, uint32_t payload, RifHierarchyPlacement *placement)
{
    unsigned char fields[44], part[4];
    size_t used = 0;
    bool terminated = false;
    while (!terminated && payload >= sizeof fields + sizeof part) {
        if (!read_bytes(input, part, sizeof part))
            return false;
        payload -= sizeof part;
        if (used + sizeof part <= sizeof placement->name)
            memcpy(placement->name + used, part, sizeof part);
        used += sizeof part;
        terminated = memchr(part, '\0', sizeof part) != NULL;
    }
    if (!terminated || !read_bytes(input, fields, sizeof fields))
        return false;
    if (used > sizeof placement->name)
        placement->name[0] = '\0';
    placement->library_index = avp_read_le_i32(fields);
    for (unsigned axis = 0; axis < 3; ++axis)
        placement->position[axis] = avp_read_le_i32(fields + 4 + 4 * axis);
    for (unsigned axis = 0; axis < 4; ++axis) {
        placement->orientation[axis] = avp_read_le_f32(fields + 16 + 4 * axis);
        if (!isfinite(placement->orientation[axis]))
            return false;
    }
    placement->id = (RifObjectId){avp_read_le32(fields + 32), avp_read_le32(fields + 36)};
    uint32_t extra = avp_read_le32(fields + 40);
    return (uint64_t)extra * 4 == payload - sizeof fields && read_bytes(input, NULL, extra * 4);
}

static bool scan_hierarchy_placement(RifInput *input, uint32_t remaining, RifHierarchySet *set)
{
    RifHierarchyPlacement placement = {0};
    bool found = false;
    while (remaining != 0) {
        unsigned char child[RIF_HEADER_SIZE];
        uint32_t payload;
        if (!read_child(input, &remaining, child, &payload))
            return false;
        if (memcmp(child, "PLACHIDT", AVP_RIF_ID_SIZE) == 0 && !found) {
            if (!scan_hierarchy_placement_data(input, payload, &placement))
                return false;
            found = true;
        } else if (!read_bytes(input, NULL, payload)) {
            return false;
        }
    }
    if (!found)
        return false;
    RifHierarchyPlacement *placements = reserve_hierarchy(input, set->placements, &set->placement_capacity,
                                                            set->placement_count + 1,
                                                            HIERARCHY_PLACEMENTS_LIMIT, sizeof *placements);
    if (placements == NULL)
        return false;
    set->placements = placements;
    placements[set->placement_count++] = placement;
    return true;
}

static bool scan_virtual_volume(RifInput *input, uint32_t remaining, RifDeathVolumes *hazards)
{
    bool has_properties = false;
    bool has_strategy = false;
    RifStrategy strategy = {0};
    while (remaining != 0) {
        unsigned char child[RIF_HEADER_SIZE];
        if (remaining < sizeof child || !read_bytes(input, child, sizeof child))
            return false;
        uint32_t size = avp_read_le32(child + AVP_RIF_ID_SIZE);
        if (size < sizeof child || size > remaining)
            return false;
        uint32_t payload = size - sizeof child;
        if (!has_strategy && memcmp(child, "AVPSTRAT", AVP_RIF_ID_SIZE) == 0) {
            unsigned char prefix[RIF_STRATEGY_CAPTURE_BYTES];
            uint32_t take = payload < sizeof prefix ? payload : sizeof prefix;
            if (!read_bytes(input, prefix, take) || !read_bytes(input, NULL, payload - take))
                return false;
            if (take >= 12 && avp_read_le32(prefix + 8) == RIF_STRATEGY_DEATH_VOLUME &&
                !avp_rif_strategy_decode(&strategy, prefix, take, payload))
                return false;
            has_strategy = true;
        } else if (!has_properties && memcmp(child, "VOBJPROP", AVP_RIF_ID_SIZE) == 0 &&
                   payload >= 36 && (payload & 3u) == 0) {
            char name[RIF_OBJECT_NAME_BYTES];
            if (!read_bytes(input, NULL, 16) || !scan_name(input, payload - 32, name, sizeof name) ||
                !read_bytes(input, NULL, 16))
                return false;
            has_properties = true;
        } else if (!read_bytes(input, NULL, payload)) {
            return false;
        }
        remaining -= size;
    }
    if (has_properties && strategy.type == RIF_STRATEGY_DEATH_VOLUME) {
        if (hazards->count == RIF_DEATH_VOLUMES)
            ++hazards->omitted;
        else
            hazards->volumes[hazards->count++] = strategy.data.death_volume;
    }
    return true;
}

static bool scan_alien_spawn(RifInput *input, uint32_t payload, RifAlienSpawns *aliens)
{
    unsigned char fields[28];
    if (payload <= sizeof fields || !read_bytes(input, fields, sizeof fields))
        return false;
    enum { STANDARD_ALIEN = 1 };
    if (avp_read_le32(fields + 16) != STANDARD_ALIEN)
        return read_bytes(input, NULL, payload - sizeof fields);
    RifAlienSpawn spawn = { .orientation = avp_read_le32(fields + 12) & 4095,
                            .flags = avp_read_le32(fields + 20) };
    for (unsigned axis = 0; axis < 3; ++axis)
        spawn.position[axis] = avp_read_le_i32(fields + 4 * axis);
    if (!scan_name(input, payload - sizeof fields, spawn.name, sizeof spawn.name))
        return false;
    if (aliens->count == RIF_ALIEN_SPAWNS)
        ++aliens->omitted;
    else
        aliens->spawns[aliens->count++] = spawn;
    return true;
}

static bool scan_special_objects(RifInput *input, uint32_t remaining, RifProbe *probe,
                                 RifHierarchySet *hierarchies)
{
    RifPlayerStart *start = &probe->player_start;
    while (remaining != 0) {
        unsigned char child[RIF_HEADER_SIZE];
        if (remaining < sizeof child || !read_bytes(input, child, sizeof child))
            return false;
        uint32_t size = avp_read_le32(child + AVP_RIF_ID_SIZE);
        if (size < sizeof child || size > remaining)
            return false;
        uint32_t payload = size - sizeof child;
        if (memcmp(child, "AVPSTART", AVP_RIF_ID_SIZE) == 0) {
            unsigned char record[56];
            if (payload != sizeof record || !read_bytes(input, record, sizeof record))
                return false;
            if (!start->present) {
                for (unsigned i = 0; i < 3; ++i)
                    start->position[i] = avp_read_le_i32(record + 4 * i);
                for (unsigned row = 0; row < 3; ++row) {
                    for (unsigned col = 0; col < 3; ++col)
                        start->orientation[row][col] = avp_read_le_i32(record + 12 + 4 * (row * 3 + col));
                }
                start->module_id[0] = avp_read_le_i32(record + 48);
                start->module_id[1] = avp_read_le_i32(record + 52);
                start->present = true;
            }
        } else if (memcmp(child, "VIOBJECT", AVP_RIF_ID_SIZE) == 0) {
            if (!scan_virtual_volume(input, payload, &probe->hazards))
                return false;
        } else if (memcmp(child, "AVPGENER", AVP_RIF_ID_SIZE) == 0) {
            if (!scan_alien_spawn(input, payload, &probe->aliens))
                return false;
        } else if (hierarchies != NULL && memcmp(child, "PLACHIER", AVP_RIF_ID_SIZE) == 0) {
            if (!scan_hierarchy_placement(input, payload, hierarchies))
                return false;
        } else if (!read_bytes(input, NULL, payload)) {
            return false;
        }
        remaining -= size;
    }
    return true;
}

static bool scan_name(RifInput *input, uint32_t remaining, char *name, size_t capacity)
{
    size_t length = 0;
    while (remaining != 0) {
        unsigned char part[64];
        uint32_t bytes = remaining < sizeof part ? remaining : sizeof part;
        if (!read_bytes(input, part, bytes))
            return false;
        remaining -= bytes;
        const unsigned char *end = memchr(part, '\0', bytes);
        size_t portion = end != NULL ? (size_t)(end - part) + 1 : bytes;
        if (length <= capacity && portion <= capacity - length)
            memcpy(name + length, part, portion);
        length += portion;
        if (end != NULL) {
            if (length > capacity)
                name[0] = '\0';
            return read_bytes(input, NULL, remaining);
        }
    }
    return false;
}

static bool scan_resource_container(RifInput *input, uint32_t remaining, bool external,
                                    RifMaterials *materials, RifProbe *probe, RifHierarchySet *hierarchies)
{
    unsigned char child[RIF_HEADER_SIZE];
    const char *tag = external ? "BMPLSTST" : "BMPNAMES";
    while (remaining != 0) {
        if (remaining < sizeof child || !read_bytes(input, child, sizeof child))
            return false;
        uint32_t size = avp_read_le32(child + AVP_RIF_ID_SIZE);
        if (size < sizeof child || size > remaining)
            return false;
        uint32_t payload = size - sizeof child;
        if (memcmp(child, tag, AVP_RIF_ID_SIZE) == 0 && materials != NULL) {
            RifTextureName *names = external ? materials->external : materials->global;
            uint32_t *count = external ? &materials->external_count : &materials->global_count;
            if (!scan_texture_names(input, payload, true, names, count))
                return false;
            if (external)
                materials->has_external = true;
        } else if (probe != NULL && memcmp(child, "SPECLOBJ", AVP_RIF_ID_SIZE) == 0) {
            if (!scan_special_objects(input, payload, probe, hierarchies))
                return false;
        } else if (probe != NULL && probe->environment_name[0] == '\0' &&
                   memcmp(child, "RIFFNAME", AVP_RIF_ID_SIZE) == 0) {
            if (!scan_name(input, payload, probe->environment_name, sizeof probe->environment_name))
                return false;
        } else if (!read_bytes(input, NULL, payload)) {
            return false;
        }
        remaining -= size;
    }
    return true;
}

typedef struct {
    int32_t ids[128];
    size_t count;
    bool truncated;
} ShapeIds;

static void note_shape_id(ShapeIds *prior, RifMesh *mesh, int32_t id, bool selected)
{
    if (mesh == NULL || id < 0)
        return;
    if (selected) {
        mesh->ambiguous_id = prior->truncated;
        for (size_t i = 0; i < prior->count; ++i)
            mesh->ambiguous_id |= prior->ids[i] == id;
    } else if (mesh->triangle_count != 0) {
        mesh->ambiguous_id |= mesh->shape_id == id;
    } else if (prior->count < sizeof prior->ids / sizeof prior->ids[0]) {
        prior->ids[prior->count++] = id;
    } else {
        prior->truncated = true;
    }
}

typedef struct {
    int32_t id;
    uint32_t vertices;
    int32_t (*positions)[3];
    bool has_header;
    bool has_vertices;
} RifMorphPose;

static bool read_morph_pose(RifInput *input, uint32_t remaining, RifMorphPose *pose)
{
    while (remaining != 0) {
        unsigned char child[RIF_HEADER_SIZE];
        if (remaining < sizeof child || !read_bytes(input, child, sizeof child))
            return false;
        uint32_t size = avp_read_le32(child + AVP_RIF_ID_SIZE);
        if (size < sizeof child || size > remaining)
            return false;
        uint32_t payload = size - sizeof child;
        if (memcmp(child, "SUBSHPHD", AVP_RIF_ID_SIZE) == 0) {
            unsigned char header[44];
            if (pose->has_header || payload < sizeof header || !read_bytes(input, header, sizeof header) ||
                !read_bytes(input, NULL, payload - sizeof header))
                return false;
            pose->id = avp_read_le_i32(header + 4);
            pose->has_header = true;
        } else if (memcmp(child, "SHPRAWVT", AVP_RIF_ID_SIZE) == 0) {
            if (pose->has_vertices || payload % 12 != 0)
                return false;
            pose->vertices = payload / 12;
            pose->has_vertices = true;
            if (pose->positions != NULL && pose->vertices <= RIF_MORPH_VERTICES) {
                RifGeometry ignored = { 0 };
                if (!read_vertices(input, &ignored, payload, pose->positions))
                    return false;
            } else {
                pose->positions = NULL;
                if (!read_bytes(input, NULL, payload))
                    return false;
            }
        } else if (!read_bytes(input, NULL, payload)) {
            return false;
        }
        remaining -= size;
    }
    return true;
}

static bool read_morph(RifInput *input, uint32_t remaining, RifMorph *morph,
                       RifMorphPose poses[RIF_MORPH_SUBSHAPES], uint32_t *count, RifMorphScratch *scratch)
{
    bool has_frames = false;
    while (remaining != 0) {
        unsigned char child[RIF_HEADER_SIZE];
        if (remaining < sizeof child || !read_bytes(input, child, sizeof child))
            return false;
        uint32_t size = avp_read_le32(child + AVP_RIF_ID_SIZE);
        if (size < sizeof child || size > remaining)
            return false;
        uint32_t payload = size - sizeof child;
        if (memcmp(child, "FRMMORPH", AVP_RIF_ID_SIZE) == 0) {
            unsigned char header[12];
            if (has_frames || payload < sizeof header || !read_bytes(input, header, sizeof header))
                return false;
            has_frames = true;
            morph->flags = avp_read_le32(header);
            morph->speed = avp_read_le_i32(header + 4);
            morph->frames = avp_read_le32(header + 8);
            payload -= sizeof header;
            if (payload % 12 != 0 || morph->frames != payload / 12)
                return false;
            if (morph->frames != 0) {
                unsigned char frame[12];
                if (!read_bytes(input, frame, sizeof frame))
                    return false;
                morph->shape[0] = avp_read_le_i32(frame);
                morph->shape[1] = avp_read_le_i32(frame + 4);
                payload -= sizeof frame;
            }
            if (!read_bytes(input, NULL, payload))
                return false;
        } else if (memcmp(child, "SUBSHAPE", AVP_RIF_ID_SIZE) == 0 && *count < RIF_MORPH_SUBSHAPES) {
            RifMorphPose *pose = &poses[*count];
            *pose = (RifMorphPose){ .positions = scratch != NULL ? scratch->positions[*count] : NULL };
            ++*count;
            if (!read_morph_pose(input, payload, pose))
                return false;
        } else if (!read_bytes(input, NULL, payload)) {
            return false;
        }
        remaining -= size;
    }
    return true;
}

static void link_morph_poses(RifMesh *mesh, const RifMorphPose *poses, uint32_t count)
{
    if (mesh->morph.frames == 0)
        return;
    for (unsigned i = 0; i < 2; ++i) {
        int32_t id = mesh->morph.shape[i];
        if (id == -1) {
            mesh->morph.positions[i] = mesh->positions;
            continue;
        }
        const RifMorphPose *found = NULL;
        for (uint32_t j = 0; j < count; ++j) {
            if (!poses[j].has_header || poses[j].id != id)
                continue;
            if (found != NULL) {
                found = NULL;
                break;
            }
            found = &poses[j];
        }
        if (found != NULL && found->vertices == mesh->vertices)
            mesh->morph.positions[i] = found->positions;
    }
}

static bool scan_shape(RifInput *input, RifGeometry *geometry, uint32_t remaining, RifMesh *mesh,
                       ShapeIds *prior, RifTopology *topology, RifMeshSet *set, RifMorphScratch *scratch)
{
    unsigned char child[RIF_HEADER_SIZE];
    if (set != NULL) {
        mesh->triangle_count = 0;
        mesh->vertices = 0;
        mesh->polygon_count = 0;
    }
    ShapeScan shape = { .mesh = mesh, .fits = mesh != NULL && mesh->triangle_count == 0, .id = -1 };
    RifMorph morph = { 0 };
    RifMorphPose poses[RIF_MORPH_SUBSHAPES];
    uint32_t pose_count = 0;
    bool has_morph = false;
    if (shape.fits && mesh->materials != NULL) {
        shape.materials = mesh->materials;
        shape.materials->uv_count = 0;
        shape.materials->local_count = 0;
        shape.materials->external_count = 0;
        shape.materials->has_external = false;
    }
    if (shape.fits && mesh->normals != NULL) {
        shape.normals = mesh->normals;
        shape.normals->vertex_count = 0;
        shape.normals->polygon_count = 0;
    }
    ++geometry->shapes;

    while (remaining != 0) {
        if (remaining < sizeof child || !read_bytes(input, child, sizeof child))
            return false;
        uint32_t size = avp_read_le32(child + AVP_RIF_ID_SIZE);
        if (size < sizeof child || size > remaining)
            return false;

        uint32_t payload = size - sizeof child;
        if (memcmp(child, "SHPHEAD1", AVP_RIF_ID_SIZE) == 0) {
            unsigned char header[60];
            size_t fields = topology != NULL ? sizeof header : 24;
            if (shape.has_header || payload < 68 || !read_bytes(input, header, fields) ||
                !read_bytes(input, NULL, payload - fields))
                return false;
            shape.has_header = true;
            shape.id = avp_read_le_i32(header + 20);
            if (topology != NULL && shape.id >= 0) {
                RifMapShape map_shape = { .id = shape.id };
                for (unsigned axis = 0; axis < 3; ++axis) {
                    map_shape.maximum[axis] = avp_read_le_i32(header + 36 + 8 * axis);
                    map_shape.minimum[axis] = avp_read_le_i32(header + 40 + 8 * axis);
                }
                if (!avp_topology_add_shape(topology, &map_shape)) {
                    input->no_memory = true;
                    return false;
                }
            }
        } else if (memcmp(child, "SHPRAWVT", AVP_RIF_ID_SIZE) == 0) {
            ++shape.vertex_blocks;
            shape.vertex_count = payload / 12;
            if (shape.fits && (shape.vertex_blocks != 1 ||
                               shape.vertex_count > mesh->vertex_capacity))
                shape.fits = false;
            if (!read_vertices(input, geometry, payload, shape.fits ? mesh->positions : NULL))
                return false;
        } else if (memcmp(child, "SHPPOLYS", AVP_RIF_ID_SIZE) == 0) {
            if (!read_polygons(input, geometry, payload, &shape))
                return false;
        } else if (memcmp(child, "SHPVNORM", AVP_RIF_ID_SIZE) == 0) {
            RifNormals *n = shape.normals;
            if (!read_normals(input, payload, &geometry->vertex_normals, n != NULL ? n->vertices : NULL,
                              n != NULL ? &n->vertex_count : NULL))
                return false;
        } else if (memcmp(child, "SHPPNORM", AVP_RIF_ID_SIZE) == 0) {
            RifNormals *n = shape.normals;
            if (!read_normals(input, payload, &geometry->polygon_normals, n != NULL ? n->polygons : NULL,
                              n != NULL ? &n->polygon_count : NULL))
                return false;
        } else if (memcmp(child, "SHPUVCRD", AVP_RIF_ID_SIZE) == 0) {
            if (!scan_uv_groups(input, payload, shape.materials))
                return false;
        } else if (memcmp(child, "SHPTEXFN", AVP_RIF_ID_SIZE) == 0) {
            RifMaterials *m = shape.materials;
            if (!scan_texture_names(input, payload, false, m != NULL ? m->local : NULL,
                                    m != NULL ? &m->local_count : NULL))
                return false;
        } else if (memcmp(child, "SHPEXTFL", AVP_RIF_ID_SIZE) == 0 && shape.materials != NULL) {
            if (!scan_resource_container(input, payload, true, shape.materials, NULL, NULL))
                return false;
        } else if (memcmp(child, "SHPMORPH", AVP_RIF_ID_SIZE) == 0 && shape.fits) {
            if (has_morph || !read_morph(input, payload, &morph, poses, &pose_count, scratch))
                return false;
            has_morph = true;
        } else if (!read_bytes(input, NULL, payload)) {
            return false;
        }
        remaining -= size;
    }
    if (shape.vertex_blocks == 1 && shape.index_limit > shape.vertex_count)
        return false;
    bool selected = shape.fits && shape.vertex_blocks == 1 && shape.triangle_count != 0;
    if (set == NULL)
        note_shape_id(prior, mesh, shape.id, selected);
    else if (!shape.fits && shape.vertex_blocks != 0)
        ++set->omitted;
    if (selected) {
        mesh->vertices = shape.vertex_count;
        mesh->triangle_count = shape.triangle_count;
        mesh->polygon_count = shape.polygon_count;
        mesh->shape_id = shape.id;
        mesh->morph = morph;
        link_morph_poses(mesh, poses, pose_count);
        memcpy(mesh->minimum, mesh->positions[0], sizeof mesh->minimum);
        memcpy(mesh->maximum, mesh->positions[0], sizeof mesh->maximum);
        for (uint32_t i = 1; i < mesh->vertices; ++i) {
            for (unsigned axis = 0; axis < 3; ++axis) {
                int32_t value = mesh->positions[i][axis];
                if (value < mesh->minimum[axis])
                    mesh->minimum[axis] = value;
                if (value > mesh->maximum[axis])
                    mesh->maximum[axis] = value;
            }
        }
        if (set != NULL && !avp_mesh_set_add(set, mesh)) {
            input->no_memory = true;
            return false;
        }
    }
    return true;
}

static bool scan_object_header(RifInput *input, uint32_t payload, RifObject *object)
{
    unsigned char header[60];
    if (payload <= sizeof header || !read_bytes(input, header, sizeof header))
        return false;

    object->flags = avp_read_le32(header);
    for (unsigned i = 0; i < 3; ++i)
        object->position[i] = avp_read_le_i32(header + 20 + 4 * i);
    for (unsigned i = 0; i < 4; ++i)
        object->orientation[i] = avp_read_le_f32(header + 32 + 4 * i);
    object->index = avp_read_le_i32(header + 48);
    object->shape_id = avp_read_le_i32(header + 56);

    return scan_name(input, payload - sizeof header, object->name, sizeof object->name);
}

static bool scan_module_records(RifInput *input, uint32_t payload, bool entry, RifModules *modules,
                                RifTopology *topology)
{
    enum { LINK_BYTES = 16, ENTRY_BYTES = 20, BATCH_RECORDS = 16 };
    unsigned char buffer[ENTRY_BYTES * BATCH_RECORDS];
    uint32_t stride = entry ? ENTRY_BYTES : LINK_BYTES;
    if (payload < 4 || !read_bytes(input, buffer, 4))
        return false;
    uint32_t count = avp_read_le32(buffer);
    payload -= 4;
    if (payload % stride != 0 || count != payload / stride)
        return false;

    while (count != 0) {
        uint32_t batch = count < BATCH_RECORDS ? count : BATCH_RECORDS;
        if (!read_bytes(input, buffer, batch * stride))
            return false;
        for (uint32_t i = 0; i < batch; ++i) {
            const unsigned char *item = buffer + i * stride;
            RifReference ref = { .destination = avp_read_le_i32(item), .entry = entry };
            bool unassigned = ref.destination < 0;
            if (entry) {
                ref.flags = avp_read_le32(item + 4);
                for (unsigned axis = 0; axis < 3; ++axis) {
                    int32_t value = avp_read_le_i32(item + 8 + 4 * axis);
                    ref.data.position[axis] = value;
                    if (modules->entry_points == 0 || value < modules->entry_minimum[axis])
                        modules->entry_minimum[axis] = value;
                    if (modules->entry_points == 0 || value > modules->entry_maximum[axis])
                        modules->entry_maximum[axis] = value;
                }
                ++modules->entry_points;
                modules->unassigned_entry_points += unassigned;
            } else {
                ref.data.link.branch = avp_read_le_i32(item + 4);
                ref.flags = avp_read_le32(item + 8);
                ref.data.link.spare = avp_read_le32(item + 12);
                ++modules->links;
                modules->branches += ref.data.link.branch != 0;
                modules->unassigned_links += unassigned;
            }
            if (topology != NULL && !avp_topology_add_reference(topology, &ref)) {
                input->no_memory = true;
                return false;
            }
        }
        count -= batch;
    }
    return true;
}

static bool scan_module_metadata(RifInput *input, uint32_t payload, bool acoustics,
                                 RifMapObject *object)
{
    unsigned char fields[12];
    size_t expected = acoustics ? 12 : 8;
    if (payload != expected || !read_bytes(input, fields, payload))
        return false;
    if (acoustics) {
        if (object->has_acoustics)
            return false;
        object->has_acoustics = true;
        object->acoustic_environment = avp_read_le_i32(fields);
        object->reverb = avp_read_le_f32(fields + 4);
    } else {
        if (object->has_flags)
            return false;
        object->has_flags = true;
        object->flags = avp_read_le32(fields);
    }
    return true;
}

static bool scan_module(RifInput *input, uint32_t remaining, RifModules *modules,
                        RifTopology *topology, RifMapObject *object)
{
    unsigned char child[RIF_HEADER_SIZE];
    object->has_module = true;
    ++modules->modules;
    while (remaining != 0) {
        if (remaining < sizeof child || !read_bytes(input, child, sizeof child))
            return false;
        uint32_t size = avp_read_le32(child + AVP_RIF_ID_SIZE);
        if (size < sizeof child || size > remaining)
            return false;

        uint32_t payload = size - sizeof child;
        bool ok;
        if (memcmp(child, "VMDARRAY", AVP_RIF_ID_SIZE) == 0)
            ok = scan_module_records(input, payload, false, modules, topology);
        else if (memcmp(child, "ADJMDLEP", AVP_RIF_ID_SIZE) == 0)
            ok = scan_module_records(input, payload, true, modules, topology);
        else if (memcmp(child, "MODFLAGS", AVP_RIF_ID_SIZE) == 0)
            ok = scan_module_metadata(input, payload, false, object);
        else if (memcmp(child, "MODACOUS", AVP_RIF_ID_SIZE) == 0)
            ok = scan_module_metadata(input, payload, true, object);
        else
            ok = read_bytes(input, NULL, payload);
        if (!ok)
            return false;
        remaining -= size;
    }
    return true;
}

static bool scan_project_data(RifInput *input, uint32_t remaining, RifStrategy *strategy)
{
    bool found = false;
    while (remaining != 0) {
        unsigned char child[RIF_HEADER_SIZE];
        if (remaining < sizeof child || !read_bytes(input, child, sizeof child))
            return false;
        uint32_t size = avp_read_le32(child + AVP_RIF_ID_SIZE);
        if (size < sizeof child || size > remaining)
            return false;
        uint32_t payload = size - sizeof child;
        if (memcmp(child, "AVPSTRAT", AVP_RIF_ID_SIZE) == 0 && !found) {
            unsigned char prefix[RIF_STRATEGY_CAPTURE_BYTES];
            uint32_t take = payload < sizeof prefix ? payload : sizeof prefix;
            if (!read_bytes(input, prefix, take) ||
                !avp_rif_strategy_decode(strategy, prefix, take, payload) ||
                !read_bytes(input, NULL, payload - take))
                return false;
            found = true;
        } else if (!read_bytes(input, NULL, payload)) {
            return false;
        }
        remaining -= size;
    }
    return true;
}

static bool scan_object(RifInput *input, uint32_t remaining, RifScene *scene, RifModules *modules,
                        RifTopology *topology)
{
    unsigned char child[RIF_HEADER_SIZE];
    RifObject object = { 0 };
    RifMapObject map = { .index = -1, .shape_id = -1 };
    bool found = false;
    size_t first_ref = topology == NULL ? 0 : topology->reference_count;
    while (remaining != 0) {
        if (remaining < sizeof child || !read_bytes(input, child, sizeof child))
            return false;
        uint32_t size = avp_read_le32(child + AVP_RIF_ID_SIZE);
        if (size < sizeof child || size > remaining)
            return false;
        uint32_t payload = size - sizeof child;
        if (memcmp(child, "OBJHEAD1", AVP_RIF_ID_SIZE) == 0) {
            if (found || !scan_object_header(input, payload, &object))
                return false;
            found = true;
            map.index = object.index;
            map.shape_id = object.shape_id;
            memcpy(map.origin, object.position, sizeof map.origin);
        } else if (memcmp(child, "MODULEDT", AVP_RIF_ID_SIZE) == 0) {
            if (!scan_module(input, payload, modules, topology, &map))
                return false;
        } else if (scene != NULL && object.strategy.type == 0 &&
                   memcmp(child, "OBJPRJDT", AVP_RIF_ID_SIZE) == 0) {
            if (!scan_project_data(input, payload, &object.strategy))
                return false;
        } else if (!read_bytes(input, NULL, payload)) {
            return false;
        }
        remaining -= size;
    }
    if (topology != NULL) {
        if (map.index >= 0 && !avp_topology_add_object(topology, &map)) {
            input->no_memory = true;
            return false;
        }
        for (size_t i = first_ref; i < topology->reference_count; ++i)
            topology->references[i].source = map.index;
    }
    if (found && scene != NULL && (object.shape_id >= 0 || object.strategy.type != 0)) {
        if (scene->count == scene->capacity)
            ++scene->omitted;
        else
            scene->objects[scene->count++] = object;
    }
    return true;
}

static void resolve_hierarchy_sections(RifHierarchySet *set, const RifScene *scene)
{
    for (uint32_t i = 0; i < set->section_count; ++i) {
        RifHierarchySection *section = &set->sections[i];
        if (section->name[0] == '\0')
            continue;
        section->reference = RIF_REFERENCE_MISSING;
        if (scene == NULL)
            continue;
        for (uint32_t j = 0; j < scene->count; ++j) {
            const RifObject *object = &scene->objects[j];
            if (strcmp(section->name, object->name) != 0)
                continue;
            if (section->reference == RIF_REFERENCE_RESOLVED) {
                section->reference = RIF_REFERENCE_AMBIGUOUS;
                section->object_index = section->shape_id = -1;
                break;
            }
            section->reference = RIF_REFERENCE_RESOLVED;
            section->object_index = object->index;
            section->shape_id = object->shape_id;
        }
    }
}

static RifProbe scan_chunks(FILE *stream, RifHuffman *decoder, uint32_t size,
                            const RifObserver *observer)
{
    unsigned char chunk[RIF_HEADER_SIZE];
    uint32_t remaining = size - RIF_HEADER_SIZE;
    RifInput input = { .stream = stream, .decoder = decoder };
    RifProbe result = {
        .format = decoder != NULL ? RIF_COMPRESSED : RIF_UNCOMPRESSED,
        .unpacked_size = size
    };
    RifMesh *mesh = observer != NULL ? observer->mesh : NULL;
    ShapeIds prior = { .count = 0, .truncated = false };
    RifScene *scene = observer != NULL ? observer->scene : NULL;
    RifTopology *topology = observer != NULL ? observer->topology : NULL;
    RifMeshSet *set = observer != NULL ? observer->mesh_set : NULL;
    RifMorphScratch *morph_scratch = observer != NULL ? observer->morph_scratch : NULL;
    RifHierarchySet *hierarchies = observer != NULL ? observer->hierarchies : NULL;
    if (mesh != NULL) {
        mesh->vertices = 0;
        mesh->triangle_count = 0;
        mesh->polygon_count = 0;
        mesh->shape_id = -1;
        mesh->ambiguous_id = false;
        mesh->morph = (RifMorph){ 0 };
        if (mesh->materials != NULL)
            mesh->materials->global_count = 0;
    }
    if (scene != NULL)
        scene->count = scene->omitted = 0;

    while (remaining != 0) {
        if (remaining < sizeof chunk)
            return (RifProbe){ .format = RIF_INVALID };
        if (!read_bytes(&input, chunk, sizeof chunk))
            return (RifProbe){ .format = ferror(stream) ? RIF_IO_ERROR : RIF_INVALID };

        uint32_t chunk_size = avp_read_le32(chunk + AVP_RIF_ID_SIZE);
        if (chunk_size < sizeof chunk || chunk_size > remaining)
            return (RifProbe){ .format = RIF_INVALID };
        uint32_t payload_size = chunk_size - sizeof chunk;
        bool read_ok;
        if (memcmp(chunk, "REBSHAPE", AVP_RIF_ID_SIZE) == 0)
            read_ok = scan_shape(&input, &result.geometry, payload_size, mesh, &prior, topology, set,
                                 morph_scratch);
        else if (memcmp(chunk, "RBOBJECT", AVP_RIF_ID_SIZE) == 0)
            read_ok = scan_object(&input, payload_size, scene, &result.modules, topology);
        else if (hierarchies != NULL && memcmp(chunk, "OBJCHIER", AVP_RIF_ID_SIZE) == 0)
            read_ok = scan_hierarchy_model(&input, payload_size, hierarchies);
        else if (memcmp(chunk, "REBENVDT", AVP_RIF_ID_SIZE) == 0)
            read_ok = scan_resource_container(&input, payload_size, false,
                                              mesh != NULL ? mesh->materials : NULL,
                                              &result, hierarchies);
        else
            read_ok = read_bytes(&input, NULL, payload_size);
        if (input.no_memory)
            return (RifProbe){ .format = RIF_NO_MEMORY };
        if (!read_ok)
            return (RifProbe){ .format = input.io_error || ferror(stream)
                                       ? RIF_IO_ERROR : RIF_INVALID };

        if (observer != NULL && observer->chunk != NULL)
            observer->chunk(chunk, chunk_size, observer->context);

        remaining -= chunk_size;
        ++result.chunk_count;
    }

    if (topology != NULL)
        avp_topology_resolve(topology);
    if (hierarchies != NULL)
        resolve_hierarchy_sections(hierarchies, scene);
    if (scene != NULL && result.environment_name[0] != '\0') {
        for (uint32_t i = 0; i < scene->count; ++i)
            scene->objects[i].id = avp_rif_object_id(result.environment_name, scene->objects[i].name);
    }
    if (set != NULL && !avp_mesh_set_finish(set, mesh->materials, topology))
        return (RifProbe){ .format = RIF_NO_MEMORY };
    return result;
}

static RifProbe probe_compressed(FILE *stream, uint32_t packed_size,
                                 const RifObserver *observer)
{
    unsigned char metadata[HUFFMAN_HEADER_SIZE - RIF_HEADER_SIZE];
    unsigned char root[RIF_HEADER_SIZE];
    RifHuffman decoder = { .packed_remaining = packed_size };

    if (fread(metadata, 1, sizeof metadata, stream) != sizeof metadata)
        return (RifProbe){ .format = ferror(stream) ? RIF_IO_ERROR : RIF_INVALID };

    uint32_t unpacked_size = avp_read_le32(metadata);
    if (unpacked_size < RIF_HEADER_SIZE || unpacked_size > INT32_MAX ||
        (unpacked_size + 7) / 8 > packed_size ||
        !build_huffman_table(&decoder, metadata + 4))
        return (RifProbe){ .format = RIF_INVALID };

    if (!read_huffman(stream, &decoder, root, sizeof root))
        return (RifProbe){ .format = ferror(stream) ? RIF_IO_ERROR : RIF_INVALID };
    if (memcmp(root, "REBINFF2", AVP_RIF_ID_SIZE) != 0 ||
        avp_read_le32(root + AVP_RIF_ID_SIZE) != unpacked_size)
        return (RifProbe){ .format = RIF_INVALID };

    return scan_chunks(stream, &decoder, unpacked_size, observer);
}

static RifProbe probe_rif_entry(FILE *stream, long offset, uint32_t size,
                               const RifObserver *observer)
{
    unsigned char header[RIF_HEADER_SIZE];

    if (size < RIF_HEADER_SIZE || offset < 0 || (uint64_t)size > (uint64_t)(LONG_MAX - offset))
        return (RifProbe){ .format = RIF_INVALID };
    if (fseek(stream, offset, SEEK_SET) != 0)
        return (RifProbe){ .format = RIF_IO_ERROR };

    if (fread(header, 1, RIF_HEADER_SIZE, stream) != RIF_HEADER_SIZE)
        return (RifProbe){ .format = ferror(stream) ? RIF_IO_ERROR : RIF_INVALID };

    uint32_t stored_size = avp_read_le32(header + AVP_RIF_ID_SIZE);
    if (memcmp(header, "REBINFF2", AVP_RIF_ID_SIZE) == 0 && stored_size == size)
        return scan_chunks(stream, NULL, stored_size, observer);

    if (memcmp(header, COMPRESSED_RIF_IDENTIFIER, AVP_RIF_ID_SIZE) != 0 ||
        size <= HUFFMAN_HEADER_SIZE || stored_size % 4 != 0 ||
        stored_size != size - HUFFMAN_HEADER_SIZE)
        return (RifProbe){ .format = RIF_INVALID };

    return probe_compressed(stream, stored_size, observer);
}

static void reset_topology(const RifObserver *observer)
{
    if (observer != NULL && observer->topology != NULL) {
        observer->topology->object_count = 0;
        observer->topology->reference_count = 0;
        observer->topology->shape_count = 0;
    }
}

RifProbe avp_probe_rif_entry(FILE *stream, long offset, uint32_t size,
                             const RifObserver *observer)
{
    RifTopology temporary = { 0 };
    RifObserver with_topology;
    RifHierarchySet *hierarchies = observer != NULL ? observer->hierarchies : NULL;
    avp_hierarchy_dispose(hierarchies);
    RifMeshSet *set = observer != NULL ? observer->mesh_set : NULL;
    if (set != NULL) {
        avp_mesh_set_dispose(set);
        if (observer->mesh == NULL)
            return (RifProbe){ .format = RIF_INVALID };
        if (observer->topology == NULL) {
            with_topology = *observer;
            with_topology.topology = &temporary;
            observer = &with_topology;
        }
    }
    reset_topology(observer);
    RifProbe result = probe_rif_entry(stream, offset, size, observer);
    if (result.format != RIF_UNCOMPRESSED && result.format != RIF_COMPRESSED) {
        avp_hierarchy_dispose(hierarchies);
        reset_topology(observer);
        if (set != NULL)
            avp_mesh_set_dispose(set);
    }
    avp_topology_dispose(&temporary);
    return result;
}

RifProbe avp_probe_rif(FILE *stream, const RifObserver *observer)
{
    reset_topology(observer);
    if (observer != NULL && observer->mesh_set != NULL)
        avp_mesh_set_dispose(observer->mesh_set);
    if (fseek(stream, 0, SEEK_END) != 0)
        return (RifProbe){ .format = RIF_IO_ERROR };
    long size = ftell(stream);
    if (size < 0)
        return (RifProbe){ .format = RIF_IO_ERROR };
    if ((uint64_t)size > UINT32_MAX)
        return (RifProbe){ .format = RIF_INVALID };
    return avp_probe_rif_entry(stream, 0, (uint32_t)size, observer);
}
