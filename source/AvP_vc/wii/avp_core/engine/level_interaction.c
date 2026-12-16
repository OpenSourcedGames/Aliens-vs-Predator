#include "level_interaction.h"

#include "../platform.h"
#include <math.h>
#include <stdlib.h>

#include "../audio.h"
#include "../sound_bank.h"
#include "3dc.h"
#include "PSNDPROJ.H"
#include "system.h"

enum {
    SWITCH_TOGGLE = 2,
    SWITCH_STARTS_ON = 1,
    SWITCH_OFF_MESSAGE_SAME = 2,
    SWITCH_OFF_MESSAGE_NONE = 4,
    DOOR_OPEN_DELAY = 4 * ONE_FIXED,
    DOOR_AUDIO_RANGE = 32000
};

typedef enum { DOOR_CLOSED, DOOR_OPENING, DOOR_OPEN, DOOR_CLOSING } DoorState;

typedef struct {
    const RifObject *object;
    const RifMesh *mesh;
    int32_t (*vertices)[3];
    int32_t phase;
    int32_t timer;
    DoorState state;
    uint32_t linked;
    int request;
    int pitch;
    int loop_voice;
    uint8_t gains[2];
} AvpSwitchDoor;

typedef struct {
    const RifObject *object;
    uint32_t door;
    bool on;
} AvpBinaryPanel;

struct AvpInteractions {
    AvpCollisionWorld *world;
    AvpSwitchDoor *doors;
    AvpBinaryPanel *panels;
    uint32_t door_count;
    uint32_t panel_count;
    AvpAudioSample *sounds[3];
    bool has_audio;
};

static void load_door_audio(AvpInteractions *interactions, const char *root)
{
    AvpSoundBank bank;
    if (avp_sound_bank_open(root, &bank) != FASTFILE_FOUND)
        return;
    unsigned loaded = 0;
    for (unsigned i = 0; i < sizeof interactions->sounds / sizeof interactions->sounds[0]; ++i) {
        AssetReader reader;
        int8_t base_pitch;
        if (avp_sound_bank_sample(&bank, SID_DOORSTART + i, &reader, &base_pitch) == FASTFILE_FOUND &&
            avp_audio_load(&reader, &interactions->sounds[i]) == AVP_AUDIO_OK)
            ++loaded;
    }
    avp_sound_bank_close(&bank);
    if (loaded != 0) {
        avp_audio_start();
        interactions->has_audio = true;
    }
    avp_report("AVP audio: %u efeitos de porta de common.ffl\n", loaded);
}

static int door_pitch(const RifMesh *mesh)
{
    const int32_t (*closed)[3] = mesh->morph.positions[1];
    int32_t max[3] = { closed[0][0], closed[0][1], closed[0][2] };
    for (uint32_t i = 1; i < mesh->vertices; ++i) {
        for (unsigned axis = 0; axis < 3; ++axis) {
            if (closed[i][axis] > max[axis])
                max[axis] = closed[i][axis];
        }
    }
    int64_t size = (int64_t)max[0] + max[1] + max[2];
    if (size <= 3000)
        return 0;
    if (size > 8000)
        size = 8000;
    return (int)(3000 - size) >> 4;
}

static uint32_t find_door(const AvpInteractions *interactions, RifObjectId id)
{
    if (id.low == 0 && id.high == 0)
        return UINT32_MAX;
    uint32_t found = UINT32_MAX;
    for (uint32_t i = 0; i < interactions->door_count; ++i) {
        RifObjectId other = interactions->doors[i].object->id;
        if (id.low == other.low && id.high == other.high) {
            if (found != UINT32_MAX)
                return UINT32_MAX;
            found = i;
        }
    }
    return found;
}

static const RifMesh *find_door_mesh(const RifMeshSet *meshes, int32_t id)
{
    for (uint32_t i = 0; i < meshes->count; ++i) {
        const RifMesh *mesh = meshes->meshes[i];
        if (mesh->shape_id == id && !mesh->ambiguous_id && mesh->morph.frames != 0 &&
            mesh->morph.positions[0] != NULL && mesh->morph.positions[1] != NULL)
            return mesh;
    }
    return NULL;
}

