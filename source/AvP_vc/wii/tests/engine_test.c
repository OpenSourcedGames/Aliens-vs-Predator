#include <fat.h>
#include <gccore.h>
#include <math.h>
#include <stdlib.h>

#include "3dc.h"
#include "inline.h"
#include "../avp_core/asset_bytes.h"
#include "../avp_core/hierarchy_pose.h"
#include "../avp_core/engine/frame_time.h"
#include "../avp_core/engine/level_collision.h"
#include "../avp_core/engine/player_motion.h"

static bool check_original_math(void)
{
    EULER angles = { .EulerY = 1024 };
    MATRIXCH matrix;
    CreateEulerMatrix(&angles, &matrix);
    VECTORCH transformed = { 10, 20, 30 };
    RotateVector(&transformed, &matrix);

    VECTORCH a = { 0, 0, 0 }, b = { 30, 0, 0 }, c = { 0, 40, 0 }, normal;
    MakeNormal(&a, &b, &c, &normal);
    VECTORCH vector = { 3, 4, 12 };
    int length = Magnitude(&vector);
    vector.vz = 0;
    Normalise(&vector);
    /* The Gold sine table stores 65535 at +90 degrees, one unit below 1.0. */
    return transformed.vx == -30 && transformed.vy == 20 && transformed.vz == 9 &&
           normal.vx == 0 && normal.vy == 0 && normal.vz == ONE_FIXED && length == 13 &&
           vector.vx == 39322 && vector.vy == 52429 && vector.vz == 0 &&
           GetOneOverSin(1024) == ONE_FIXED + 1 && GetOneOverSin(0) == 42949672 &&
           MUL_FIXED(-1, 1) == -1 && DIV_FIXED(-1, 3) == -21845;
}

static bool check_frame_time(void)
{
    avp_reset_frame_counter_at(UINT32_MAX - 9);
    bool ok = NormalFrameTime == 4096 && PrevNormalFrameTime == 4096 && FrameRate == 16;
    RouteFinder_CallsThisFrame = 10;
    avp_update_frame_counter_at(7);
    ok = ok && NormalFrameTime == 1114 && RealFrameTime == 1114 && PrevNormalFrameTime == 4096 &&
         FrameRate == 58 && CloakingPhase == 34 && GlobalFrameCounter == 1 &&
         RouteFinder_CallsThisFrame == 0;
    avp_update_frame_counter_at(7);
    ok = ok && NormalFrameTime == 65 && PrevNormalFrameTime == 1114 && FrameRate == 1000;

    TimeScale = ONE_FIXED / 2;
    avp_update_frame_counter_at(27);
    ok = ok && NormalFrameTime == 655 && RealFrameTime == 1310 && FrameRate == 50;
    TimeScale = ONE_FIXED * 2;
    avp_update_frame_counter_at(1027);
    ok = ok && NormalFrameTime == 16384 && RealFrameTime == ONE_FIXED && FrameRate == 1;
    TimeScale = 0;
    avp_update_frame_counter_at(1047);
    ok = ok && NormalFrameTime == 0 && RealFrameTime == 1310 && GlobalFrameCounter == 5;
    TimeScale = ONE_FIXED;

    int cloak_at_pause = CloakingPhase;
    avp_rebase_frame_counter_at(71047);
    ok = ok && GlobalFrameCounter == 5 && CloakingPhase == cloak_at_pause;
    avp_update_frame_counter_at(71064);
    ok = ok && NormalFrameTime == 1114 && RealFrameTime == 1114 && PrevNormalFrameTime == 0 &&
         GlobalFrameCounter == 6 && CloakingPhase == cloak_at_pause + 34;

    ResetFrameCounter();
    uint32_t first_tick = GetTickCount();
    VIDEO_WaitVSync();
    VIDEO_WaitVSync();
    uint32_t elapsed = GetTickCount() - first_tick;
    FrameCounterHandler();
    ok = ok && elapsed > 0 && PrevNormalFrameTime == 4096 && RealFrameTime > 0 &&
         RealFrameTime == NormalFrameTime && GlobalFrameCounter == 1;
    SYS_Report("AVP motor: time base avancou %u ms entre quadros\n", (unsigned)elapsed);
    ResetFrameCounter();
    return ok;
}

static bool valid_quotient(int64_t dividend, int32_t divisor)
{
    if (divisor == 0)
        return false;
    int64_t quotient = dividend / divisor;
    return quotient >= INT32_MIN && quotient <= INT32_MAX;
}

