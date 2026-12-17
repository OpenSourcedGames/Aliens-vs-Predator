#include "preview.h"

#include <inttypes.h>
#include <malloc.h>
#include <math.h>
#include <string.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>

#include "../avp_core/audio.h"
#include "gx_positions.h"
#include "frame_profile.h"
#include "music_wii.h"
#include "../avp_core/preview_camera.h"
#include "../avp_core/scene_transform.h"
#include "preview_texture.h"
#include "../avp_core/hierarchy_pose.h"
#include "../avp_core/engine/frame_time.h"
#include "../avp_core/engine/player_motion.h"
#include "../avp_core/engine/platform.h"
#include "../../3dc/avp/sequnces.h"

static unsigned char fifo[GX_FIFO_MINSIZE] ATTRIBUTE_ALIGN(32);

enum {
    PREVIEW_INSTANCES = 256,
    ARRAY_ALIGNMENT = 32,
    DISPLAY_LIST_BUDGET = 512 * 1024,
    MIN_DISPLAY_TRIANGLES = 32,
    DISPLAY_HEADER_BYTES = 3
};
_Static_assert((unsigned)AVP_PREVIEW_CAPACITY <= (unsigned)RIF_MATERIAL_TRIANGLES,
               "preview material capacity");
_Static_assert(3 * AVP_PREVIEW_CAPACITY <= UINT16_MAX, "GX primitive vertex count");

typedef struct {
    void *commands;
    uint32_t bytes;
    uint32_t first;
    uint32_t end;
} PreviewDisplayBatch;

typedef struct {
    const RifMesh *mesh;
    float (*positions)[3];
    int8_t *texture_slots;
    double center[3];
    uint32_t first;
    uint32_t instances;
    PreviewDisplayBatch *display_batches;
    uint32_t display_count;
} PreviewDrawMesh;

typedef struct {
    const int32_t (*source)[3];
    float (*positions)[3];
} PreviewDrawPose;

typedef struct {
    PreviewDrawMesh meshes[RIF_MESH_SET_LIMIT];
    Mtx views[PREVIEW_INSTANCES];
    PreviewDrawPose poses[PREVIEW_INSTANCES];
    const bool *destroyed[PREVIEW_INSTANCES];
    uint16_t sections[PREVIEW_INSTANCES];
    AvpHierarchyPlayer *model;
    PreviewTextures textures;
    void *position_data;
    int8_t *texture_slots;
    uint32_t mesh_count;
    uint32_t linked;
    uint32_t triangles;
    size_t gx_bytes;
    double midpoint[3];
    double scale;
    double world_model_scale;
    float anchor[3];
    bool camera_attached;
    bool perspective;
} PreviewDrawScene;

typedef struct {
    uint64_t elapsed;
    uint32_t phase;
    int clip;
    bool selected_clip;
} PreviewWeaponPlayback;

typedef struct {
    unsigned health, armour, rounds, magazines;
    AvpPlayerKind kind;
    bool reloading;
} PreviewHud;

typedef struct {
    PreviewDrawScene *draw;
    AvpAliens *actors;
    AvpAlienState selected;
} PreviewAliens;

typedef struct {
    uint32_t batches;
    uint32_t modes;
    uint32_t textures;
    uint32_t arrays;
    uint32_t matrices;
    uint32_t colors;
    uint32_t display_lists;
} PreviewDrawStats;

typedef struct {
    PreviewDrawStats stats;
    int mode;
    int texture;
    int color;
} PreviewDrawState;

static size_t position_bytes(const RifMesh *mesh)
{
    size_t bytes = mesh->vertices * sizeof(float[3]);
    return (bytes + ARRAY_ALIGNMENT - 1) & ~(ARRAY_ALIGNMENT - 1);
}

static void collect_scene(PreviewDrawScene *draw, const RifMeshSet *meshes, const RifScene *scene,
                          RifInstance instances[PREVIEW_INSTANCES], const AvpInteractions *interactions,
                          const AvpCombat *combat)
{
    for (uint32_t i = 0; i < meshes->count && draw->linked < PREVIEW_INSTANCES; ++i) {
        const RifMesh *mesh = meshes->meshes[i];
        uint32_t first = draw->linked;
        uint32_t count = 0;
        if (draw->model != NULL) {
            uint32_t parts = avp_hierarchy_player_count(draw->model);
            for (uint32_t part = 0; part < parts && first + count < PREVIEW_INSTANCES; ++part) {
                if (avp_hierarchy_player_mesh(draw->model, part) == mesh) {
                    draw->sections[first + count] = (uint16_t)part;
                    ++count;
                }
            }
        } else {
            count = avp_collect_instances(mesh, scene, instances + first, PREVIEW_INSTANCES - first);
        }
        if (count != 0) {
            draw->meshes[draw->mesh_count++] = (PreviewDrawMesh){ .mesh = mesh, .first = first,
                                                                .instances = count };
            draw->linked += count;
        }
    }
    if (draw->mesh_count == 0) {
        instances[0] = (RifInstance){ .rotation = {{1,0,0}, {0,1,0}, {0,0,1}}, .object = -1 };
        draw->meshes[0] = (PreviewDrawMesh){ .mesh = meshes->meshes[0], .instances = 1 };
        draw->mesh_count = 1;
    }
    for (uint32_t i = 0; i < draw->mesh_count; ++i) {
        const PreviewDrawMesh *item = &draw->meshes[i];
        size_t bytes = position_bytes(item->mesh);
        draw->gx_bytes += bytes;
        draw->triangles += item->mesh->triangle_count;
        if (draw->model != NULL)
            continue;
        for (uint32_t j = item->first; j < item->first + item->instances; ++j) {
            draw->poses[j].source = avp_interaction_pose(interactions, instances[j].object);
            draw->destroyed[j] = avp_combat_destroyed(combat, instances[j].object);
            if (draw->poses[j].source != NULL)
                draw->gx_bytes += bytes;
        }
    }
}

static void update_poses(PreviewDrawScene *draw)
{
    for (uint32_t m = 0; m < draw->mesh_count; ++m) {
        const PreviewDrawMesh *item = &draw->meshes[m];
        for (uint32_t i = item->first; i < item->first + item->instances; ++i) {
            PreviewDrawPose *pose = &draw->poses[i];
            if (pose->source == NULL)
                continue;
            avp_gx_write_positions(pose->positions, pose->source, item->mesh->vertices, item->center, draw->scale);
            DCFlushRange(pose->positions, position_bytes(item->mesh));
        }
    }
}

static void update_model_views(PreviewDrawScene *draw, uint32_t phase)
{
    avp_hierarchy_sample(draw->model, phase);
    for (uint32_t m = 0; m < draw->mesh_count; ++m) {
        const PreviewDrawMesh *item = &draw->meshes[m];
        for (uint32_t i = item->first; i < item->first + item->instances; ++i) {
            const AvpHierarchyPose *pose = avp_hierarchy_player_pose(draw->model, draw->sections[i]);
            for (unsigned row = 0; row < 3; ++row) {
                float sign = row == 0 ? 1 : -1;
                double center = pose->position[row] - draw->anchor[row];
                for (unsigned col = 0; col < 3; ++col) {
                    float rotation = pose->rotation[row][col];
                    draw->views[i][row][col] = sign * rotation;
                    center += rotation * item->center[col];
                }
                draw->views[i][row][3] = (float)(sign * center * draw->scale);
            }
            if (!draw->camera_attached)
                draw->views[i][2][3] -= 3.0f;
        }
    }
}

