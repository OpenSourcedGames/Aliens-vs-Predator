#include "hierarchy_pose.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "scene_transform.h"

enum { PHASE_END = 65536, HOLD_LAST_GAP = 6 };

typedef struct {
    const RifMesh *mesh;
    const RifHierarchySequence *sequence;
    int32_t parent;
    float radius;
    AvpHierarchyPose pose;
} AvpHierarchyPart;

struct AvpHierarchyPlayer {
    const RifHierarchySet *set;
    const RifHierarchySection *sections;
    const RifHierarchyFrame *frames;
    uint32_t count;
    uint32_t duration;
    bool loops;
    bool animated;
    float radius;
    AvpHierarchyPart parts[];
};

static const RifHierarchySequence *first_sequence(const RifHierarchySet *set, const RifHierarchySection *section)
{
    for (uint32_t i = 0; i < section->sequence_count; ++i) {
        const RifHierarchySequence *sequence = &set->sequences[section->first_sequence + i];
        if (sequence->frame_count != 0 && !sequence->delta)
            return sequence;
    }
    return NULL;
}

static const RifHierarchySequence *matching_sequence(const RifHierarchySet *set, const RifHierarchySection *section,
                                                      int number, int sub_number)
{
    for (uint32_t i = 0; i < section->sequence_count; ++i) {
        const RifHierarchySequence *sequence = &set->sequences[section->first_sequence + i];
        if (sequence->number == number && sequence->sub_number == sub_number &&
            sequence->frame_count != 0 && !sequence->delta)
            return sequence;
    }
    return NULL;
}

static bool track_loops(const RifHierarchyFrame *frames, uint32_t count)
{
    return PHASE_END - frames[count - 1].time > HOLD_LAST_GAP;
}

static const RifMesh *section_mesh(const RifMeshSet *meshes, const RifHierarchySection *section)
{
    if (section->reference != RIF_REFERENCE_RESOLVED || section->shape_id < 0)
        return NULL;
    for (uint32_t i = 0; i < meshes->count; ++i) {
        const RifMesh *mesh = meshes->meshes[i];
        if (mesh->shape_id == section->shape_id && !mesh->ambiguous_id)
            return mesh;
    }
    return NULL;
}

static float mesh_radius(const RifMesh *mesh)
{
    float length = 0;
    for (unsigned axis = 0; axis < 3; ++axis) {
        float farthest = fmaxf(fabsf((float)mesh->minimum[axis]), fabsf((float)mesh->maximum[axis]));
        length += farthest * farthest;
    }
    return sqrtf(length);
}

static float track_radius(const RifHierarchyFrame *frames, const RifHierarchySequence *sequence)
{
    float farthest = 0;
    if (sequence != NULL) {
        const RifHierarchyFrame *first = frames + sequence->first_frame;
        for (uint32_t i = 0; i < sequence->frame_count; ++i) {
            const int32_t *offset = first[i].offset;
            float x = (float)offset[0], y = (float)offset[1], z = (float)offset[2];
            farthest = fmaxf(farthest, x * x + y * y + z * z);
        }
    }
    return sqrtf(farthest);
}

static void set_sequences(AvpHierarchyPlayer *player, const RifHierarchySequence *main)
{
    player->duration = main->milliseconds != 0 ? main->milliseconds : 1000;
    player->loops = track_loops(player->frames + main->first_frame, main->frame_count);
    player->animated = false;
    for (uint32_t i = 0; i < player->count; ++i) {
        AvpHierarchyPart *part = &player->parts[i];
        part->sequence = matching_sequence(player->set, &player->sections[i], main->number, main->sub_number);
        if (part->sequence == NULL)
            part->sequence = first_sequence(player->set, &player->sections[i]);
        player->animated |= part->sequence != NULL && part->sequence->frame_count > 1;
    }
    avp_hierarchy_sample(player, 0);
}

bool avp_hierarchy_select(AvpHierarchyPlayer *player, int number, int sub_number)
{
    for (uint32_t i = 0; i < player->count; ++i) {
        const RifHierarchySequence *clip = matching_sequence(player->set, &player->sections[i], number, sub_number);
        if (clip != NULL) {
            set_sequences(player, clip);
            return true;
        }
    }
    return false;
}