static bool compare_reference(unsigned operation, const unsigned char record[20])
{
    if (avp_read_le32(record) != operation)
        return false;
    int a = avp_read_le_i32(record + 4);
    int b = avp_read_le_i32(record + 8);
    int c = avp_read_le_i32(record + 12);
    int expected = avp_read_le_i32(record + 16);
    switch (operation) {
        case 0: return MUL_FIXED(a, b) == expected;
        case 1: return valid_quotient((int64_t)a * ONE_FIXED, b) && DIV_FIXED(a, b) == expected;
        case 2: return valid_quotient((int64_t)a * b, c) && WideMulNarrowDiv(a, b, c) == expected;
        case 3: return SqRoot32(a) == expected;
    }
    return false;
}

static bool check_x86_reference(void)
{
    if (!fatInitDefault())
        return true;
    FILE *file = fopen("sd:/apps/avp-engine-test/data/x86-math.bin", "rb");
    if (file == NULL)
        return true;

    unsigned char record[20];
    unsigned index = 0;
    while (index < 1024 && fread(record, 1, sizeof record, file) == sizeof record &&
           compare_reference(index / 256, record))
        ++index;
    bool ok = index == 1024 && fgetc(file) == EOF && !ferror(file);
    fclose(file);
    SYS_Report("AVP motor: %s referencia x86 em %u de 1024 vetores\n", ok ? "OK" : "FALHA", index);
    return ok;
}

static bool check_module_collision(void)
{
    int32_t vertices[][3] = {
        {-4000,0,-4000}, {4000,0,-4000}, {4000,0,4000}, {-4000,0,4000},
        {1500,-4000,-2000}, {1500,-4000,2000}, {1500,0,2000}, {1500,0,-2000}
    };
    float face_normals[][3] = { {0,-1,0}, {-1,0,0} };
    RifNormals normals = { .polygons = face_normals, .polygon_count = 2 };
    RifPolygon faces[] = {
        { .normal_index = 0, .indices = {0,1,2,3}, .corners = 4 },
        { .normal_index = 1, .indices = {4,5,6,7}, .corners = 4 }
    };
    RifMesh mesh = {
        .positions = vertices, .polygons = faces, .polygon_count = 2, .shape_id = 41,
        .minimum = {-4000,-4000,-4000}, .maximum = {4000,0,4000}, .normals = &normals
    };
    RifMapObject map = { .shape_id = 41, .index = 17, .origin = {1000,0,-500}, .has_module = true };
    RifMeshSet meshes = { .meshes = {&mesh}, .count = 1 };
    RifTopology topology = { .objects = &map, .object_count = 1 };
    AvpCollisionWorld *world = avp_collision_world_create(&meshes, &topology);
    if (world == NULL)
        return false;
    uint32_t modules, polygons;
    avp_collision_world_counts(world, &modules, &polygons);
    int32_t feet[3] = {1000,-2500,-500};
    const int32_t down[3] = {0,3000,0};
    unsigned floor = avp_collision_move_player(world, feet, down, AVP_PLAYER_MARINE, false);
    bool ok = modules == 1 && polygons == 2 &&
              floor == (AVP_COLLISION_FLOOR | AVP_COLLISION_FLAT_FLOOR) &&
              feet[1] < 0 && feet[1] >= -16;
    const int32_t diagonal[3] = {2500,0,1000};
    unsigned wall = avp_collision_move_player(world, feet, diagonal, AVP_PLAYER_MARINE, false);
    ok = ok && wall == AVP_COLLISION_WALL && feet[0] < 2050 && feet[0] >= 2034 &&
         feet[2] == 500;

    const int32_t backward[3] = {-1400,0,0};
    int32_t reverse[3] = {3200,-1,-500};
    unsigned clear = avp_collision_move_player(world, reverse, backward, AVP_PLAYER_MARINE, false);
    ok = ok && clear == AVP_COLLISION_NONE && reverse[0] == 1800;
    faces[1].flags = iflag_no_bfc;
    reverse[0] = 3200;
    unsigned two_sided = avp_collision_move_player(world, reverse, backward, AVP_PLAYER_MARINE, false);
    ok = ok && two_sided == AVP_COLLISION_WALL && reverse[0] > 2950 && reverse[0] <= 2966;

    if (!ok)
        SYS_Report("AVP colisao: piso %u em %d; parede %u em %d,%d; reverso %u/%u em %d\n",
                   floor, feet[1], wall, feet[0], feet[2], clear, two_sided, reverse[0]);

    bool gravity = true;
    const int32_t spawn[3] = {1000,-1200,-500};
    for (int hz = 50; hz <= 60; hz += 10) {
        AvpPlayerMotion marine;
        avp_player_spawn(&marine, world, spawn, AVP_PLAYER_MARINE);
        int32_t dt = DIV_FIXED(1, hz);
        for (int i = 0; i < hz; ++i)
            avp_player_step(&marine, world, 0, 0, dt, false);
        int32_t standing_y = marine.feet[1];
        gravity = gravity && marine.grounded && marine.can_jump && marine.vertical_speed == 0 &&
                  standing_y >= -16 && standing_y < 0 && marine.module_id == 17;
        avp_player_step(&marine, world, 0, 0, dt, true);
        gravity = gravity && !marine.grounded && marine.vertical_speed < 0 &&
                  marine.feet[1] < standing_y;
        for (int i = 0; i < hz; ++i)
            avp_player_step(&marine, world, 0, 0, dt, false);
        gravity = gravity && marine.grounded && marine.feet[1] >= -16 && marine.feet[1] < 0;
    }
    SYS_Report("AVP fisica: %s queda, apoio e salto a 50 e 60 Hz\n", gravity ? "OK" : "FALHA");
    avp_collision_world_free(world);
    return ok && gravity;
}