static void prepare_scene(PreviewDrawScene *draw, const RifInstance instances[PREVIEW_INSTANCES],
                          const RifPlayerStart *start, PreviewCamera *camera)
{
    double center[PREVIEW_INSTANCES][3];
    double scene_low[3] = {0}, scene_high[3] = {0};
    for (uint32_t m = 0; m < draw->mesh_count; ++m) {
        PreviewDrawMesh *item = &draw->meshes[m];
        const RifMesh *mesh = item->mesh;
        double local_half[3];
        for (unsigned axis = 0; axis < 3; ++axis) {
            item->center[axis] = ((double)mesh->minimum[axis] + mesh->maximum[axis]) * 0.5;
            local_half[axis] = ((double)mesh->maximum[axis] - mesh->minimum[axis]) * 0.5;
        }
        if (draw->model != NULL)
            continue;
        for (uint32_t i = item->first; i < item->first + item->instances; ++i) {
            for (unsigned axis = 0; axis < 3; ++axis) {
                double mid = instances[i].position[axis];
                double half = 0;
                for (unsigned v = 0; v < 3; ++v) {
                    float coefficient = instances[i].rotation[axis][v];
                    mid += coefficient * item->center[v];
                    half += fabsf(coefficient) * local_half[v];
                }
                center[i][axis] = mid;
                if (i == 0 || mid - half < scene_low[axis])
                    scene_low[axis] = mid - half;
                if (i == 0 || mid + half > scene_high[axis])
                    scene_high[axis] = mid + half;
            }
        }
    }

    double span[3];
    unsigned axes[3] = { 0, 1, 2 };
    for (unsigned i = 0; i < 3; ++i) {
        span[i] = scene_high[i] - scene_low[i];
        draw->midpoint[i] = scene_low[i] + span[i] * 0.5;
    }
    for (unsigned i = 0; i < 2; ++i) {
        for (unsigned j = i + 1; j < 3; ++j) {
            if (span[axes[j]] > span[axes[i]]) {
                unsigned swap = axes[j];
                axes[j] = axes[i];
                axes[i] = swap;
            }
        }
    }
    double scale = span[axes[0]] > 0 ? 1.6 / span[axes[0]] : 1;
    if (draw->model != NULL) {
        float radius = avp_hierarchy_player_radius(draw->model);
        scale = radius > 0 ? 0.85 / radius : 1;
    }
    if (draw->camera_attached)
        scale = 1.0 / 1000.0;
    if (draw->world_model_scale > 0)
        scale = draw->world_model_scale;
    draw->scale = scale;
    draw->perspective = draw->model == NULL && avp_preview_camera_start(camera, start, draw->midpoint, scale);
    unsigned char *position_cursor = draw->position_data;
    int8_t *slot_cursor = draw->texture_slots;
    for (uint32_t m = 0; m < draw->mesh_count; ++m) {
        PreviewDrawMesh *item = &draw->meshes[m];
        const RifMesh *mesh = item->mesh;
        item->positions = (float (*)[3])position_cursor;
        item->texture_slots = slot_cursor;
        size_t bytes = position_bytes(mesh);
        position_cursor += bytes;
        slot_cursor += mesh->triangle_count;
        avp_gx_write_positions(item->positions, mesh->positions, mesh->vertices, item->center, scale);
        for (uint32_t i = item->first; i < item->first + item->instances; ++i) {
            if (draw->poses[i].source != NULL) {
                draw->poses[i].positions = (float (*)[3])position_cursor;
                position_cursor += bytes;
            }
        }
    }
    update_poses(draw);
    DCFlushRange(draw->position_data, draw->gx_bytes);
    if (draw->model != NULL) {
        update_model_views(draw, 0);
        return;
    }
    uint32_t count = draw->linked != 0 ? draw->linked : 1;
    for (uint32_t i = 0; i < count; ++i) {
        for (unsigned row = 0; row < 3; ++row) {
            unsigned axis = draw->perspective ? row : axes[row];
            for (unsigned col = 0; col < 3; ++col)
                draw->views[i][row][col] = instances[i].rotation[axis][col];
            draw->views[i][row][3] = (float)((center[i][axis] - draw->midpoint[axis]) * scale);
        }
        if (!draw->perspective)
            draw->views[i][2][3] -= 3;
    }
}

static void select_texture_mode(bool textured)
{
    if (textured) {
        GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GX_SetNumTexGens(1);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    } else {
        GX_SetVtxDesc(GX_VA_TEX0, GX_NONE);
        GX_SetNumTexGens(0);
        GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    }
}

static uint32_t batch_end(const PreviewDrawMesh *item, uint32_t first)
{
    int slot = item->texture_slots[first];
    uint32_t end = first + 1;
    while (end < item->mesh->triangle_count && item->texture_slots[end] == slot)
        ++end;
    return end;
}

static void texture_coords(const PreviewTexture *texture, const RifMesh *mesh, uint32_t triangle,
                           unsigned corner, float uv[2])
{
    const RifTriangleMaterial *material = &mesh->materials->triangles[triangle];
    const float *source = mesh->materials->uvs[material->uv].values[material->corner[corner]];
    uv[0] = (source[0] / 65536.0f + 0.5f) / texture->width;
    uv[1] = (source[1] / 65536.0f + 0.5f) / texture->height;
}

static void emit_vertices(const RifMesh *mesh, const PreviewTexture *texture, uint32_t first, uint32_t end)
{
    GX_Begin(GX_TRIANGLES, GX_VTXFMT0, (u16)(3 * (end - first)));
    for (uint32_t i = first; i < end; ++i) {
        for (unsigned corner = 0; corner < 3; ++corner) {
            GX_Position1x16(mesh->triangles[i][corner]);
            if (texture != NULL) {
                float uv[2];
                texture_coords(texture, mesh, i, corner, uv);
                GX_TexCoord2f32(uv[0], uv[1]);
            }
        }
    }
    GX_End();
}

static void draw_batches(const PreviewDrawMesh *item, PreviewTextures *textures, int color, PreviewDrawState *state)
{
    const RifMesh *mesh = item->mesh;
    uint32_t first = 0;
    uint32_t cached = 0;
    while (first < mesh->triangle_count) {
        int slot = item->texture_slots[first];
        PreviewTexture *texture = slot >= 0 ? textures->slots[slot].texture : NULL;
        const PreviewDisplayBatch *display = NULL;
        if (cached < item->display_count && item->display_batches[cached].first == first)
            display = &item->display_batches[cached++];
        uint32_t end = display != NULL ? display->end : batch_end(item, first);
        bool textured = texture != NULL;
        if (state->mode != textured) {
            select_texture_mode(textured);
            state->mode = textured;
            ++state->stats.modes;
        }
        if (textured && state->texture != slot) {
            GX_LoadTexObj(&texture->descriptor, GX_TEXMAP0);
            state->texture = slot;
            ++state->stats.textures;
        }
        if (!textured && state->color != color) {
            static const GXColor colors[] = { {64, 224, 192, 255}, {240, 156, 64, 255} };
            GX_SetChanMatColor(GX_COLOR0A0, colors[color]);
            state->color = color;
            ++state->stats.colors;
        }
        if (display != NULL) {
            GX_CallDispList(display->commands, display->bytes);
            ++state->stats.display_lists;
        } else {
            emit_vertices(mesh, texture, first, end);
        }
        ++state->stats.batches;
        first = end;
    }
}

static PreviewDrawStats draw_instances(PreviewDrawScene *draw, const PreviewCamera *camera)
{
    Mtx view;
    if (camera != NULL)
        avp_preview_camera_view(camera, view);
    PreviewDrawState state = { .mode = -1, .texture = -1, .color = -1 };
    for (uint32_t m = 0; m < draw->mesh_count; ++m) {
        const PreviewDrawMesh *item = &draw->meshes[m];
        float (*last)[3] = NULL;
        for (uint32_t i = item->first; i < item->first + item->instances; ++i) {
            if (draw->destroyed[i] != NULL && *draw->destroyed[i])
                continue;
            float (*array)[3] = draw->poses[i].positions != NULL ? draw->poses[i].positions : item->positions;
            if (array != last) {
                GX_SetArray(GX_VA_POS, array, sizeof array[0]);
                GX_InvVtxCache();
                last = array;
                ++state.stats.arrays;
            }
            if (camera != NULL) {
                Mtx model_view;
                guMtxConcat(view, draw->views[i], model_view);
                GX_LoadPosMtxImm(model_view, GX_PNMTX0);
            } else {
                GX_LoadPosMtxImm(draw->views[i], GX_PNMTX0);
            }
            ++state.stats.matrices;
            draw_batches(item, &draw->textures, i % 2, &state);
        }
    }
    return state.stats;
}

static void draw_aliens(PreviewAliens *aliens, const PreviewDrawScene *world, const PreviewCamera *camera)
{
    if (aliens->actors == NULL)
        return;
    PreviewDrawScene *draw = aliens->draw;
    const float range = (float)(30000 * world->scale);
    for (uint32_t i = 0; i < aliens->actors->count; ++i) {
        const AvpAlien *alien = &aliens->actors->items[i];
        if (alien->state == ALIEN_DEAD)
            continue;
        float relative[3], distance_squared = 0;
        for (unsigned axis = 0; axis < 3; ++axis) {
            relative[axis] = (float)((alien->feet[axis] - world->midpoint[axis]) * world->scale);
            float distance = relative[axis] - camera->position[axis];
            distance_squared += distance * distance;
        }
        if (distance_squared > range * range)
            continue;
        if (alien->state != aliens->selected) {
            if (alien->state == ALIEN_WAITING ||
                !avp_hierarchy_select(draw->model, alien->state == ALIEN_PURSUING ? HMSQT_AlienRun : HMSQT_AlienStand,
                                      alien->state == ALIEN_PURSUING ? ARSS_Standard : ASSS_Attack_Right_Swipe_In))
                avp_hierarchy_select(draw->model, HMSQT_AlienStand, ASSS_Standard);
            aliens->selected = alien->state;
        }
        uint32_t phase = 0;
        if (avp_hierarchy_player_animated(draw->model)) {
            int64_t duration = alien->state == ALIEN_ATTACKING ? aliens->actors->attack_duration :
                               (int64_t)avp_hierarchy_player_duration(draw->model) * 65536 / 1000;
            int64_t time = alien->animation_time;
            if (alien->state != ALIEN_ATTACKING && avp_hierarchy_player_loops(draw->model))
                time %= duration;
            else if (time > duration)
                time = duration;
            phase = (uint32_t)(time * 65536 / duration);
        }
        avp_hierarchy_sample(draw->model, phase);
        float sine = sinf(alien->yaw), cosine = cosf(alien->yaw);
        Mtx model = {{cosine, 0, sine, 0}, {0, 1, 0, 0}, {-sine, 0, cosine, 0}};
        for (unsigned axis = 0; axis < 3; ++axis)
            model[axis][3] = relative[axis];
        for (uint32_t m = 0; m < draw->mesh_count; ++m) {
            const PreviewDrawMesh *item = &draw->meshes[m];
            for (uint32_t part = item->first; part < item->first + item->instances; ++part) {
                const AvpHierarchyPose *pose = avp_hierarchy_player_pose(draw->model, draw->sections[part]);
                Mtx local;
                for (unsigned row = 0; row < 3; ++row) {
                    double center = pose->position[row];
                    for (unsigned col = 0; col < 3; ++col) {
                        local[row][col] = pose->rotation[row][col];
                        center += local[row][col] * item->center[col];
                    }
                    local[row][3] = (float)(center * world->scale);
                }
                guMtxConcat(model, local, draw->views[part]);
            }
        }
        draw_instances(draw, camera);
    }
}

