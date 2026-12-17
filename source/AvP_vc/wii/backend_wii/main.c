#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/iosupport.h>

#include <fat.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <wiiuse/wpad.h>

#include "../avp_core/rif_probe.h"
#include "../avp_core/asset_source.h"
#include "../avp_core/rif_topology.h"
#include "../avp_core/engine/initialize.h"
#include "memory_wii.h"

#ifdef AVP_RIF_SELF_TEST
int avp_run_rif_tests(void);
int avp_run_media_tests(void);
int avp_run_sd_media_tests(void);
int avp_run_material_tests(void);
int avp_run_audio_tests(void);
int avp_run_engine_tests(void);
int avp_run_memory_tests(void);
#else
#include "../avp_core/campaign_catalog.h"
#include "preview.h"
#include "../avp_core/rif_material.h"
#include "../avp_core/rif_mesh_set.h"
#include "../avp_core/rif_hierarchy.h"

static int32_t preview_positions[AVP_PREVIEW_CAPACITY][3];
static uint16_t preview_triangles[AVP_PREVIEW_CAPACITY][3];
static RifPolygon preview_polygons[AVP_PREVIEW_CAPACITY];
static RifObject preview_objects[256];
static RifMaterialStorage preview_material_storage;
static RifNormalStorage preview_normal_storage;
static RifMorphScratch preview_morph_scratch;

enum { MAX_CHUNK_TYPES = 16 };

typedef struct {
    unsigned char id[AVP_RIF_ID_SIZE];
    uint32_t count;
    uint32_t bytes;
} ChunkType;

typedef struct {
    ChunkType types[MAX_CHUNK_TYPES];
    unsigned used;
    uint32_t omitted;
} ChunkInventory;

static void count_chunk(const unsigned char id[AVP_RIF_ID_SIZE], uint32_t size, void *context)
{
    ChunkInventory *inventory = context;
    for (unsigned i = 0; i < inventory->used; ++i) {
        if (memcmp(inventory->types[i].id, id, AVP_RIF_ID_SIZE) == 0) {
            ++inventory->types[i].count;
            inventory->types[i].bytes += size;
            return;
        }
    }

    if (inventory->used == MAX_CHUNK_TYPES) {
        ++inventory->omitted;
        return;
    }

    ChunkType *type = &inventory->types[inventory->used++];
    memcpy(type->id, id, AVP_RIF_ID_SIZE);
    type->count = 1;
    type->bytes = size;
}

static void report_inventory(const ChunkInventory *inventory)
{
    for (unsigned i = 0; i < inventory->used; ++i) {
        const ChunkType *type = &inventory->types[i];
        char label[AVP_RIF_ID_SIZE + 1];
        for (unsigned j = 0; j < AVP_RIF_ID_SIZE; ++j)
            label[j] = type->id[j] >= 32 && type->id[j] <= 126 ? (char)type->id[j] : '.';
        label[AVP_RIF_ID_SIZE] = '\0';
        SYS_Report("AVP: bloco %s, %" PRIu32 " ocorrencias, %" PRIu32 " bytes\n",
                   label, type->count, type->bytes);
    }
    if (inventory->omitted != 0)
        SYS_Report("AVP: %" PRIu32 " blocos de outros tipos\n", inventory->omitted);
}

static void report_geometry(const RifGeometry *geometry)
{
    printf("Geometria: %" PRIu32 " formas, %" PRIu32 " vertices, %" PRIu32 " poligonos.\n",
           geometry->shapes, geometry->vertices, geometry->polygons);
    SYS_Report("AVP: geometria %" PRIu32 " formas, %" PRIu32 " vertices, %" PRIu32
               " poligonos\n", geometry->shapes, geometry->vertices, geometry->polygons);
    SYS_Report("AVP: %" PRIu32 " normais de vertice, %" PRIu32 " normais de poligono\n",
               geometry->vertex_normals, geometry->polygon_normals);
    if (geometry->vertices != 0) {
        SYS_Report("AVP: limites (%" PRId32 ", %" PRId32 ", %" PRId32 ") a ("
                   "%" PRId32 ", %" PRId32 ", %" PRId32 ")\n",
                   geometry->minimum[0], geometry->minimum[1], geometry->minimum[2],
                   geometry->maximum[0], geometry->maximum[1], geometry->maximum[2]);
    }
}