static bool check_collision_blocks(void)
{
    int32_t vertices[][3] = {
        {-4000,0,-1500}, {-2000,0,-1500}, {-2000,0,1500}, {-4000,0,1500},
        {0,-2500,-1500}, {0,-2500,1500}, {0,0,1500}, {0,0,-1500}
    };
    float face_normals[][3] = { {0,-1,0}, {-1,0,0} };
    RifNormals normals = { .polygons = face_normals, .polygon_count = 2 };
    RifPolygon faces[33];
    for (unsigned i = 0; i < 32; ++i)
        faces[i] = (RifPolygon){ .normal_index = 0, .indices = {0,1,2,3}, .corners = 4 };
    faces[32] = (RifPolygon){ .normal_index = 1, .indices = {4,5,6,7}, .corners = 4 };
    RifMesh mesh = {
        .positions = vertices, .vertices = 8, .polygons = faces, .polygon_count = 33, .shape_id = 41,
        .minimum = {-4000,-2500,-1500}, .maximum = {0,0,1500}, .normals = &normals
    };
    RifMapObject map = { .shape_id = 41, .index = 17, .origin = {1000,0,-500}, .has_module = true };
    RifMeshSet meshes = { .meshes = {&mesh}, .count = 1 };
    RifTopology topology = { .objects = &map, .object_count = 1 };
    AvpCollisionWorld *world = avp_collision_world_create(&meshes, &topology);
    if (world == NULL)
        return false;

    const int32_t start[] = {-2400,-900,-500}, target[] = {-1400,-900,-500};
    const int32_t far[] = {1400,-900,-500};
    bool ok = avp_collision_visible(world, start, target) &&
              !avp_collision_visible(world, start, far);
    int32_t moved[8][3];
    memcpy(moved, vertices, sizeof moved);
    for (unsigned i = 4; i < 8; ++i)
        moved[i][0] = -2750;
    ok = ok && avp_collision_pose(world, 17, moved) && !avp_collision_visible(world, start, target);
    int32_t feet[3] = {-2400,-1,-500};
    unsigned contact = avp_collision_move_player(world, feet, (int32_t[]){1000,0,0}, AVP_PLAYER_MARINE, false);
    ok = ok && contact == AVP_COLLISION_WALL && feet[0] >= -2216 && feet[0] < -2200 &&
         avp_collision_pose(world, 17, NULL) && avp_collision_visible(world, start, target);
    avp_collision_world_free(world);
    return ok;
}

static bool check_predator_motion(void)
{
    AvpPlayerMotion player = { .kind = AVP_PLAYER_PREDATOR };
    float forward = 1, strafe = 1;
    int32_t dt = ONE_FIXED / 16;
    avp_player_update_input(&player, &forward, &strafe, dt);
    bool ok = avp_player_move_speed(player.kind) == 16000 && avp_player_eye_height(player.kind, false) == -2098 &&
              avp_player_eye_height(player.kind, true) == -1309 && forward == 0.25f && strafe == 0.25f;
    forward = -1;
    strafe = 0;
    avp_player_update_input(&player, &forward, &strafe, dt);
    ok = ok && player.forward_speed == -2000 && player.strafe_speed == 1500;
    player.crouched = true;
    forward = 1;
    strafe = -1;
    avp_player_update_input(&player, &forward, &strafe, dt);
    ok = ok && player.forward_speed == 2000 && player.strafe_speed == -2000;
    forward = strafe = 0;
    avp_player_update_input(&player, &forward, &strafe, dt);
    return ok && forward == 0 && strafe == 0;
}