static PreviewDrawStats draw_first_person(GXRModeObj *mode, PreviewDrawScene *world, const PreviewCamera *camera,
                                         PreviewDrawScene *weapon, PreviewAliens *aliens)
{
    PreviewDrawStats stats = draw_instances(world, camera);
    draw_aliens(aliens, world, camera);
    if (weapon != NULL) {
        GX_SetViewport(0, 0, mode->fbWidth, mode->efbHeight, 0, 0.125f);
        draw_instances(weapon, NULL);
        GX_SetViewport(0, 0, mode->fbWidth, mode->efbHeight, 0.125f, 1);
    }
    return stats;
}

static bool update_weapon_view(PreviewDrawScene *weapon, PreviewWeaponPlayback *playback,
                                AvpCombatStatus status, int32_t dt)
{
    if (weapon == NULL)
        return false;
    int clip = status.reload_remaining > 0 ? MHSS_Standard_Reload :
               status.firing ? MHSS_Standard_Fire : MHSS_Stationary;
    bool changed = playback->clip != clip;
    if (changed) {
        playback->selected_clip = avp_hierarchy_select(weapon->model, HMSQT_MarineHUD, clip);
        if (!playback->selected_clip)
            avp_hierarchy_select(weapon->model, HMSQT_MarineHUD, MHSS_Stationary);
        playback->clip = clip;
        playback->elapsed = 0;
        if (playback->selected_clip)
            SYS_Report("AVP arma: sequencia %d\n", clip);
    }
    uint32_t phase = 0;
    if (avp_hierarchy_player_animated(weapon->model)) {
        if (clip == MHSS_Standard_Reload && playback->selected_clip) {
            phase = 65536u - (uint32_t)status.reload_remaining;
        } else {
            uint64_t duration = (uint64_t)avp_hierarchy_player_duration(weapon->model) * 65536 / 1000;
            if (!changed && dt > 0)
                playback->elapsed += (uint32_t)dt;
            if (playback->elapsed >= duration)
                playback->elapsed = avp_hierarchy_player_loops(weapon->model) ? playback->elapsed % duration : duration;
            phase = (uint32_t)(playback->elapsed * 65536 / duration);
        }
    }
    if (!changed && phase == playback->phase)
        return false;
    playback->phase = phase;
    update_model_views(weapon, phase);
    return true;
}

static PreviewHud read_hud(const AvpPlayerMotion *player, AvpCombatStatus status)
{
    return (PreviewHud){ .health = (unsigned)player->health >> 16, .armour = (unsigned)player->armour >> 16,
                         .rounds = status.rounds, .magazines = status.magazines,
                         .kind = player->kind,
                         .reloading = status.reload_remaining > 0 };
}

static bool hud_changed(const PreviewHud *before, const PreviewHud *after)
{
    return before->health != after->health || before->armour != after->armour ||
           before->rounds != after->rounds || before->magazines != after->magazines ||
           before->reloading != after->reloading;
}

static float stick_axis(int value, int range)
{
    const float deadzone = 0.16f;
    if (range <= 0)
        return 0;
    float scaled = fminf(1, fabsf((float)value / range));
    float magnitude = fmaxf(0, scaled - deadzone) / (1 - deadzone);
    return value < 0 ? -magnitude : magnitude;
}

static PreviewMotion read_motion(bool gamecube)
{
    if (gamecube) {
        u16 held = PAD_ButtonsHeld(PAD_CHAN0);
        return (PreviewMotion){
            .strafe = stick_axis(PAD_StickX(PAD_CHAN0), 80),
            .forward = stick_axis(PAD_StickY(PAD_CHAN0), 80),
            .turn = stick_axis(PAD_SubStickX(PAD_CHAN0), 65),
            .look_up = stick_axis(PAD_SubStickY(PAD_CHAN0), 65),
            .rise = (held & PAD_BUTTON_Y ? 1 : 0) - (held & PAD_BUTTON_X ? 1 : 0)
        };
    }
    u32 type;
    if (WPAD_Probe(WPAD_CHAN_0, &type) != WPAD_ERR_NONE || type != WPAD_EXP_NUNCHUK)
        return (PreviewMotion){ 0 };
    const WPADData *remote = WPAD_Data(WPAD_CHAN_0);
    if (remote == NULL || remote->err != WPAD_ERR_NONE || remote->exp.type != WPAD_EXP_NUNCHUK)
        return (PreviewMotion){ 0 };
    const joystick_t *stick = &remote->exp.nunchuk.js;
    int x = (int)stick->pos.x - stick->center.x;
    int y = (int)stick->pos.y - stick->center.y;
    u32 held = WPAD_ButtonsHeld(WPAD_CHAN_0);
    return (PreviewMotion){
        .strafe = stick_axis(x, x < 0 ? stick->center.x - stick->min.x : stick->max.x - stick->center.x),
        .forward = stick_axis(y, y < 0 ? stick->center.y - stick->min.y : stick->max.y - stick->center.y),
        .turn = (held & WPAD_BUTTON_RIGHT ? 1 : 0) - (held & WPAD_BUTTON_LEFT ? 1 : 0),
        .look_up = (held & WPAD_BUTTON_UP ? 1 : 0) - (held & WPAD_BUTTON_DOWN ? 1 : 0),
        .rise = (held & WPAD_NUNCHUK_BUTTON_C ? 1 : 0) - (held & WPAD_NUNCHUK_BUTTON_Z ? 1 : 0)
    };
}

static void position_camera(PreviewCamera *camera, const PreviewDrawScene *draw, const int32_t feet[3],
                            AvpPlayerKind kind, bool crouched)
{
    for (unsigned i = 0; i < 3; ++i)
        camera->position[i] = (float)((feet[i] - draw->midpoint[i]) * draw->scale);
    camera->position[1] += (float)(avp_player_eye_height(kind, crouched) * draw->scale);
}

static void overlay_quad(float left, float top, float right, float bottom)
{
    GX_Position2f32(left, top);
    GX_Position2f32(right, top);
    GX_Position2f32(right, bottom);
    GX_Position2f32(left, bottom);
}

typedef enum { OVERLAY_RETICLE, OVERLAY_PAUSE, OVERLAY_DEATH } PreviewOverlay;

static void draw_overlay_text(const char *text, float center, float top, float pixel)
{
    static const uint8_t glyphs[91][7] = {
        ['A'] = {14, 17, 17, 31, 17, 17, 17},
        ['C'] = {14, 17, 16, 16, 16, 17, 14},
        ['D'] = {30, 17, 17, 17, 17, 17, 30},
        ['E'] = {31, 16, 16, 30, 16, 16, 31},
        ['G'] = {14, 17, 16, 23, 17, 17, 14},
        ['I'] = {31, 4, 4, 4, 4, 4, 31},
        ['M'] = {17, 27, 21, 21, 17, 17, 17},
        ['N'] = {17, 25, 21, 19, 17, 17, 17},
        ['O'] = {14, 17, 17, 17, 17, 17, 14},
        ['R'] = {30, 17, 17, 30, 20, 18, 17},
        ['S'] = {15, 16, 16, 14, 1, 1, 30},
        ['T'] = {31, 4, 4, 4, 4, 4, 4},
        ['U'] = {17, 17, 17, 17, 17, 17, 14},
        ['0'] = {14, 17, 19, 21, 25, 17, 14},
        ['1'] = {4, 12, 4, 4, 4, 4, 14},
        ['2'] = {14, 17, 1, 2, 4, 8, 31},
        ['3'] = {30, 1, 1, 14, 1, 1, 30},
        ['4'] = {2, 6, 10, 18, 31, 2, 2},
        ['5'] = {31, 16, 16, 30, 1, 1, 30},
        ['6'] = {14, 16, 16, 30, 17, 17, 14},
        ['7'] = {31, 1, 2, 4, 8, 8, 8},
        ['8'] = {14, 17, 17, 14, 17, 17, 14},
        ['9'] = {14, 17, 17, 15, 1, 1, 14},
        ['/'] = {1, 2, 2, 4, 8, 8, 16}
    };
    float left = center - ((float)strlen(text) * 6 - 1) * pixel / 2;
    unsigned count = 0;
    for (const char *letter = text; *letter != '\0'; ++letter) {
        if (*letter != ' ') {
            for (unsigned row = 0; row < 7; ++row)
                count += __builtin_popcount(glyphs[(unsigned char)*letter][row]);
        }
    }
    GX_Begin(GX_QUADS, GX_VTXFMT1, (u16)(4 * count));
    for (; *text != '\0'; ++text, left += 6 * pixel) {
        if (*text == ' ')
            continue;
        const uint8_t *glyph = glyphs[(unsigned char)*text];
        for (unsigned row = 0; row < 7; ++row) {
            for (unsigned col = 0; col < 5; ++col) {
                float x = left + col * pixel, y = top - row * pixel;
                if ((glyph[row] & (16 >> col)) != 0)
                    overlay_quad(x, y, x + pixel, y - pixel);
            }
        }
    }
    GX_End();
}