static void report_modules(const RifModules *modules)
{
    printf("Modulos: %" PRIu32 ", ligacoes: %" PRIu32 ", entradas: %" PRIu32 ".\n",
           modules->modules, modules->links, modules->entry_points);
    SYS_Report("AVP modulos: %" PRIu32 " modulos, %" PRIu32 " ligacoes, %" PRIu32
               " entradas, %" PRIu32 " desvios\n", modules->modules, modules->links,
               modules->entry_points, modules->branches);
    SYS_Report("AVP modulos: %" PRIu32 " ligacoes e %" PRIu32 " entradas sem indice\n",
               modules->unassigned_links, modules->unassigned_entry_points);
    if (modules->entry_points != 0)
        SYS_Report("AVP modulos: entradas (%" PRId32 ", %" PRId32 ", %" PRId32 ") a ("
                   "%" PRId32 ", %" PRId32 ", %" PRId32 ")\n",
                   modules->entry_minimum[0], modules->entry_minimum[1],
                   modules->entry_minimum[2], modules->entry_maximum[0],
                   modules->entry_maximum[1], modules->entry_maximum[2]);
}

static void report_topology(const RifTopology *topology)
{
    size_t counts[RIF_REFERENCE_STATUS_COUNT] = { 0 };
    size_t flags = 0, acoustics = 0;
    size_t bound_count = 0;
    const RifMapObject *first = NULL;
    for (size_t i = 0; i < topology->reference_count; ++i)
        ++counts[topology->references[i].status];
    for (size_t i = 0; i < topology->object_count; ++i) {
        flags += topology->objects[i].has_flags;
        acoustics += topology->objects[i].has_acoustics;
        if (topology->objects[i].has_bounds) {
            if (first == NULL)
                first = &topology->objects[i];
            ++bound_count;
        }
    }
    SYS_Report("AVP topologia: %zu resolvidas, %zu ausentes, %zu ambiguas, %zu sem indice\n",
               counts[RIF_REFERENCE_RESOLVED], counts[RIF_REFERENCE_MISSING],
               counts[RIF_REFERENCE_AMBIGUOUS], counts[RIF_REFERENCE_UNASSIGNED]);
    SYS_Report("AVP topologia: %zu objetos indexados, %zu com flags, %zu com acustica\n",
               topology->object_count, flags, acoustics);
    SYS_Report("AVP topologia: %zu modulos com limites de forma\n", bound_count);
    size_t bytes = topology->object_capacity * sizeof *topology->objects +
                   topology->shape_capacity * sizeof *topology->shapes +
                   topology->reference_capacity * sizeof *topology->references;
    SYS_Report("AVP topologia: %zu bytes reservados para tabelas\n", bytes);
    if (first != NULL)
        SYS_Report("AVP topologia: objeto %" PRId32 " origem (%" PRId32 ",%" PRId32 ",%" PRId32
                   ") limites (%" PRId64 ",%" PRId64 ",%" PRId64 ") a (%" PRId64 ",%" PRId64
                   ",%" PRId64 ")\n", first->index, first->origin[0], first->origin[1],
                   first->origin[2], first->minimum[0], first->minimum[1], first->minimum[2],
                   first->maximum[0], first->maximum[1], first->maximum[2]);
}

static void load_model(const char *root, const char *path, const char *kind, RifMesh *scratch,
                       PreviewModelAssets *model, AvpAssetCatalog *catalog)
{
    AssetSource source;
    if (avp_open_catalog_asset(catalog, root, path, &source) != FASTFILE_FOUND)
        return;
    enum { WEAPON_OBJECTS = 1024 };
    RifObject *objects = malloc(WEAPON_OBJECTS * sizeof *objects);
    if (objects != NULL) {
        RifScene scene = { .objects = objects, .capacity = WEAPON_OBJECTS };
        RifObserver observer = { .mesh = scratch, .scene = &scene, .mesh_set = &model->meshes,
                                 .morph_scratch = &preview_morph_scratch, .hierarchies = &model->hierarchies };
        RifFormat format = avp_probe_rif_entry(source.reader.stream, source.reader.origin, source.reader.size,
                                              &observer).format;
        const char *name = strrchr(path, '/') + 1;
        if (format == RIF_UNCOMPRESSED || format == RIF_COMPRESSED) {
            SYS_Report("AVP %s: %s %s, %" PRIu32 " formas, %" PRIu32 " hierarquias\n", kind, name,
                       source.archived ? "FastFile" : "solto", model->meshes.count, model->hierarchies.model_count);
        } else {
            SYS_Report("AVP %s: %s nao carregado, formato %d\n", kind, name, (int)format);
        }
        free(objects);
    }
    avp_close_asset(&source);
}