static bool check_module_lookup(void)
{
    int32_t vertices[][3] = { {-100,0,-100}, {100,0,-100}, {100,0,100}, {-100,0,100} };
    RifPolygon polygon = { .indices = {0,1,2,3}, .corners = 4 };
    RifMesh mesh = {
        .positions = vertices, .polygons = &polygon, .polygon_count = 1, .shape_id = 41,
        .minimum = {-100,0,-100}, .maximum = {100,0,100}
    };
    RifMeshSet meshes = { .meshes = {&mesh}, .count = 1 };
    RifMapObject modules[] = {
        { .shape_id = 41, .index = 3, .minimum = {0,-4000,-1000}, .maximum = {1000,0,1000},
          .has_module = true, .has_bounds = true },
        { .shape_id = 41, .index = 17, .minimum = {-1000,-4000,-1000}, .maximum = {0,0,1000},
          .has_module = true, .has_bounds = true },
        { .shape_id = 41, .index = 53, .minimum = {0,-4000,-1000}, .maximum = {1000,0,1000},
          .has_module = true, .has_bounds = true }
    };
    RifReference links[] = {
        { .source = 17, .destination = 3, .entry = true, .status = RIF_REFERENCE_RESOLVED,
          .data.position = {501,-100,-140} },
        { .source = 3, .destination = 53, .entry = true, .status = RIF_REFERENCE_RESOLVED,
          .data.position = {758,-200,190} },
        { .source = 17, .destination = 53, .entry = true, .status = RIF_REFERENCE_RESOLVED,
          .flags = 8, .data.position = {500,-200,100} },
        { .source = 53, .destination = 17, .entry = true, .status = RIF_REFERENCE_MISSING },
        { .source = 17, .destination = 53, .status = RIF_REFERENCE_RESOLVED }
    };
    RifTopology topology = { .objects = modules, .object_count = 3,
                             .references = links, .reference_count = sizeof links / sizeof links[0] };
    AvpCollisionWorld *world = avp_collision_world_create(&meshes, &topology);
    if (world == NULL)
        return false;
    bool ok = avp_collision_module_at(world, (int32_t[]){0,-100,0}, 17) == 17 &&
              avp_collision_module_at(world, (int32_t[]){1,-100,0}, 17) == 53 &&
              avp_collision_module_at(world, (int32_t[]){1,-100,0}, -1) == 3 &&
              avp_collision_module_at(world, (int32_t[]){-1,-100,0}, 53) == 17 &&
              avp_collision_module_at(world, (int32_t[]){1050,-100,0}, 53) == 53 &&
              avp_collision_module_at(world, (int32_t[]){1051,-100,0}, 53) == -1;
    int32_t point[3];
    bool route = avp_collision_next_alien_module(world, 17, 53, point) == 3 &&
                 point[0] == 501 && point[1] == -100 && point[2] == -140 &&
                 avp_collision_next_alien_module(world, 3, 53, point) == 53 &&
                 point[0] == 758 && point[1] == -200 && point[2] == 190 &&
                 avp_collision_next_alien_module(world, 53, 17, point) == -1 &&
                 avp_collision_next_alien_module(world, 3, 17, point) == -1 &&
                 avp_collision_next_alien_module(world, 17, 3, point) == 3;
    SYS_Report("AVP rota alien: %s direcao, coordenadas, cache e passagem vertical\n", route ? "OK" : "FALHA");
    avp_collision_world_free(world);
    return ok && route;
}

static bool check_death_volumes(void)
{
    RifDeathVolumes hazards = {
        .count = 1,
        .volumes = { { .minimum = {-500, -1900, -500}, .maximum = {500, -1500, 500},
                       .flags = RIF_DEATH_VOLUME_STARTS_ON, .damage_per_second = 40 } }
    };
    AvpPlayerMotion marine = { .health = 100 * ONE_FIXED, .armour = 20 * ONE_FIXED };
    int32_t dt = ONE_FIXED / 4;
    bool ok = avp_player_apply_hazards(&marine, &hazards, AVP_COLLISION_NONE, dt) == -1;
    marine.crouched = true;
    ok = ok && avp_player_apply_hazards(&marine, &hazards, AVP_COLLISION_FLOOR, dt) == -1;
    marine.crouched = false;
    ok = ok && marine.health == 100 * ONE_FIXED &&
         avp_player_apply_hazards(&marine, &hazards, AVP_COLLISION_FLOOR, dt) == 0 &&
         marine.health == 89 * ONE_FIXED + 5 * ONE_FIXED / 64 &&
         marine.armour == 19 * ONE_FIXED + 3 * ONE_FIXED / 8;
    hazards.volumes[0].flags |= RIF_DEATH_VOLUME_NO_CONTACT;
    hazards.volumes[0].damage_per_second = 0;
    return ok && avp_player_apply_hazards(&marine, &hazards, AVP_COLLISION_NONE, dt) == 0 && marine.health == 0;
}