static void draw_hud_panels(const PreviewHud *hud, float aspect)
{
    float left = -aspect + 0.06f, right = aspect - 0.06f;
    GX_SetChanMatColor(GX_COLOR0A0, (GXColor){12, 24, 36, 255});
    GX_Begin(GX_QUADS, GX_VTXFMT1, 8);
    overlay_quad(left, -0.72f, left + 0.94f, -0.95f);
    overlay_quad(right - 1.05f, -0.72f, right, -0.95f);
    GX_End();
    GX_SetChanMatColor(GX_COLOR0A0, (GXColor){240, 240, 240, 255});
    char text[26];
    snprintf(text, sizeof text, "SAUDE %03u", hud->health);
    draw_overlay_text(text, left + 0.47f, -0.74f, 0.012f);
    snprintf(text, sizeof text, "ARMADURA %03u", hud->armour);
    draw_overlay_text(text, left + 0.47f, -0.85f, 0.012f);
    snprintf(text, sizeof text, "MUNICAO %03u/%02u", hud->rounds, hud->magazines);
    draw_overlay_text(text, right - 0.525f, -0.74f, 0.012f);
    if (hud->reloading)
        draw_overlay_text("RECARREGANDO", right - 0.525f, -0.85f, 0.012f);
}

static void draw_overlay(Mtx44 scene_projection, float aspect, PreviewOverlay overlay, const PreviewHud *hud)
{
    Mtx44 projection;
    Mtx identity;
    guOrtho(projection, 1, -1, -aspect, aspect, 0, 1);
    guMtxIdentity(identity);
    GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
    GX_LoadPosMtxImm(identity, GX_PNMTX0);
    GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
    GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
    select_texture_mode(false);
    if (overlay != OVERLAY_RETICLE) {
        float width = overlay == OVERLAY_DEATH ? 0.77f : 0.18f;
        float height = overlay == OVERLAY_DEATH ? 0.29f : 0.18f;
        GX_SetChanMatColor(GX_COLOR0A0, (GXColor){12, 24, 36, 255});
        GX_Begin(GX_QUADS, GX_VTXFMT1, 4);
        overlay_quad(-width, height, width, -height);
        GX_End();
    }
    GX_SetChanMatColor(GX_COLOR0A0, (GXColor){240, 240, 240, 255});
    if (overlay == OVERLAY_PAUSE) {
        GX_Begin(GX_QUADS, GX_VTXFMT1, 8);
        overlay_quad(-0.092f, 0.09f, -0.03f, -0.09f);
        overlay_quad(0.03f, 0.09f, 0.092f, -0.09f);
        GX_End();
    } else if (overlay == OVERLAY_DEATH) {
        draw_overlay_text(hud->kind == AVP_PLAYER_PREDATOR ? "PREDATOR MORTO" : "MARINE MORTO", 0, 0.19f, 0.018f);
        draw_overlay_text("A REINICIA", 0, -0.045f, 0.015f);
    } else {
        GX_Begin(GX_QUADS, GX_VTXFMT1, 16);
        overlay_quad(-0.055f, 0.004f, -0.020f, -0.004f);
        overlay_quad(0.020f, 0.004f, 0.055f, -0.004f);
        overlay_quad(-0.004f, 0.055f, 0.004f, 0.020f);
        overlay_quad(-0.004f, -0.020f, 0.004f, -0.055f);
        GX_End();
        if (hud != NULL)
            draw_hud_panels(hud, aspect);
    }
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetVtxDesc(GX_VA_POS, GX_INDEX16);
    GX_LoadProjectionMtx(scene_projection, GX_PERSPECTIVE);
}

static void present_frame(void **front, void **back, uint64_t *wait_ticks)
{
    GX_CopyDisp(*back, GX_TRUE);
    uint64_t before_wait = wait_ticks != NULL ? gettime() : 0;
    GX_DrawDone();
    if (wait_ticks != NULL)
        *wait_ticks = gettime() - before_wait;
    VIDEO_SetNextFramebuffer(*back);
    VIDEO_Flush();
    void *swap = *front;
    *front = *back;
    *back = swap;
}

static void report_hud(GXRModeObj *mode, float aspect, const PreviewHud *hud, bool weapon)
{
    GX_DrawDone();
    GXColor digit, weapon_pixel = {0};
    float panel = aspect - 0.06f - 0.525f;
    float units_digit = panel - (14 * 6 - 1) * 0.006f + 60.5f * 0.012f;
    u16 x = (u16)((0.5f + units_digit / (2 * aspect)) * mode->fbWidth);
    GX_PeekARGB(x, (u16)(0.903f * mode->efbHeight), &digit);
    if (weapon)
        GX_PeekARGB(mode->fbWidth * 78 / 100, mode->efbHeight * 73 / 100, &weapon_pixel);
    SYS_Report("AVP HUD: saude %u, armadura %u, municao %u/%u, recarga %d, pixel %u,%u,%u, arma %u,%u,%u\n",
               hud->health, hud->armour, hud->rounds, hud->magazines, hud->reloading,
               (unsigned)digit.r, (unsigned)digit.g, (unsigned)digit.b,
               (unsigned)weapon_pixel.r, (unsigned)weapon_pixel.g, (unsigned)weapon_pixel.b);
}

static void report_weapon_aim(GXRModeObj *mode)
{
    GX_DrawDone();
    GXColor color;
    GX_PeekARGB(mode->fbWidth * 78 / 100, mode->efbHeight * 73 / 100, &color);
    SYS_Report("AVP arma: pixel ao virar %u,%u,%u\n", (unsigned)color.r, (unsigned)color.g, (unsigned)color.b);
}

static bool animate_model(GXRModeObj *mode, void *framebuffer, PreviewDrawScene *draw)
{
    void *alternate = memalign(32, VIDEO_GetFrameBufferSize(mode));
    if (alternate == NULL)
        return false;
    void *front = framebuffer;
    void *back = MEM_K0_TO_K1(alternate);
    uint32_t duration = avp_hierarchy_player_duration(draw->model);
    bool loops = avp_hierarchy_player_loops(draw->model);
    uint32_t started = GetTickCount(), previous_phase = 0;
    bool sampled_middle = false, sampled_loop = false;
    SYS_Report("AVP modelo: %" PRIu32 " partes desenhadas, %" PRIu32 " ms, ciclo %d, %zu bytes de posicoes\n",
               draw->linked, duration, loops, draw->gx_bytes);
    for (;;) {
        WPAD_ScanPads();
        PAD_ScanPads();
        if ((WPAD_ButtonsDown(WPAD_CHAN_0) & WPAD_BUTTON_HOME) || (PAD_ButtonsDown(PAD_CHAN0) & PAD_BUTTON_START))
            break;
        uint32_t elapsed = GetTickCount() - started;
        uint32_t offset = loops ? elapsed % duration : (elapsed < duration ? elapsed : duration);
        uint32_t phase = (uint32_t)((uint64_t)offset * 65536 / duration);
        if (phase != previous_phase) {
            previous_phase = phase;
            update_model_views(draw, phase);
            draw_instances(draw, NULL);
            bool middle = !sampled_middle && phase >= 32768 && elapsed < duration;
            bool loop = loops && !sampled_loop && elapsed >= duration && phase < 8192;
            if (middle || loop) {
                GX_DrawDone();
                GXColor color;
                GX_PeekARGB(mode->fbWidth / 2, mode->efbHeight / 2, &color);
                SYS_Report("AVP modelo: %s fase %" PRIu32 ", pixel central %u,%u,%u\n",
                           middle ? "metade" : "repeticao", phase,
                           (unsigned)color.r, (unsigned)color.g, (unsigned)color.b);
                sampled_middle |= middle;
                sampled_loop |= loop;
            }
            present_frame(&front, &back, NULL);
        }
        VIDEO_WaitVSync();
    }
    VIDEO_SetNextFramebuffer(framebuffer);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    free(alternate);
    SYS_Report("AVP modelo: saida da animacao\n");
    return true;
}