static void apply_pose(AvpInteractions *interactions, AvpSwitchDoor *door)
{
    const int32_t (*open)[3] = door->mesh->morph.positions[0];
    const int32_t (*closed)[3] = door->mesh->morph.positions[1];
    for (uint32_t i = 0; i < door->mesh->vertices; ++i) {
        for (unsigned axis = 0; axis < 3; ++axis) {
            int64_t offset = ((int64_t)open[i][axis] - closed[i][axis]) * door->phase;
            door->vertices[i][axis] = (int32_t)(closed[i][axis] + (offset >> ONE_FIXED_SHIFT));
        }
    }
    avp_collision_pose(interactions->world, door->object->index, door->vertices);
}

AvpInteractions *avp_interactions_create(AvpCollisionWorld *world, const RifMeshSet *meshes,
                                          const RifScene *scene, const char *root)
{
    uint32_t door_count = 0, panel_count = 0;
    for (uint32_t i = 0; i < scene->count; ++i) {
        door_count += scene->objects[i].strategy.type == RIF_STRATEGY_SWITCH_DOOR;
        panel_count += scene->objects[i].strategy.type == RIF_STRATEGY_BINARY_SWITCH;
    }
    if (world == NULL || door_count == 0)
        return NULL;
    AvpInteractions *interactions = calloc(1, sizeof *interactions);
    if (interactions == NULL)
        return NULL;
    interactions->world = world;
    interactions->doors = calloc(door_count, sizeof *interactions->doors);
    if (panel_count != 0)
        interactions->panels = calloc(panel_count, sizeof *interactions->panels);
    if (interactions->doors == NULL || (panel_count != 0 && interactions->panels == NULL)) {
        avp_interactions_free(interactions);
        return NULL;
    }

    for (uint32_t i = 0; i < scene->count; ++i) {
        const RifObject *object = &scene->objects[i];
        if (object->strategy.type != RIF_STRATEGY_SWITCH_DOOR)
            continue;
        const RifMesh *mesh = find_door_mesh(meshes, object->shape_id);
        if (mesh == NULL)
            continue;
        int32_t (*vertices)[3] = malloc(mesh->vertices * sizeof vertices[0]);
        if (vertices == NULL)
            continue;
        if (!avp_collision_pose(world, object->index, mesh->morph.positions[0]) ||
            !avp_collision_pose(world, object->index, mesh->morph.positions[1])) {
            avp_collision_pose(world, object->index, NULL);
            free(vertices);
            continue;
        }
        AvpSwitchDoor *door = &interactions->doors[interactions->door_count++];
        *door = (AvpSwitchDoor){ .object = object, .mesh = mesh, .vertices = vertices, .request = -1,
                                .pitch = door_pitch(mesh), .loop_voice = -1 };
        apply_pose(interactions, door);
    }
    if (interactions->door_count == 0) {
        avp_interactions_free(interactions);
        return NULL;
    }
    for (uint32_t i = 0; i < interactions->door_count; ++i) {
        AvpSwitchDoor *door = &interactions->doors[i];
        door->linked = find_door(interactions, door->object->strategy.data.switch_door.linked);
    }
    for (uint32_t i = 0; i < scene->count; ++i) {
        const RifObject *object = &scene->objects[i];
        const RifStrategy *strategy = &object->strategy;
        if (strategy->type != RIF_STRATEGY_BINARY_SWITCH || strategy->data.binary.mode != SWITCH_TOGGLE ||
            strategy->data.binary.security != 0 || object->shape_id < 0)
            continue;
        uint32_t door = find_door(interactions, strategy->data.binary.target);
        if (door != UINT32_MAX) {
            interactions->panels[interactions->panel_count++] = (AvpBinaryPanel){
                .object = object, .door = door, .on = (strategy->data.binary.flags & SWITCH_STARTS_ON) != 0
            };
        }
    }
    avp_report("AVP interacao: %u portas, %u paineis vinculados\n",
               (unsigned)interactions->door_count, (unsigned)interactions->panel_count);
    load_door_audio(interactions, root);
    return interactions;
}

void avp_interactions_free(AvpInteractions *interactions)
{
    if (interactions == NULL)
        return;
    if (interactions->has_audio)
        avp_audio_end();
    for (unsigned i = 0; i < sizeof interactions->sounds / sizeof interactions->sounds[0]; ++i)
        avp_audio_release(&interactions->sounds[i]);
    for (uint32_t i = 0; i < interactions->door_count; ++i) {
        AvpSwitchDoor *door = &interactions->doors[i];
        avp_collision_pose(interactions->world, door->object->index, NULL);
        free(door->vertices);
    }
    free(interactions->doors);
    free(interactions->panels);
    free(interactions);
}