void avp_hierarchy_camera_anchor(const AvpHierarchyPlayer *player, float anchor[3])
{
    anchor[0] = anchor[1] = anchor[2] = 0;
    for (uint32_t i = 0; i < player->count; ++i) {
        const RifHierarchySection *section = &player->sections[i];
        if (strcmp(section->name, "Camera Root") == 0) {
            const RifHierarchySequence *sequence = first_sequence(player->set, section);
            if (sequence != NULL) {
                for (unsigned axis = 0; axis < 3; ++axis)
                    anchor[axis] = (float)player->frames[sequence->first_frame].offset[axis];
            }
            return;
        }
    }
}

uint32_t avp_hierarchy_first_flag(const AvpHierarchyPlayer *player, uint32_t flags)
{
    uint32_t phase = PHASE_END;
    for (uint32_t i = 0; i < player->count; ++i) {
        const RifHierarchySequence *sequence = player->parts[i].sequence;
        if (sequence == NULL)
            continue;
        const RifHierarchyFrame *frames = player->frames + sequence->first_frame;
        for (uint32_t frame = 0; frame < sequence->frame_count && frames[frame].time < phase; ++frame) {
            if ((frames[frame].flags & flags) != 0)
                phase = frames[frame].time;
        }
    }
    return phase;
}
static AvpHierarchyPlayer *create_player(const RifHierarchySet *set, const RifMeshSet *meshes, const char *name,
                                         int number, int sub_number)
{
    for (uint32_t m = 0; m < set->model_count; ++m) {
        const RifHierarchyModel *model = &set->models[m];
        if (model->section_count == 0 || (name != NULL && strcmp(model->name, name) != 0))
            continue;
        const RifHierarchySection *sections = set->sections + model->first_section;
        const RifHierarchySequence *main = NULL;
        for (uint32_t i = 0; i < model->section_count && main == NULL; ++i) {
            const RifHierarchySequence *candidate = name == NULL ? first_sequence(set, &sections[i])
                : matching_sequence(set, &sections[i], number, sub_number);
            if (candidate != NULL && (name != NULL || candidate->milliseconds != 0))
                main = candidate;
        }
        if (main == NULL)
            continue;
        AvpHierarchyPlayer *player = calloc(1, sizeof *player + model->section_count * sizeof player->parts[0]);
        if (player == NULL)
            return NULL;
        player->set = set;
        player->sections = sections;
        player->frames = set->frames;
        player->count = model->section_count;
        bool visible = false;
        for (uint32_t i = 0; i < player->count; ++i) {
            AvpHierarchyPart *part = &player->parts[i];
            part->parent = sections[i].parent < 0 ? -1 : sections[i].parent - (int32_t)model->first_section;
            part->mesh = section_mesh(meshes, &sections[i]);
            part->sequence = matching_sequence(set, &sections[i], main->number, main->sub_number);
            if (part->sequence == NULL)
                part->sequence = first_sequence(set, &sections[i]);
            float ancestors = part->parent < 0 ? 0 : player->parts[part->parent].radius;
            part->radius = ancestors + track_radius(set->frames, part->sequence);
            if (part->mesh != NULL) {
                visible = true;
                player->radius = fmaxf(player->radius, part->radius + mesh_radius(part->mesh));
            }
        }
        set_sequences(player, main);
        if (visible && (name != NULL || player->animated)) {
            return player;
        }
        free(player);
    }
    return NULL;
}

AvpHierarchyPlayer *avp_hierarchy_create_player(const RifHierarchySet *set, const RifMeshSet *meshes)
{
    return create_player(set, meshes, NULL, 0, 0);
}

AvpHierarchyPlayer *avp_hierarchy_create_named_player(const RifHierarchySet *set, const RifMeshSet *meshes,
                                                       const char *name, int number, int sub_number)
{
    return create_player(set, meshes, name, number, sub_number);
}

uint32_t avp_hierarchy_player_count(const AvpHierarchyPlayer *player)
{
    return player->count;
}

uint32_t avp_hierarchy_player_duration(const AvpHierarchyPlayer *player)
{
    return player->duration;
}

bool avp_hierarchy_player_loops(const AvpHierarchyPlayer *player)
{
    return player->loops;
}

bool avp_hierarchy_player_animated(const AvpHierarchyPlayer *player)
{
    return player->animated;
}

float avp_hierarchy_player_radius(const AvpHierarchyPlayer *player)
{
    return player->radius;
}