static bool navigate(GXRModeObj *mode, void *framebuffer, PreviewDrawScene *draw, PreviewCamera *camera,
                     AvpCollisionWorld *collision, const RifPlayerStart *start, AvpInteractions *interactions,
                     AvpCombat *combat, const RifDeathVolumes *hazards, PreviewDrawScene *weapon,
                     PreviewAliens *aliens, Mtx44 projection, float aspect, const char *root,
                     AvpLevelSelection selection, AvpMemoryTrace *memory, AvpPlayerKind kind)
{
    void *alternate = memalign(32, VIDEO_GetFrameBufferSize(mode));
    if (alternate == NULL)
        return false;
    void *back = MEM_K0_TO_K1(alternate);
    void *front = framebuffer;
    PreviewLookOptions look = { .sensitivity_percent = 100 };
    char path[256];
    int path_length = snprintf(path, sizeof path, "%s/wii-controls.cfg", root);
    if (path_length >= 0 && (size_t)path_length < sizeof path) {
        FILE *stream = fopen(path, "rb");
        if (stream != NULL) {
            if (!avp_preview_camera_options(stream, &look))
                SYS_Report("AVP camera: wii-controls.cfg invalido, usando padrao\n");
            fclose(stream);
        }
    }
    SYS_Report("AVP camera: sensibilidade %u%%, inversao vertical %d\n",
               look.sensitivity_percent, look.invert_y);
    const float turn_scale = look.sensitivity_percent / 100.0f;
    const float pitch_scale = look.invert_y ? -turn_scale : turn_scale;
    u32 standard = VIDEO_GetCurrentTvMode();
    bool pal50 = standard == VI_PAL || standard == VI_DEBUG_PAL;
    AvpFrameProfile *profile = avp_frame_profile_open(root, pal50 ? 20000 : 16667);
    if (memory != NULL)
        avp_memory_report("interativa", memory);
    ResetFrameCounter();
    PreviewCamera initial_camera = *camera;
    bool logged_movement = false;
    bool last_gamecube = false;
    AvpPlayerMotion player;
    PreviewHud hud = {0};
    PreviewWeaponPlayback playback = { .clip = MHSS_Stationary };
    bool sampled_hud = false, sampled_shot = false, sampled_reload = false, sampled_refill = false;
    bool sampled_damage = false;
    bool sampled_aim = false;
    bool sampled_alien = false;
    if (collision != NULL) {
        avp_player_spawn(&player, collision, start->position, kind);
        hud = read_hud(&player, avp_combat_status(combat));
        SYS_Report("AVP modulo: inicio %" PRId32 "\n", player.module_id);
    }
    const PreviewHud initial_hud = hud;
    double fraction_x = 0, fraction_z = 0;
    bool jump_was_held = false;
    bool paused = false;
    uint32_t paused_at = 0;
    bool stand_was_blocked = false;
    bool awaiting_landing = true;
    bool measured_view = false;
    bool measured_animation = false;
    unsigned seen_contacts = 0;
    int last_hazard = -1;
    float speed = collision != NULL ? (float)(avp_player_move_speed(kind) * draw->scale) : 0.8f;
    avp_music_open(root, selection);
    for (;;) {
        if (!paused && (collision == NULL || player.health != 0))
            avp_music_update();
        WPAD_ScanPads();
        u32 connected_pads = PAD_ScanPads();
        bool gamecube = (connected_pads & (1u << PAD_CHAN0)) != 0;
        if (gamecube != last_gamecube) {
            SYS_Report("AVP camera: GameCube %s\n", gamecube ? "conectado" : "desconectado");
            last_gamecube = gamecube;
            logged_movement = false;
        }
        u32 remote_down = WPAD_ButtonsDown(WPAD_CHAN_0);
        u32 cube_down = gamecube ? PAD_ButtonsDown(PAD_CHAN0) : 0;
        if ((remote_down & WPAD_BUTTON_HOME) || (cube_down & PAD_BUTTON_START))
            break;
        u32 held = gamecube ? PAD_ButtonsHeld(PAD_CHAN0) : WPAD_ButtonsHeld(WPAD_CHAN_0);
        bool jump_held = collision != NULL &&
                         (held & (gamecube ? PAD_BUTTON_Y : WPAD_NUNCHUK_BUTTON_C)) != 0;
        bool jump = jump_held && !jump_was_held;
        jump_was_held = jump_held;
        bool operate = gamecube ? (cube_down & PAD_BUTTON_A) != 0 : (remote_down & WPAD_BUTTON_A) != 0;
        if (collision != NULL && player.health == 0) {
            if (operate) {
                avp_player_spawn(&player, collision, start->position, kind);
                avp_interactions_reset(interactions);
                avp_combat_reset(combat);
                avp_aliens_reset(aliens->actors);
                avp_audio_pause(false);
                update_poses(draw);
                *camera = initial_camera;
                fraction_x = fraction_z = 0;
                awaiting_landing = true;
                stand_was_blocked = false;
                seen_contacts = 0;
                last_hazard = -1;
                AvpCombatStatus status = avp_combat_status(combat);
                hud = read_hud(&player, status);
                update_weapon_view(weapon, &playback, status, 0);
                ResetFrameCounter();
                SYS_Report("AVP vida: reinicio em (%" PRId32 ",%" PRId32 ",%" PRId32
                           "), modulo %" PRId32 ", saude %d, armadura %d\n",
                           player.feet[0], player.feet[1], player.feet[2], player.module_id,
                           player.health >> 16, player.armour >> 16);
                draw_first_person(mode, draw, camera, weapon, aliens);
                if (combat != NULL)
                    draw_overlay(projection, aspect, OVERLAY_RETICLE, &hud);
                present_frame(&front, &back, NULL);
            }
            VIDEO_WaitVSync();
            continue;
        }
        if ((cube_down & PAD_TRIGGER_Z) || (remote_down & WPAD_BUTTON_PLUS)) {
            paused = !paused;
            avp_audio_pause(paused);
            uint32_t now = GetTickCount();
            if (paused) {
                paused_at = now;
                SYS_Report("AVP pausa: congelou no quadro %d\n", GlobalFrameCounter);
            } else {
                avp_rebase_frame_counter_at(now);
                SYS_Report("AVP pausa: retomou no quadro %d apos %" PRIu32 " ms\n",
                           GlobalFrameCounter, now - paused_at);
            }
            draw_first_person(mode, draw, camera, weapon, aliens);
            if (paused || combat != NULL)
                draw_overlay(projection, aspect, paused ? OVERLAY_PAUSE : OVERLAY_RETICLE, &hud);
            if (paused) {
                GX_DrawDone();
                GXColor bar, background;
                u16 bar_x = (u16)((0.5f - 0.061f / (2 * aspect)) * mode->fbWidth);
                GX_PeekARGB(bar_x, mode->efbHeight / 2, &bar);
                GX_PeekARGB(mode->fbWidth / 2, mode->efbHeight / 2, &background);
                SYS_Report("AVP pausa: indicador %u,%u,%u sobre %u,%u,%u\n",
                           (unsigned)bar.r, (unsigned)bar.g, (unsigned)bar.b,
                           (unsigned)background.r, (unsigned)background.g, (unsigned)background.b);
            }
            present_frame(&front, &back, NULL);
            VIDEO_WaitVSync();
            continue;
        }
        if (paused) {
            VIDEO_WaitVSync();
            continue;
        }
        PreviewMotion motion = read_motion(gamecube);
        motion.turn *= turn_scale;
        motion.look_up *= pitch_scale;
        if (collision != NULL)
            motion.rise = 0;
        bool record = profile != NULL && avp_frame_profile_recording(profile);
        uint64_t start_frame = record ? gettime() : 0;
        FrameCounterHandler();
        float seconds = (float)NormalFrameTime / 65536.0f;
        PreviewCamera previous = *camera;
        if (collision != NULL) {
            bool crouch_held = (held & (gamecube ? PAD_BUTTON_X : WPAD_NUNCHUK_BUTTON_Z)) != 0;
            bool was_crouched = player.crouched;
            avp_player_update_stance(&player, collision, crouch_held);
            bool stand_blocked = !crouch_held && player.crouched;
            if (was_crouched != player.crouched || (stand_blocked && !stand_was_blocked)) {
                const char *stance = stand_blocked ? "sem espaco" : (player.crouched ? "agachado" : "em pe");
                SYS_Report("AVP postura: %s em X=%" PRId32 ", olhos %" PRId32 "\n",
                           stance, player.feet[0], avp_player_eye_height(kind, player.crouched));
            }
            stand_was_blocked = stand_blocked;
            avp_player_update_input(&player, &motion.forward, &motion.strafe, NormalFrameTime);
            if (kind == AVP_PLAYER_PREDATOR && player.crouched)
                motion.turn *= 0.5f;
        }
        bool control_moved = avp_preview_camera_step(camera, &motion, seconds, speed);
        bool animated = false;
        bool destroyed = false;
        bool died = false;
        bool interface_changed = false;
        bool aliens_changed = false;
        if (collision != NULL) {
            Mtx view;
            if (interactions != NULL || combat != NULL)
                avp_preview_camera_view(camera, view);
            if (interactions != NULL)
                animated = avp_interactions_step(interactions, &player, view, NormalFrameTime, operate);
            double delta_x = (camera->position[0] - previous.position[0]) / draw->scale + fraction_x;
            double delta_z = (camera->position[2] - previous.position[2]) / draw->scale + fraction_z;
            int32_t x = (int32_t)lround(delta_x), z = (int32_t)lround(delta_z);
            fraction_x = delta_x - x;
            fraction_z = delta_z - z;
            int32_t last_module = player.module_id;
            bool jumping = jump && player.can_jump;
            unsigned contacts = avp_player_step(&player, collision, x, z, NormalFrameTime, jump);
            contacts &= ~AVP_COLLISION_FLAT_FLOOR;
            if ((contacts & ~seen_contacts) != 0) {
                SYS_Report("AVP colisao: contato %u em (%" PRId32 ",%" PRId32 ",%" PRId32 ")\n",
                           contacts, player.feet[0], player.feet[1], player.feet[2]);
                seen_contacts |= contacts;
            }
            if (player.module_id != last_module)
                SYS_Report("AVP modulo: %" PRId32 " -> %" PRId32 "\n", last_module, player.module_id);
            if (jumping && player.vertical_speed < 0) {
                SYS_Report("AVP fisica: salto em %" PRId32 "\n", player.feet[1]);
                awaiting_landing = true;
            }
            if (awaiting_landing && player.grounded) {
                SYS_Report("AVP fisica: apoio em %" PRId32 ", modulo %" PRId32 "\n",
                           player.feet[1], player.module_id);
                awaiting_landing = false;
            }
            position_camera(camera, draw, player.feet, kind, player.crouched);
            aliens_changed = avp_aliens_step(aliens->actors, collision, &player, NormalFrameTime);
            if (hazards->count != 0) {
                int hazard = avp_player_apply_hazards(&player, hazards, contacts, NormalFrameTime);
                if (hazard >= 0 && hazard != last_hazard)
                    SYS_Report("AVP dano: volume %d, saude %d\n", hazard, player.health >> 16);
                last_hazard = hazard;
            }
            died = player.health == 0;
            if (died) {
                avp_audio_pause(true);
                SYS_Report("AVP vida: morreu no modulo %" PRId32 ", quadro %d\n",
                           player.module_id, GlobalFrameCounter);
            }
            if (combat != NULL && !died) {
                bool fire = (held & (gamecube ? PAD_TRIGGER_R : WPAD_BUTTON_B)) != 0;
                destroyed = avp_combat_step(combat, collision, &player, aliens->actors, view, NormalFrameTime, fire);
                AvpCombatStatus status = avp_combat_status(combat);
                PreviewHud current = read_hud(&player, status);
                interface_changed = hud_changed(&hud, &current);
                hud = current;
                interface_changed |= update_weapon_view(weapon, &playback, status, NormalFrameTime);
            }
        }
        if (animated)
            update_poses(draw);
        AvpFrameTiming timing = {0};
        if (record) {
            timing.simulation = gettime() - start_frame;
            timing.work = timing.simulation;
        }
        if (animated || destroyed || died || interface_changed || aliens_changed ||
            memcmp(previous.position, camera->position, sizeof camera->position) != 0 ||
            previous.yaw != camera->yaw || previous.pitch != camera->pitch) {
            bool measure = animated ? !measured_animation : !measured_view;
            uint64_t start_draw = measure || record ? gettime() : 0;
            PreviewDrawStats stats = draw_first_person(mode, draw, camera, died ? NULL : weapon, aliens);
            if (combat != NULL || died)
                draw_overlay(projection, aspect, died ? OVERLAY_DEATH : OVERLAY_RETICLE, &hud);
            if (record)
                timing.submission = gettime() - start_draw;
            bool first_shot = !sampled_shot && hud.rounds < initial_hud.rounds && !hud.reloading;
            bool first_reload = !sampled_reload && hud.reloading;
            bool first_refill = sampled_reload && !sampled_refill && !hud.reloading;
            bool first_damage = !sampled_damage && hud.health < initial_hud.health;
            bool probe_hud = !died && combat != NULL &&
                             (!sampled_hud || first_shot || first_reload || first_refill || first_damage);
            bool probe_aim = !died && weapon != NULL && !sampled_aim && playback.clip == MHSS_Stationary &&
                             camera->yaw != previous.yaw;
            bool probe_alien = !sampled_alien && aliens->actors != NULL && aliens->actors->items[0].state == ALIEN_ATTACKING;
            if (probe_hud) {
                report_hud(mode, aspect, &hud, weapon != NULL);
                sampled_hud = true;
                sampled_shot |= first_shot;
                sampled_reload |= first_reload;
                sampled_refill |= first_refill;
                sampled_damage |= first_damage;
            }
            if (probe_aim) {
                report_weapon_aim(mode);
                sampled_aim = true;
            }
            if (probe_alien) {
                GX_DrawDone();
                GXColor color;
                GX_PeekARGB(mode->fbWidth / 2, mode->efbHeight / 2, &color);
                SYS_Report("AVP alien: pixel em ataque %u,%u,%u\n",
                           (unsigned)color.r, (unsigned)color.g, (unsigned)color.b);
                sampled_alien = true;
            }
            if (died) {
                GX_DrawDone();
                GXColor letter, background;
                u16 letter_x = (u16)((0.5f - 0.630f / (2 * aspect)) * mode->fbWidth);
                u16 letter_y = (u16)(0.4095f * mode->efbHeight);
                GX_PeekARGB(letter_x, letter_y, &letter);
                GX_PeekARGB(mode->fbWidth / 2, mode->efbHeight / 2, &background);
                SYS_Report("AVP vida: tela %u,%u,%u sobre %u,%u,%u\n",
                           (unsigned)letter.r, (unsigned)letter.g, (unsigned)letter.b,
                           (unsigned)background.r, (unsigned)background.g, (unsigned)background.b);
            }
            uint64_t submission = measure ? gettime() - start_draw : 0;
            uint64_t wait_ticks = 0;
            present_frame(&front, &back, measure || record ? &wait_ticks : NULL);
            if (record) {
                timing.drew = true;
                timing.diagnostic = probe_hud || probe_aim || probe_alien || died;
                timing.gx_wait = wait_ticks;
                timing.work = gettime() - start_frame;
            }
            if (destroyed)
                SYS_Report("AVP GX: apos destruicao, %" PRIu32 " lotes\n", stats.batches);
            if (measure) {
                SYS_Report("AVP GX: %s, submissao %" PRIu64 " us; espera GX_DrawDone %" PRIu64
                           " us; %" PRIu32 " lotes\n", animated ? "animacao" : "vista",
                           (uint64_t)ticks_to_microsecs(submission),
                           (uint64_t)ticks_to_microsecs(wait_ticks), stats.batches);
                if (animated)
                    measured_animation = true;
                else
                    measured_view = true;
            }
            if (control_moved && !logged_movement) {
                SYS_Report("AVP camera: controle %s atualizou o quadro\n", gamecube ? "GameCube" : "Nunchuk");
                logged_movement = true;
            }
        }
        if (record)
            avp_frame_profile_record(profile, &timing);
        VIDEO_WaitVSync();
    }
    VIDEO_SetNextFramebuffer(framebuffer);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    free(alternate);
    avp_frame_profile_close(profile);
    avp_music_close();
    SYS_Report("AVP camera: angulos finais %ld, %ld mrad, deslocamento XZ %ld, %ld\n",
               lroundf(remainderf(camera->yaw - initial_camera.yaw, 6.2831853f) * 1000),
               lroundf((camera->pitch - initial_camera.pitch) * 1000),
               lroundf((camera->position[0] - initial_camera.position[0]) * 1000),
               lroundf((camera->position[2] - initial_camera.position[2]) * 1000));
    SYS_Report("AVP camera: saida da previa\n");
    return true;
}