void avp_interactions_reset(AvpInteractions *interactions)
{
    if (interactions == NULL)
        return;
    if (interactions->has_audio)
        avp_audio_end();
    for (uint32_t i = 0; i < interactions->door_count; ++i) {
        AvpSwitchDoor *door = &interactions->doors[i];
        door->state = DOOR_CLOSED;
        door->phase = 0;
        door->timer = 0;
        door->request = -1;
        door->loop_voice = -1;
        door->gains[0] = door->gains[1] = 0;
        apply_pose(interactions, door);
    }
    for (uint32_t i = 0; i < interactions->panel_count; ++i) {
        AvpBinaryPanel *panel = &interactions->panels[i];
        panel->on = (panel->object->strategy.data.binary.flags & SWITCH_STARTS_ON) != 0;
    }
    if (interactions->has_audio)
        avp_audio_start();
    avp_report("AVP interacao: %u portas e %u paineis restaurados\n",
               (unsigned)interactions->door_count, (unsigned)interactions->panel_count);
}
const int32_t (*avp_interaction_pose(const AvpInteractions *interactions, int32_t object))[3]
{
    if (interactions != NULL) {
        for (uint32_t i = 0; i < interactions->door_count; ++i) {
            if (interactions->doors[i].object->index == object)
                return interactions->doors[i].vertices;
        }
    }
    return NULL;
}

static void operate_panel(AvpInteractions *interactions, const AvpPlayerMotion *player, const float view[3][4])
{
    const int32_t *feet = player->feet;
    const int32_t eye[3] = { feet[0], feet[1] + avp_player_eye_height(player->kind, player->crouched), feet[2] };
    AvpBinaryPanel *best = NULL;
    double closest = 2000000;
    for (uint32_t i = 0; i < interactions->panel_count; ++i) {
        AvpBinaryPanel *panel = &interactions->panels[i];
        double relative[3], local[3] = {0};
        for (unsigned axis = 0; axis < 3; ++axis)
            relative[axis] = (double)panel->object->position[axis] - eye[axis];
        for (unsigned row = 0; row < 3; ++row) {
            for (unsigned axis = 0; axis < 3; ++axis)
                local[row] += view[row][axis] * relative[axis];
        }
        if (local[2] >= 0 || local[2] <= -3000 || fabs(local[0]) >= 1000 || fabs(local[1]) >= 1000)
            continue;
        double distance = local[0] * local[0] + local[1] * local[1];
        if (distance < closest) {
            closest = distance;
            best = panel;
        }
    }
    if (best == NULL || !avp_collision_visible(interactions->world, eye, best->object->position))
        return;
    best->on = !best->on;
    const RifStrategy *strategy = &best->object->strategy;
    uint32_t flags = strategy->data.binary.flags;
    AvpSwitchDoor *door = &interactions->doors[best->door];
    if (best->on || (flags & SWITCH_OFF_MESSAGE_NONE) == 0)
        door->request = best->on || (flags & SWITCH_OFF_MESSAGE_SAME) != 0 ? 1 : 0;
    avp_report("AVP interacao: painel %s %s, porta %s\n",
               best->object->name, best->on ? "ligado" : "desligado", door->object->name);
}

static void door_gains(const int32_t source[3], const AvpPlayerMotion *player, const float view[3][4],
                       uint8_t gains[2])
{
    float x = (float)((int64_t)source[0] - player->feet[0]);
    float y = (float)((int64_t)source[1] - player->feet[1] - avp_player_eye_height(player->kind, player->crouched));
    float z = (float)((int64_t)source[2] - player->feet[2]);
    float distance = sqrtf(x * x + y * y + z * z);
    float gain = 255.0f * fmaxf(0.0f, 1.0f - distance / DOOR_AUDIO_RANGE);
    float lateral = view[0][0] * x + view[0][2] * z;
    float forward = -view[0][2] * x + view[0][0] * z;
    float pan = lateral == 0 ? 0 : atan2f(lateral, fabsf(forward)) * 0.6366197724f;
    gains[0] = (uint8_t)lroundf(gain * (1.0f - fmaxf(0.0f, pan)));
    gains[1] = (uint8_t)lroundf(gain * (1.0f + fminf(0.0f, pan)));
}