static bool check_hierarchy_pose(void)
{
    RifHierarchyFrame frames[] = {
        { .orientation = {0,0,0,1} },
        { .offset = {200,0,0}, .orientation = {0,0,-1,0}, .time = 65534 },
        { .offset = {100,0,0}, .orientation = {0,0,0,1} }
    };
    const int main_sequence = 4, sub_sequence = 1;
    RifHierarchySequence tracks[] = {
        { .number = main_sequence, .sub_number = sub_sequence, .milliseconds = 800, .frame_count = 2 },
        { .number = main_sequence, .sub_number = sub_sequence, .milliseconds = 800, .first_frame = 2, .frame_count = 1 }
    };
    RifHierarchySection sections[] = {
        { .parent = -1, .sequence_count = 1, .reference = RIF_REFERENCE_RESOLVED, .shape_id = 41 },
        { .parent = 0, .first_sequence = 1, .sequence_count = 1 },
        { .parent = 1, .reference = RIF_REFERENCE_RESOLVED, .shape_id = 41 }
    };
    RifHierarchyModel model = { .section_count = 3 };
    RifHierarchySet set = { .models = &model, .model_count = 1, .sections = sections,
                             .section_count = 3, .sequences = tracks, .sequence_count = 2,
                             .frames = frames, .frame_count = 3 };
    RifMesh mesh = { .shape_id = 41, .minimum = {-8,-8,0}, .maximum = {8,8,0} };
    RifMeshSet meshes = { .meshes = {&mesh}, .count = 1 };
    AvpHierarchyPlayer *player = avp_hierarchy_create_player(&set, &meshes);
    if (player == NULL)
        return false;
    const AvpHierarchyPose *child = avp_hierarchy_player_pose(player, 2);
    bool ok = avp_hierarchy_player_count(player) == 3 && avp_hierarchy_player_duration(player) == 800 &&
              !avp_hierarchy_player_loops(player) && avp_hierarchy_player_mesh(player, 0) ==
              avp_hierarchy_player_mesh(player, 2) && avp_hierarchy_player_radius(player) > 310 &&
              child->position[0] == 100 && child->position[1] == 0;
    avp_hierarchy_sample(player, 32767);
    ok = ok && fabsf(child->position[0] - 100) < 0.01f && fabsf(child->position[1] - 100) < 0.01f &&
         fabsf(child->rotation[1][0] - 1) < 0.001f;
    avp_hierarchy_sample(player, 65536);
    ok = ok && child->position[0] == 100 && child->position[1] == 0 && child->rotation[0][0] == -1;
    free(player);
    tracks[0].delta = true;
    player = avp_hierarchy_create_player(&set, &meshes);
    ok = ok && player == NULL;
    free(player);
    return ok;
}

int avp_run_engine_tests(void)
{
    bool math = check_original_math();
    bool time = check_frame_time();
    SYS_Report("AVP motor: %s matriz original, normal e tabela de seno\n", math ? "OK" : "FALHA");
    SYS_Report("AVP motor: %s escala, limite e volta do relogio\n", time ? "OK" : "FALHA");
    bool reference = check_x86_reference();
    bool collision = check_module_collision();
    SYS_Report("AVP colisao: %s piso, parede, deslizamento e faces duplas\n", collision ? "OK" : "FALHA");
    bool blocks = check_collision_blocks();
    SYS_Report("AVP colisao: %s blocos estaticos e pose movel\n", blocks ? "OK" : "FALHA");
    bool predator = check_predator_motion();
    SYS_Report("AVP fisica: %s Predator altura, marcha e inercia\n", predator ? "OK" : "FALHA");
    bool modules = check_module_lookup();
    SYS_Report("AVP modulo: %s preferencia por VMDARRAY, busca global e tolerancia\n",
               modules ? "OK" : "FALHA");
    bool hazards = check_death_volumes();
    SYS_Report("AVP dano: %s contato, postura, fracao e morte instantanea\n", hazards ? "OK" : "FALHA");
    bool hierarchy = check_hierarchy_pose();
    SYS_Report("AVP modelo: %s rotacao interpolada, pivo, malha compartilhada e pose final\n",
               hierarchy ? "OK" : "FALHA");
    return math && time && reference && collision && blocks && predator && modules && hazards && hierarchy ? 0 : 1;
}