static const char *const level_roots[] = {
    "sd:/apps/avp-gold/data",
    "usb:/apps/avp-gold/data"
};

static bool load_level(GXRModeObj *mode, void *framebuffer, AvpMemoryTrace *memory,
                       AvpLevelSelection selection, bool wait_static)
{
    const AvpCampaign *campaign = &avp_campaigns[selection.campaign];
    const char *name = campaign->levels[selection.level].rif_name;
    char asset[64];
    int length = snprintf(asset, sizeof asset, "avp_rifs/%s.rif", name);
    if (length < 0 || (size_t)length >= sizeof asset)
        return false;
    bool marine = selection.campaign == AVP_CAMPAIGN_MARINE;
    bool grounded = selection.campaign != AVP_CAMPAIGN_ALIEN;
    AvpPlayerKind kind = marine ? AVP_PLAYER_MARINE : AVP_PLAYER_PREDATOR;
    SYS_Report("AVP fase: %s %u %s, modo %s\n", campaign->name, selection.level + 1, name,
               grounded ? avp_player_name(kind) : "camera livre");
    bool archive_error = false;
    bool loose_error = false;

    for (size_t i = 0; i < sizeof level_roots / sizeof level_roots[0]; ++i) {
        const char *root = level_roots[i];
        if (FindDevice(root) < 0)
            continue;
        AvpAssetCatalog catalog = {0};
        AssetSource source;
        FastFileResult opened = avp_open_catalog_asset(&catalog, root, asset, &source);
        loose_error |= source.loose_unreadable;
        if (opened != FASTFILE_FOUND) {
            archive_error |= opened == FASTFILE_INVALID || opened == FASTFILE_IO_ERROR;
            avp_asset_catalog_release(&catalog);
            continue;
        }

        ChunkInventory inventory = { 0 };
        RifMaterials materials = avp_rif_material_buffer(&preview_material_storage);
        RifNormals normals = { .vertices = preview_normal_storage.vertices,
                               .polygons = preview_normal_storage.polygons };
        RifMesh mesh = {
            .positions = preview_positions,
            .triangles = preview_triangles,
            .polygons = preview_polygons,
            .vertex_capacity = AVP_PREVIEW_CAPACITY,
            .triangle_capacity = AVP_PREVIEW_CAPACITY,
            .materials = &materials,
            .normals = &normals
        };
        RifScene scene = { .objects = preview_objects,
                           .capacity = sizeof preview_objects / sizeof preview_objects[0] };
        RifTopology topology = { 0 };
        RifMeshSet meshes = { .budget = 4 * 1024 * 1024 };
        RifHierarchySet hierarchies = {0};
        const RifObserver observer = { .chunk = count_chunk, .context = &inventory,
                                       .mesh = &mesh, .scene = &scene, .topology = &topology,
                                       .mesh_set = &meshes, .morph_scratch = &preview_morph_scratch,
                                       .hierarchies = &hierarchies };
        uint64_t start = gettime();
        RifProbe rif = avp_probe_rif_entry(source.reader.stream, source.reader.origin,
                                           source.reader.size, &observer);
        if (memory != NULL)
            avp_memory_report("rif", memory);
        uint32_t elapsed_ms = (uint32_t)ticks_to_millisecs(gettime() - start);
        avp_close_asset(&source);
        printf("Fase %s em %s\n", name, source.path);
        SYS_Report("AVP: %s %s\n", source.archived ? "FastFile" : "arquivo", source.path);
        SYS_Report("AVP: RIF %d, %" PRIu32 " blocos, %" PRIu32
                   " bytes, %" PRIu32 " ms\n",
                   (int)rif.format, rif.chunk_count, rif.unpacked_size, elapsed_ms);
        if (hierarchies.model_count != 0 || hierarchies.placement_count != 0) {
            uint32_t references[RIF_REFERENCE_STATUS_COUNT] = {0};
            for (uint32_t section = 0; section < hierarchies.section_count; ++section)
                ++references[hierarchies.sections[section].reference];
            SYS_Report("AVP hierarquia: %" PRIu32 " modelos, %" PRIu32 " secoes, %" PRIu32
                       " sequencias, %" PRIu32 " quadros, %" PRIu32 " instancias externas\n",
                       hierarchies.model_count, hierarchies.section_count, hierarchies.sequence_count,
                       hierarchies.frame_count, hierarchies.placement_count);
            SYS_Report("AVP hierarquia: %" PRIu32 " referencias resolvidas, %" PRIu32
                       " ausentes, %" PRIu32 " ambiguas, %" PRIu32 " sem objeto\n",
                       references[RIF_REFERENCE_RESOLVED], references[RIF_REFERENCE_MISSING],
                       references[RIF_REFERENCE_AMBIGUOUS], references[RIF_REFERENCE_UNASSIGNED]);
        }
        switch (rif.format) {
        case RIF_UNCOMPRESSED:
        case RIF_COMPRESSED:
            printf("RIF %s: %" PRIu32 " blocos, %" PRIu32 " bytes.\n",
                   rif.format == RIF_COMPRESSED ? "comprimido" : "sem compressao",
                   rif.chunk_count, rif.unpacked_size);
            printf("Tempo de verificacao: %" PRIu32 " ms.\n", elapsed_ms);
            report_inventory(&inventory);
            report_geometry(&rif.geometry);
            report_modules(&rif.modules);
            report_topology(&topology);
            SYS_Report("AVP: %" PRIu32 " objetos registrados, %" PRIu32 " fora da capacidade\n",
                       scene.count, scene.omitted);
            SYS_Report("AVP: %" PRIu32 " malhas residentes, %" PRIu32 " omitidas, %zu bytes\n",
                       meshes.count, meshes.omitted, meshes.bytes);
            AvpCollisionWorld *collision = grounded && rif.player_start.present
                                         ? avp_collision_world_create(&meshes, &topology) : NULL;
            if (collision != NULL) {
                uint32_t modules, polygons;
                avp_collision_world_counts(collision, &modules, &polygons);
                SYS_Report("AVP colisao: %" PRIu32 " modulos, %" PRIu32 " poligonos\n", modules, polygons);
            }
            AvpCombat *combat = marine && collision != NULL ? avp_combat_create(&meshes, &scene, &topology) : NULL;
            avp_topology_dispose(&topology);
            AvpInteractions *interactions = avp_interactions_create(collision, &meshes, &scene, root);
            PreviewModelAssets weapon = { .meshes = { .budget = 1024 * 1024 } };
            PreviewModelAssets alien = { .meshes = { .budget = 1024 * 1024 } };
            if (combat != NULL)
                load_model(root, "avp_huds/marwep.rif", "arma", &mesh, &weapon, &catalog);
            if (collision != NULL && rif.aliens.count != 0) {
                SYS_Report("AVP alien: %" PRIu32 " registros padrao do RIF, %" PRIu32 " omitidos\n",
                           rif.aliens.count, rif.aliens.omitted);
                load_model(root, "avp_huds/hnpcalien.rif", "alien", &mesh, &alien, &catalog);
            }
            if (rif.hazards.count != 0 || rif.hazards.omitted != 0)
                SYS_Report("AVP dano: %" PRIu32 " volumes, %" PRIu32 " omitidos\n",
                           rif.hazards.count, rif.hazards.omitted);
            if (memory != NULL)
                avp_memory_report("residentes", memory);
            bool exited = meshes.count != 0 &&
                          avp_draw_preview(mode, framebuffer, &meshes, &scene, &rif.player_start,
                                           root, selection, collision, interactions, combat, &rif.hazards, &hierarchies,
                                           &weapon, &alien, &rif.aliens, memory, &catalog, wait_static, kind);
            avp_asset_catalog_release(&catalog);
            avp_hierarchy_dispose(&alien.hierarchies);
            avp_mesh_set_dispose(&alien.meshes);
            avp_hierarchy_dispose(&weapon.hierarchies);
            avp_mesh_set_dispose(&weapon.meshes);
            free(combat);
            avp_interactions_free(interactions);
            avp_collision_world_free(collision);
            avp_mesh_set_dispose(&meshes);
            avp_hierarchy_dispose(&hierarchies);
            SYS_Report("AVP: malhas liberadas, %zu bytes residentes\n", meshes.bytes);
            return exited;
        case RIF_IO_ERROR:
            puts("Falha de leitura do arquivo.");
            break;
        case RIF_INVALID:
            puts("Estrutura RIF invalida ou formato desconhecido.");
            break;
        case RIF_NO_MEMORY:
            puts("Memoria insuficiente para a topologia da fase.");
            SYS_Report("AVP: memoria insuficiente para a topologia\n");
            break;
        }
        avp_hierarchy_dispose(&hierarchies);
        avp_topology_dispose(&topology);
        avp_mesh_set_dispose(&meshes);
        avp_asset_catalog_release(&catalog);
        return false;
    }

    if (loose_error) {
        printf("Arquivo solto de %s encontrado, mas ilegivel.\n", name);
        SYS_Report("AVP: %s.rif solto ilegivel\n", name);
        return false;
    }
    if (archive_error) {
        printf("Falha ao consultar FastFile para %s.\n", name);
        SYS_Report("AVP: erro FastFile ao procurar %s.rif\n", name);
        return false;
    }
    printf("Coloque %s.rif em apps/avp-gold/data/avp_rifs/.\n", name);
    SYS_Report("AVP: volume FAT montado, %s.rif ausente\n", name);
    return false;
}