static void release_draw_scene(PreviewDrawScene *draw)
{
    if (draw == NULL)
        return;
    for (uint32_t i = 0; i < draw->mesh_count; ++i)
        free(draw->meshes[i].display_batches);
    free(draw->position_data);
    free(draw->texture_slots);
    free(draw->model);
    free(draw);
}

static bool allocate_draw_buffers(PreviewDrawScene *draw)
{
    draw->position_data = memalign(ARRAY_ALIGNMENT, draw->gx_bytes);
    draw->texture_slots = malloc(draw->triangles);
    return draw->position_data != NULL && draw->texture_slots != NULL;
}

static void load_draw_textures(PreviewDrawScene *draw, const char *root, uint32_t budget,
                               PreviewTextureCache *cache, AvpAssetCatalog *catalog)
{
    draw->textures.budget = budget;
    for (uint32_t i = 0; i < draw->mesh_count; ++i) {
        PreviewDrawMesh *item = &draw->meshes[i];
        avp_preview_load_textures(&draw->textures, item->texture_slots, item->mesh->materials,
                                  item->mesh->triangle_count, root, cache, catalog);
    }
}

static size_t align_gx(size_t bytes)
{
    return (bytes + ARRAY_ALIGNMENT - 1) & ~(ARRAY_ALIGNMENT - 1);
}

static size_t display_bytes(uint32_t triangles, bool textured)
{
    size_t vertex_bytes = sizeof(uint16_t) + (textured ? sizeof(float[2]) : 0);
    return align_gx(DISPLAY_HEADER_BYTES + 3 * triangles * vertex_bytes);
}

static void write_display_batch(unsigned char *commands, size_t bytes, const RifMesh *mesh,
                                const PreviewTexture *texture, uint32_t first, uint32_t end)
{
    memset(commands, 0, bytes);
    /* The GX stream uses big-endian words, as does the Wii CPU. Zero padding is GX NOP. */
    const uint16_t vertices = (uint16_t)(3 * (end - first));
    commands[0] = GX_TRIANGLES | GX_VTXFMT0;
    memcpy(commands + 1, &vertices, sizeof vertices);
    unsigned char *cursor = commands + DISPLAY_HEADER_BYTES;
    for (uint32_t i = first; i < end; ++i) {
        for (unsigned corner = 0; corner < 3; ++corner) {
            memcpy(cursor, &mesh->triangles[i][corner], sizeof(uint16_t));
            cursor += sizeof(uint16_t);
            if (texture != NULL) {
                float uv[2];
                texture_coords(texture, mesh, i, corner, uv);
                memcpy(cursor, uv, sizeof uv);
                cursor += sizeof uv;
            }
        }
    }
}