static void door_sound(AvpInteractions *interactions, AvpSwitchDoor *door, int id, const uint8_t gains[2])
{
    bool loop = id == SID_DOORMID;
    int voice = avp_audio_play_voice(interactions->sounds[id - SID_DOORSTART],
                                    gains[0], gains[1], door->pitch, loop);
    if (loop)
        door->loop_voice = voice;
    if (voice >= 0)
        avp_report("AVP audio: porta %s efeito %d, ganho %u/%u, tom %d\n",
                   door->object->name, id, (unsigned)gains[0], (unsigned)gains[1], door->pitch);
}

static void update_door_audio(AvpInteractions *interactions, AvpSwitchDoor *door, DoorState previous,
                              const AvpPlayerMotion *player, const float view[3][4])
{
    bool moving = door->state == DOOR_OPENING || door->state == DOOR_CLOSING;
    bool was_moving = previous == DOOR_OPENING || previous == DOOR_CLOSING;
    if (!interactions->has_audio || (!moving && !was_moving))
        return;
    uint8_t gains[2];
    door_gains(door->object->position, player, view, gains);
    bool audible = gains[0] != 0 || gains[1] != 0;
    if (!moving) {
        avp_audio_stop_voice(door->loop_voice);
        door->loop_voice = -1;
        if (audible)
            door_sound(interactions, door, SID_DOOREND, gains);
        return;
    }
    if (audible && (!was_moving || (previous == DOOR_CLOSING && door->state == DOOR_OPENING)))
        door_sound(interactions, door, SID_DOORSTART, gains);
    if (door->loop_voice < 0 && audible && interactions->sounds[SID_DOORMID - SID_DOORSTART] != NULL)
        door_sound(interactions, door, SID_DOORMID, gains);
    else if (door->loop_voice >= 0 && (gains[0] != door->gains[0] || gains[1] != door->gains[1]))
        avp_audio_voice_volume(door->loop_voice, gains[0], gains[1]);
    door->gains[0] = gains[0];
    door->gains[1] = gains[1];
}

static bool step_door(AvpInteractions *interactions, AvpSwitchDoor *door, const AvpPlayerMotion *player,
                      const float view[3][4], int32_t dt)
{
    DoorState previous_state = door->state;
    int32_t previous_phase = door->phase;
    bool occupied = avp_collision_door_occupied(interactions->world, door->object->index,
                                               player->feet, player->kind, player->crouched);
    bool peer_closed = door->linked == UINT32_MAX ||
                       interactions->doors[door->linked].state == DOOR_CLOSED;
    switch (door->state) {
        case DOOR_CLOSED:
            if (door->request == 1 && peer_closed)
                door->state = DOOR_OPENING;
            break;
        case DOOR_OPENING:
            if (door->request == 0 && !occupied) {
                door->state = DOOR_CLOSING;
                break;
            }
            door->phase += dt;
            if (door->phase >= ONE_FIXED) {
                door->phase = ONE_FIXED;
                door->state = DOOR_OPEN;
                door->timer = DOOR_OPEN_DELAY;
            }
            break;
        case DOOR_OPEN:
            if (door->request == 0)
                door->timer = 0;
            if (door->timer > 0)
                door->timer -= dt;
            else if (!occupied)
                door->state = DOOR_CLOSING;
            break;
        case DOOR_CLOSING:
            if (door->request == 1 || occupied) {
                door->state = DOOR_OPENING;
                break;
            }
            door->phase -= 2 * dt;
            if (door->phase <= 0) {
                door->phase = 0;
                door->state = DOOR_CLOSED;
            }
            break;
    }
    door->request = -1;
    if (previous_state != door->state) {
        static const char *const names[] = {"fechada", "abrindo", "aberta", "fechando"};
        avp_report("AVP interacao: porta %s %s\n", door->object->name, names[door->state]);
    }
    update_door_audio(interactions, door, previous_state, player, view);
    if (door->phase == previous_phase)
        return false;
    apply_pose(interactions, door);
    return true;
}

bool avp_interactions_step(AvpInteractions *interactions, const AvpPlayerMotion *player, const float view[3][4],
                           int32_t dt, bool operate)
{
    if (interactions == NULL || dt <= 0)
        return false;
    if (operate)
        operate_panel(interactions, player, view);
    bool changed = false;
    for (uint32_t i = 0; i < interactions->door_count; ++i)
        changed |= step_door(interactions, &interactions->doors[i], player, view, dt);
    return changed;
}