static bool has_level_marker(const char *name)
{
    for (size_t i = 0; i < sizeof level_roots / sizeof level_roots[0]; ++i) {
        if (FindDevice(level_roots[i]) < 0)
            continue;
        char path[64];
        int length = snprintf(path, sizeof path, "%s/%s", level_roots[i], name);
        if (length < 0 || (size_t)length >= sizeof path)
            continue;
        FILE *marker = fopen(path, "rb");
        if (marker != NULL) {
            fclose(marker);
            return true;
        }
    }
    return false;
}

static void show_level_picker(AvpLevelSelection selection, bool failed)
{
    const AvpCampaign *campaign = &avp_campaigns[selection.campaign];
    printf("\x1b[2J\x1b[H%s | Previa de fases\n\n", campaign->name);
    for (unsigned i = 0; i < campaign->count; ++i)
        printf("%c %2u  %s%s\n", i == selection.level ? '>' : ' ', i + 1, campaign->levels[i].rif_name,
               i >= campaign->basic_count ? " (bonus)" : "");
    if (failed)
        puts("\nFalha ao abrir a fase. Confira o RIF e o FastFile.");
    else if (selection.campaign == AVP_CAMPAIGN_ALIEN)
        puts("\nCamera livre para esta campanha.");
    puts("\nEsquerda/Direita: campanha | Cima/Baixo: fase");
    puts("A: abrir | START ou HOME: sair do seletor");
    fflush(stdout);
}