static void prepare_display_lists(PreviewDrawScene *draw, size_t *budget)
{
    for (uint32_t m = 0; m < draw->mesh_count; ++m) {
        PreviewDrawMesh *item = &draw->meshes[m];
        if (item->mesh->triangle_count < MIN_DISPLAY_TRIANGLES)
            continue;
        size_t commands_bytes = 0;
        uint32_t count = 0;
        for (uint32_t first = 0; first < item->mesh->triangle_count;) {
            uint32_t end = batch_end(item, first);
            if (end - first >= MIN_DISPLAY_TRIANGLES) {
                size_t bytes = display_bytes(end - first, item->texture_slots[first] >= 0);
                if (commands_bytes + bytes + align_gx((count + 1) * sizeof(PreviewDisplayBatch)) > *budget)
                    break;
                commands_bytes += bytes;
                ++count;
            }
            first = end;
        }
        if (count == 0)
            continue;
        size_t metadata_bytes = align_gx(count * sizeof(PreviewDisplayBatch));
        size_t total_bytes = metadata_bytes + commands_bytes;
        void *memory = memalign(ARRAY_ALIGNMENT, total_bytes);
        if (memory == NULL)
            continue;
        item->display_batches = memory;
        item->display_count = count;
        unsigned char *commands = (unsigned char *)memory + metadata_bytes;
        unsigned char *cursor = commands;
        for (uint32_t first = 0, batch = 0; batch < count;) {
            uint32_t end = batch_end(item, first);
            if (end - first >= MIN_DISPLAY_TRIANGLES) {
                int slot = item->texture_slots[first];
                const PreviewTexture *texture = slot >= 0 ? draw->textures.slots[slot].texture : NULL;
                size_t bytes = display_bytes(end - first, texture != NULL);
                write_display_batch(cursor, bytes, item->mesh, texture, first, end);
                item->display_batches[batch++] = (PreviewDisplayBatch){ cursor, bytes, first, end };
                cursor += bytes;
            }
            first = end;
        }
        DCFlushRange(commands, commands_bytes);
        *budget -= total_bytes;
    }
}

static PreviewDrawScene *prepare_actor_model(const PreviewModelAssets *assets, const char *root,
                                              const char *name, int sequence, int sub_sequence, double world_scale,
                                              size_t *display_budget, PreviewTextureCache *texture_cache,
                                              AvpAssetCatalog *catalog)
{
    if (assets->meshes.count == 0)
        return NULL;
    PreviewDrawScene *weapon = calloc(1, sizeof *weapon);
    if (weapon == NULL)
        return NULL;
    weapon->model = avp_hierarchy_create_named_player(&assets->hierarchies, &assets->meshes, name,
                                                       sequence, sub_sequence);
    if (weapon->model == NULL) {
        release_draw_scene(weapon);
        return NULL;
    }
    weapon->camera_attached = world_scale == 0;
    weapon->world_model_scale = world_scale;
    if (weapon->camera_attached)
        avp_hierarchy_camera_anchor(weapon->model, weapon->anchor);
    collect_scene(weapon, &assets->meshes, NULL, NULL, NULL, NULL);
    if (!allocate_draw_buffers(weapon)) {
        release_draw_scene(weapon);
        return NULL;
    }
    prepare_scene(weapon, NULL, NULL, NULL);
    load_draw_textures(weapon, root, 512 * 1024, texture_cache, catalog);
    prepare_display_lists(weapon, display_budget);
    return weapon;
}

static bool texture_marker(const char *root, const char *name)
{
    AssetSource source;
    if (avp_open_loose_asset(root, name, &source) != FASTFILE_FOUND)
        return false;
    avp_close_asset(&source);
    return true;
}

static u32 xfb_line_count(u32 efb_height, u32 divisor)
{
    u32 lines = 1 + ((efb_height - 1) * 256u) / divisor;
    if (divisor > 128 && divisor < 256) {
        while (divisor & 1)
            divisor >>= 1;
        if (efb_height % divisor == 0)
            ++lines;
    }
    return lines;
}

static u32 configure_display_copy(const GXRModeObj *mode)
{
    GX_SetDispCopySrc(0, 0, mode->fbWidth, mode->efbHeight);
    /* GX stores the reciprocal scale in units of 1/256. Round toward an
       in-bounds copy, including the PE's extra-line case. */
    u32 divisor = (mode->efbHeight - 1) * 256u / mode->xfbHeight + 1;
    u32 lines = xfb_line_count(mode->efbHeight, divisor);
    while (lines > mode->xfbHeight)
        lines = xfb_line_count(mode->efbHeight, ++divisor);
    GX_SetDispCopyYScale(256.0f / (divisor + 0.25f));
    GX_SetDispCopyDst(mode->fbWidth, lines);
    return lines;
}