const RifMesh *avp_hierarchy_player_mesh(const AvpHierarchyPlayer *player, uint32_t section)
{
    return player->parts[section].mesh;
}

const AvpHierarchyPose *avp_hierarchy_player_pose(const AvpHierarchyPlayer *player, uint32_t section)
{
    return &player->parts[section].pose;
}

static void unit_quaternion(const float in[4], float out[4])
{
    float peak = 0;
    for (unsigned i = 0; i < 4; ++i)
        peak = fmaxf(peak, fabsf(in[i]));
    if (peak == 0) {
        out[0] = out[1] = out[2] = 0;
        out[3] = 1;
        return;
    }
    float length = 0;
    for (unsigned i = 0; i < 4; ++i) {
        out[i] = in[i] / peak;
        length += out[i] * out[i];
    }
    float inverse = 1.0f / sqrtf(length);
    for (unsigned i = 0; i < 4; ++i)
        out[i] *= inverse;
}

static void interpolate_rotation(const RifHierarchyFrame *a, const RifHierarchyFrame *b, float t,
                                 float matrix[3][3])
{
    if (a == b && avp_quaternion_rotation(a->orientation, matrix))
        return;
    float q[4], r[4], mixed[4], dot = 0;
    unit_quaternion(a->orientation, q);
    unit_quaternion(b->orientation, r);
    for (unsigned i = 0; i < 4; ++i)
        dot += q[i] * r[i];
    float weight_a = 1 - t, weight_b = t;
    if (fabsf(dot) < 0.9995f) {
        float angle = acosf(fabsf(dot));
        float inverse = 1.0f / sinf(angle);
        weight_a = sinf((1 - t) * angle) * inverse;
        weight_b = sinf(t * angle) * inverse;
    }
    if (dot < 0)
        weight_b = -weight_b;
    for (unsigned i = 0; i < 4; ++i)
        mixed[i] = weight_a * q[i] + weight_b * r[i];
    avp_quaternion_rotation(mixed, matrix);
}

static AvpHierarchyPose sample_track(const RifHierarchyFrame *frames, uint32_t count, uint32_t phase)
{
    uint32_t low = 0, high = count;
    while (low < high) {
        uint32_t middle = low + (high - low) / 2;
        if (frames[middle].time <= phase)
            low = middle + 1;
        else
            high = middle;
    }
    const RifHierarchyFrame *a = &frames[low > 0 ? low - 1 : 0];
    const RifHierarchyFrame *b = a;
    uint32_t end = a->time;
    if (low > 0 && low < count) {
        b = &frames[low];
        end = b->time;
    } else if (low == count && count > 1 && track_loops(frames, count)) {
        b = frames;
        end = PHASE_END;
    }
    float t = end > a->time ? (float)(phase - a->time) / (float)(end - a->time) : 0;
    AvpHierarchyPose pose;
    for (unsigned axis = 0; axis < 3; ++axis)
        pose.position[axis] = (float)a->offset[axis] + t * ((float)b->offset[axis] - (float)a->offset[axis]);
    interpolate_rotation(a, b, t, pose.rotation);
    return pose;
}

void avp_hierarchy_sample(AvpHierarchyPlayer *player, uint32_t phase)
{
    for (uint32_t i = 0; i < player->count; ++i) {
        AvpHierarchyPart *part = &player->parts[i];
        const RifHierarchySequence *sequence = part->sequence;
        AvpHierarchyPose local = { .rotation = {{1,0,0}, {0,1,0}, {0,0,1}} };
        if (sequence != NULL)
            local = sample_track(player->frames + sequence->first_frame, sequence->frame_count, phase);
        if (part->parent < 0) {
            part->pose = local;
            continue;
        }
        const AvpHierarchyPose *parent = &player->parts[part->parent].pose;
        for (unsigned row = 0; row < 3; ++row) {
            part->pose.position[row] = parent->position[row];
            for (unsigned j = 0; j < 3; ++j)
                part->pose.position[row] += parent->rotation[row][j] * local.position[j];
            for (unsigned col = 0; col < 3; ++col) {
                part->pose.rotation[row][col] = 0;
                for (unsigned j = 0; j < 3; ++j)
                    part->pose.rotation[row][col] += parent->rotation[row][j] * local.rotation[j][col];
            }
        }
    }
}