static bool select_level(AvpLevelSelection *selection, bool failed)
{
    show_level_picker(*selection, failed);
    SYS_Report("AVP seletor: pronto\n");
    for (;;) {
        VIDEO_WaitVSync();
        WPAD_ScanPads();
        PAD_ScanPads();
        u32 wii = WPAD_ButtonsDown(WPAD_CHAN_0);
        u16 cube = PAD_ButtonsDown(PAD_CHAN0);
        if ((wii & WPAD_BUTTON_HOME) || (cube & PAD_BUTTON_START))
            return false;
        if ((wii & WPAD_BUTTON_A) || (cube & PAD_BUTTON_A))
            return true;
        bool left = (wii & WPAD_BUTTON_LEFT) || (cube & PAD_BUTTON_LEFT);
        bool right = (wii & WPAD_BUTTON_RIGHT) || (cube & PAD_BUTTON_RIGHT);
        bool up = (wii & WPAD_BUTTON_UP) || (cube & PAD_BUTTON_UP);
        bool down = (wii & WPAD_BUTTON_DOWN) || (cube & PAD_BUTTON_DOWN);
        if (left != right) {
            selection->campaign = (selection->campaign + AVP_CAMPAIGN_COUNT + right - left) % AVP_CAMPAIGN_COUNT;
            selection->level = 0;
        } else if (up != down) {
            unsigned count = avp_campaigns[selection->campaign].count;
            selection->level = (selection->level + count + down - up) % count;
        } else {
            continue;
        }
        show_level_picker(*selection, false);
    }
}