static GXRModeObj configure_preview_video(const GXRModeObj *preferred, const char *root)
{
    GXRModeObj mode = *preferred;
    bool sharp = texture_marker(root, "wii-video-copy-sharp");
    if (texture_marker(root, "wii-video-aa")) {
        const GXRModeObj *aa = preferred->xfbHeight == TVNtsc480ProgAa.xfbHeight ? &TVNtsc480ProgAa : NULL;
        if (aa != NULL) {
            /* Match the existing VI timing, XFB allocation and display origin. */
            mode.aa = GX_TRUE;
            /* 248 source lines allow an exact 480-line copy (reciprocal 132). */
            mode.efbHeight = 248;
            memcpy(mode.sample_pattern, aa->sample_pattern, sizeof mode.sample_pattern);
            memcpy(mode.vfilter, aa->vfilter, sizeof mode.vfilter);
        } else {
            SYS_Report("AVP GX: AA indisponivel para XFB de %u linhas\n", preferred->xfbHeight);
        }
    }
    u32 lines = configure_display_copy(&mode);
    if (mode.aa && lines != mode.xfbHeight) {
        SYS_Report("AVP GX: copia AA produziria %u de %u linhas, usando modo nativo\n",
                   (unsigned)lines, mode.xfbHeight);
        mode = *preferred;
        lines = configure_display_copy(&mode);
    }

    GX_SetPixelFmt(mode.aa ? GX_PF_RGB565_Z16 : GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetDither(mode.aa);
    GX_SetCopyFilter(mode.aa, mode.sample_pattern, !sharp, mode.vfilter);
    SYS_Report("AVP GX: EFB %ux%u %s, XFB %ux%u, copia %u linhas %s, VI %u\n",
               mode.fbWidth, mode.efbHeight, mode.aa ? "RGB565_Z16 AA" : "RGB8_Z24",
               mode.fbWidth, mode.xfbHeight, (unsigned)lines, sharp ? "direta" : "filtrada",
               (unsigned)mode.viTVMode);
    return mode;
}

static void report_xfb_filter(const GXRModeObj *mode, const void *framebuffer)
{
    const uint8_t *xfb = framebuffer;
    size_t stride = VIDEO_PadFramebufferWidth(mode->fbWidth) * VI_DISPLAY_PIX_SZ;
    size_t x = (mode->fbWidth / 2) * VI_DISPLAY_PIX_SZ;
    unsigned dark = 0, transition = 0, light = 0;
    for (u16 y = mode->xfbHeight / 4; y < mode->xfbHeight * 3 / 4; ++y) {
        uint8_t luminance = xfb[y * stride + x];
        if (luminance < 42)
            ++dark;
        else if (luminance > 210)
            ++light;
        else
            ++transition;
    }
    SYS_Report("AVP GX: XFB escuros %u, intermediarios %u, claros %u, ultima linha %u\n",
               dark, transition, light, xfb[(mode->xfbHeight - 1) * stride + x]);
}

static void report_texture_filter(const GXRModeObj *mode, u8 filter)
{
    unsigned black = 0, mixed = 0, white = 0;
    for (u16 x = mode->fbWidth / 4; x < mode->fbWidth * 3 / 4; ++x) {
        GXColor pixel;
        GX_PeekARGB(x, mode->efbHeight / 2, &pixel);
        if (pixel.r != pixel.g || pixel.g != pixel.b)
            continue;
        if (pixel.r <= 16)
            ++black;
        else if (pixel.r >= 240)
            ++white;
        else
            ++mixed;
    }
    SYS_Report("AVP GX: filtro %s, escuros %u, intermediarios %u, claros %u\n",
               filter == GX_LINEAR ? "bilinear" : "vizinho", black, mixed, white);
}

bool avp_draw_preview(GXRModeObj *mode, void *framebuffer, const RifMeshSet *meshes,
                      const RifScene *scene, const RifPlayerStart *start, const char *root,
                      AvpLevelSelection selection,
                      AvpCollisionWorld *collision, AvpInteractions *interactions, AvpCombat *combat,
                      const RifDeathVolumes *hazards, const RifHierarchySet *hierarchies,
                      const PreviewModelAssets *weapon_assets, const PreviewModelAssets *alien_assets,
                      const RifAlienSpawns *spawns, AvpMemoryTrace *memory, AvpAssetCatalog *catalog,
                      bool wait_static, AvpPlayerKind kind)
{
    PreviewDrawScene *draw = calloc(1, sizeof *draw);
    if (draw == NULL)
        return false;
    if (!start->present)
        draw->model = avp_hierarchy_create_player(hierarchies, meshes);
    RifInstance instances[PREVIEW_INSTANCES];
    collect_scene(draw, meshes, scene, instances, interactions, combat);
    if (!allocate_draw_buffers(draw)) {
        release_draw_scene(draw);
        SYS_Report("AVP GX: memoria insuficiente para a previa\n");
        return false;
    }
    PreviewCamera camera;
    prepare_scene(draw, instances, start, &camera);
    if (draw->perspective && collision != NULL)
        position_camera(&camera, draw, start->position, kind, false);
    GX_Init(fifo, sizeof fifo);
    GXRModeObj render_mode = configure_preview_video(mode, root);
    mode = &render_mode;
    PreviewTextureCache texture_cache = {
        .filter = texture_marker(root, "wii-nearest-textures") ? GX_NEAR : GX_LINEAR
    };
    bool probe_filter = texture_marker(root, "wii-texture-probe");
    bool probe_video = texture_marker(root, "wii-video-probe");
    load_draw_textures(draw, root, PREVIEW_TEXTURE_BYTES, &texture_cache, catalog);
    size_t display_budget = DISPLAY_LIST_BUDGET;
    prepare_display_lists(draw, &display_budget);
    PreviewDrawScene *weapon = draw->perspective ? prepare_actor_model(weapon_assets, root, "Pulse Rifle",
                                                HMSQT_MarineHUD, MHSS_Stationary, 0, &display_budget,
                                                &texture_cache, catalog) : NULL;
    if (weapon != NULL)
        SYS_Report("AVP arma: Pulse Rifle na camera, %" PRIu32 " partes, %zu bytes de posicoes\n",
                   weapon->linked, weapon->gx_bytes);
    PreviewAliens aliens = {0};
    if (draw->perspective && collision != NULL && spawns->count != 0) {
        aliens.draw = prepare_actor_model(alien_assets, root, "alien", HMSQT_AlienStand, ASSS_Standard,
                                         draw->scale, &display_budget, &texture_cache, catalog);
        if (aliens.draw != NULL) {
            AvpHierarchyPlayer *model = aliens.draw->model;
            int32_t attack_duration = 32768, strike_time = attack_duration / 2;
            if (avp_hierarchy_select(model, HMSQT_AlienStand, ASSS_Attack_Right_Swipe_In)) {
                uint32_t phase = avp_hierarchy_first_flag(model, 2);
                if (phase < 65536)
                    strike_time = (int32_t)((int64_t)attack_duration * phase / 65536);
                if (strike_time == 0)
                    strike_time = 1;
                avp_hierarchy_select(model, HMSQT_AlienStand, ASSS_Standard);
            }
            aliens.actors = avp_aliens_create(spawns, attack_duration, strike_time);
        }
    }
    if (memory != NULL)
        avp_memory_report("gx", memory);
    if (catalog->used != 0)
        SYS_Report("AVP FastFile: %u indices em %" PRIu32 " bytes, %u consultas reutilizadas, %" PRIu64
                   " bytes de indice reaproveitados\n",
                   catalog->used, catalog->bytes, catalog->reused, catalog->reused_bytes);
    avp_asset_catalog_release(catalog);
    if (texture_cache.used != 0)
        SYS_Report("AVP GX: cache %u texturas, %u reutilizacoes, %" PRIu32 " bytes\n",
                   texture_cache.used, texture_cache.hits, texture_cache.bytes);
    GX_SetCopyClear((GXColor){ 12, 24, 36, 255 }, 0x00ffffff);
    GX_SetViewport(0, 0, mode->fbWidth, mode->efbHeight, weapon != NULL ? 0.125f : 0, 1);
    GX_SetScissor(0, 0, mode->fbWidth, mode->efbHeight);
    GX_SetFieldMode(mode->field_rendering, mode->viHeight == 2 * mode->xfbHeight);
    GX_SetCullMode(GX_CULL_NONE);
    GX_SetZMode(GX_TRUE, GX_LEQUAL, GX_TRUE);
    GX_SetColorUpdate(GX_TRUE);
    GX_CopyDisp(framebuffer, GX_TRUE);

    Mtx44 projection;
    float aspect = CONF_GetAspectRatio() == CONF_ASPECT_16_9 ? 16.0f / 9.0f : 4.0f / 3.0f;
    if (draw->perspective) {
        guPerspective(projection, 60, aspect, 0.01f, 64);
        GX_LoadProjectionMtx(projection, GX_PERSPECTIVE);
        SYS_Report("AVP camera: perspectiva %s em (%" PRId32 ",%" PRId32 ",%" PRId32 ")\n",
                   aspect > 1.5f ? "16:9" : "4:3",
                   start->position[0], start->position[1], start->position[2]);
    } else {
        guOrtho(projection, 1, -1, -aspect, aspect, 1, 6);
        GX_LoadProjectionMtx(projection, GX_ORTHOGRAPHIC);
    }

    GX_SetCurrentMtx(GX_PNMTX0);
    GX_ClearVtxDesc();
    GX_SetVtxDesc(GX_VA_POS, GX_INDEX16);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);

    GX_SetNumChans(1);
    GX_SetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, 0, GX_DF_NONE, GX_AF_NONE);
    GX_SetNumTexGens(0);
    GX_SetNumTevStages(1);
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);

    GX_InvalidateTexAll();
    uint64_t start_submission = gettime();
    PreviewDrawStats stats = draw_instances(draw, draw->perspective ? &camera : NULL);
    uint64_t end_submission = gettime();
    GX_DrawDone();
    uint64_t end_gpu_sync = gettime();
    SYS_Report("AVP GX: submissao %" PRIu64 " us; espera GX_DrawDone %" PRIu64 " us\n",
               (uint64_t)ticks_to_microsecs(end_submission - start_submission),
               (uint64_t)ticks_to_microsecs(end_gpu_sync - end_submission));
    if (probe_filter)
        report_texture_filter(mode, texture_cache.filter);
    SYS_Report("AVP GX: %u texturas, %" PRIu32 " triangulos com textura, %" PRIu32 " lotes\n",
               draw->textures.loaded, draw->textures.textured_triangles, stats.batches);
    if (stats.display_lists != 0)
        SYS_Report("AVP GX: %" PRIu32 " listas reutilizadas, %zu bytes reservados\n",
                   stats.display_lists, DISPLAY_LIST_BUDGET - display_budget);
    SYS_Report("AVP GX: estado por quadro, %" PRIu32 " modos, %" PRIu32 " texturas, %" PRIu32
               " vetores, %" PRIu32 " matrizes, %" PRIu32 " cores\n",
               stats.modes, stats.textures, stats.arrays, stats.matrices, stats.colors);
    SYS_Report("AVP GX: %" PRIu32 " malhas desenhadas, %zu bytes de posicoes GX\n",
               draw->mesh_count, draw->gx_bytes);

    GXColor center;
    GX_PeekARGB(mode->fbWidth / 2, mode->efbHeight / 2, &center);
    SYS_Report("AVP GX: %" PRIu32 " triangulos; pixel central %u,%u,%u\n",
               draw->triangles, (unsigned)center.r, (unsigned)center.g, (unsigned)center.b);
    GXColor left, right, upper_left, upper_right;
    u16 x_left = (u16)((0.5f - 0.26f / aspect) * mode->fbWidth);
    u16 x_right = (u16)((0.5f + 0.26f / aspect) * mode->fbWidth);
    GX_PeekARGB(x_left, mode->efbHeight / 2, &left);
    GX_PeekARGB(x_right, mode->efbHeight / 2, &right);
    SYS_Report("AVP GX: %" PRIu32 " instancias; pixels %u,%u,%u e %u,%u,%u\n", draw->linked,
               (unsigned)left.r, (unsigned)left.g, (unsigned)left.b,
               (unsigned)right.r, (unsigned)right.g, (unsigned)right.b);
    GX_PeekARGB(x_left, 3 * mode->efbHeight / 8, &upper_left);
    GX_PeekARGB(x_right, 3 * mode->efbHeight / 8, &upper_right);
    SYS_Report("AVP GX: pixels superiores %u,%u,%u e %u,%u,%u\n",
               (unsigned)upper_left.r, (unsigned)upper_left.g, (unsigned)upper_left.b,
               (unsigned)upper_right.r, (unsigned)upper_right.g, (unsigned)upper_right.b);
    if (draw->perspective) {
        GXColor edge;
        GX_PeekARGB(mode->fbWidth * 72 / 100, mode->efbHeight / 2, &edge);
        SYS_Report("AVP camera: pixel em 72%% da largura %u,%u,%u\n",
                   (unsigned)edge.r, (unsigned)edge.g, (unsigned)edge.b);
    }
    if (probe_video) {
        size_t stride = VIDEO_PadFramebufferWidth(mode->fbWidth) * VI_DISPLAY_PIX_SZ;
        ((volatile uint8_t *)framebuffer)[(mode->xfbHeight - 1) * stride + mode->fbWidth] = 255;
    }
    GX_CopyDisp(framebuffer, GX_TRUE);
    GX_DrawDone();
    if (probe_video)
        report_xfb_filter(mode, framebuffer);
    VIDEO_WaitVSync();
    bool exited = draw->model != NULL ? animate_model(mode, framebuffer, draw) :
                  draw->perspective && navigate(mode, framebuffer, draw, &camera, collision, start, interactions,
                                               combat, hazards, weapon, &aliens, projection, aspect, root, selection,
                                               memory,
                                               kind);
    if (wait_static && draw->model == NULL && !draw->perspective) {
        do {
            VIDEO_WaitVSync();
            WPAD_ScanPads();
            PAD_ScanPads();
            exited = (WPAD_ButtonsDown(WPAD_CHAN_0) & WPAD_BUTTON_HOME) ||
                     (PAD_ButtonsDown(PAD_CHAN0) & PAD_BUTTON_START);
        } while (!exited);
    }
    free(aliens.actors);
    release_draw_scene(aliens.draw);
    release_draw_scene(weapon);
    release_draw_scene(draw);
    avp_preview_free_texture_cache(&texture_cache);
    return exited;
}