static bool check_level(GXRModeObj *mode, void *framebuffer)
{
    if (!fatInitDefault()) {
        puts("Nenhum volume FAT encontrado.");
        SYS_Report("AVP: sem volume FAT\n");
        return false;
    }
    bool measure = has_level_marker("wii-memory");
    AvpLevelSelection selection = { AVP_CAMPAIGN_MARINE, 1 };
    if (has_level_marker("wii-level-menu")) {
        bool failed = false;
        unsigned cycle = 0;
        while (select_level(&selection, failed)) {
            AvpMemoryTrace memory = { .cycle = ++cycle };
            if (measure) {
                memory.asset_baseline = avp_memory_asset_used();
                memory.baseline = avp_memory_report("base", &memory);
            }
            failed = !load_level(mode, framebuffer, measure ? &memory : NULL, selection, true);
            if (measure)
                avp_memory_finish(&memory);
        }
        SYS_Report("AVP seletor: saiu\n");
        return true;
    }
    if (!measure)
        return load_level(mode, framebuffer, NULL, selection, false);
    for (unsigned cycle = 1; cycle <= 3; ++cycle) {
        AvpMemoryTrace memory = { .cycle = cycle };
        memory.asset_baseline = avp_memory_asset_used();
        memory.baseline = avp_memory_report("base", &memory);
        bool exited = load_level(mode, framebuffer, &memory, selection, false);
        avp_memory_finish(&memory);
        if (!exited)
            return false;
    }
    return true;
}
#endif

int main(void)
{
#ifndef AVP_RIF_SELF_TEST
    avp_memory_report("entrada", NULL);
#endif
    if (!avp_memory_initialize()) {
        SYS_Report("AVP memoria: MEM2 insuficiente para o pool de ativos\n");
        return EXIT_FAILURE;
    }
    VIDEO_Init();
    GXRModeObj *mode = VIDEO_GetPreferredMode(NULL);
    void *framebuffer = SYS_AllocateFramebuffer(mode);
    if (framebuffer == NULL)
        return EXIT_FAILURE;

    framebuffer = MEM_K0_TO_K1(framebuffer);
    console_init(framebuffer, 20, 20, mode->fbWidth - 40,
                 mode->xfbHeight - 40, mode->fbWidth * VI_DISPLAY_PIX_SZ);
    VIDEO_Configure(mode);
    VIDEO_SetNextFramebuffer(framebuffer);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();
    if (mode->viTVMode & VI_NON_INTERLACE)
        VIDEO_WaitVSync();

    WPAD_Init();
    PAD_Init();
    avp_initialize_engine_math();
#ifndef AVP_RIF_SELF_TEST
    avp_memory_report("plataforma", NULL);
#endif

    puts("Aliens versus Predator Gold | Wii");
    SYS_Report("AVP: video e controles inicializados\n");
    SYS_Report("AVP motor: tabelas matematicas e relogio inicializados\n");
    bool exited = false;
#ifdef AVP_RIF_SELF_TEST
    int result = avp_run_rif_tests();
    if (avp_run_media_tests() != 0)
        result = EXIT_FAILURE;
    if (avp_run_sd_media_tests() != 0)
        result = EXIT_FAILURE;
    if (avp_run_material_tests() != 0)
        result = EXIT_FAILURE;
    if (avp_run_audio_tests() != 0)
        result = EXIT_FAILURE;
    if (avp_run_engine_tests() != 0)
        result = EXIT_FAILURE;
    if (avp_run_memory_tests() != 0)
        result = EXIT_FAILURE;
    SYS_Report("AVP: suite RIF %s\n", result == EXIT_SUCCESS ? "OK" : "FALHOU");
#else
    exited = check_level(mode, framebuffer);
    int result = EXIT_SUCCESS;
#endif
    puts("HOME no Wii Remote ou START no controle de GameCube para sair.");
    fflush(stdout);

    while (!exited) {
        WPAD_ScanPads();
        PAD_ScanPads();
        if ((WPAD_ButtonsDown(WPAD_CHAN_0) & WPAD_BUTTON_HOME) ||
            (PAD_ButtonsDown(PAD_CHAN0) & PAD_BUTTON_START))
            break;

        VIDEO_WaitVSync();
    }

    WPAD_Shutdown();
    return result;
}
