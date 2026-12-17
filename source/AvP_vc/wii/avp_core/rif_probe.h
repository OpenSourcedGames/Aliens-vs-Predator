#ifndef AVP_WII_RIF_PROBE_H
#define AVP_WII_RIF_PROBE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "rif_strategy.h"

typedef struct RifMaterials RifMaterials;

typedef enum {
    RIF_INVALID,
    RIF_UNCOMPRESSED,
    RIF_COMPRESSED,
    RIF_IO_ERROR,
    RIF_NO_MEMORY
} RifFormat;

typedef struct {
    uint32_t shapes;
    uint32_t vertices;
    uint32_t polygons;
    uint32_t vertex_normals;
    uint32_t polygon_normals;
    int32_t minimum[3];
    int32_t maximum[3];
} RifGeometry;

typedef struct {
    uint32_t modules;
    uint32_t links;
    uint32_t branches;
    uint32_t unassigned_links;
    uint32_t entry_points;
    uint32_t unassigned_entry_points;
    int32_t entry_minimum[3];
    int32_t entry_maximum[3];
} RifModules;

typedef struct {
    bool present;
    int32_t position[3];
    int32_t orientation[3][3];
    int32_t module_id[2];
} RifPlayerStart;

enum { RIF_DEATH_VOLUMES = 64 };

typedef struct {
    RifDeathVolume volumes[RIF_DEATH_VOLUMES];
    uint32_t count;
    uint32_t omitted;
} RifDeathVolumes;

enum { RIF_ALIEN_SPAWNS = 64 };

typedef struct {
    char name[RIF_OBJECT_NAME_BYTES];
    int32_t position[3];
    uint32_t orientation;
    uint32_t flags;
} RifAlienSpawn;

typedef struct {
    RifAlienSpawn spawns[RIF_ALIEN_SPAWNS];
    uint32_t count;
    uint32_t omitted;
} RifAlienSpawns;

typedef struct {
    RifFormat format;
    uint32_t unpacked_size;
    uint32_t chunk_count;
    RifGeometry geometry;
    RifModules modules;
    RifPlayerStart player_start;
    RifDeathVolumes hazards;
    RifAlienSpawns aliens;
    char environment_name[RIF_OBJECT_NAME_BYTES];
} RifProbe;

enum { AVP_RIF_ID_SIZE = 8 };

enum { RIF_PREVIEW_NORMALS = 2048, RIF_MORPH_VERTICES = 2048, RIF_MORPH_SUBSHAPES = 8 };

typedef struct {
    float (*vertices)[3];
    float (*polygons)[3];
    uint32_t vertex_count;
    uint32_t polygon_count;
} RifNormals;

typedef struct {
    float vertices[RIF_PREVIEW_NORMALS][3];
    float polygons[RIF_PREVIEW_NORMALS][3];
} RifNormalStorage;

typedef struct {
    int32_t normal_index;
    uint32_t flags;
    uint16_t indices[4];
    uint8_t corners;
} RifPolygon;

typedef struct {
    uint32_t frames;
    uint32_t flags;
    int32_t speed;
    int32_t shape[2];
    int32_t (*positions[2])[3];
} RifMorph;

typedef struct {
    int32_t positions[RIF_MORPH_SUBSHAPES][RIF_MORPH_VERTICES][3];
} RifMorphScratch;

typedef struct {
    int32_t (*positions)[3];
    uint16_t (*triangles)[3];
    RifPolygon *polygons;
    uint32_t vertex_capacity;
    uint32_t triangle_capacity;
    uint32_t vertices;
    uint32_t triangle_count;
    uint32_t polygon_count;
    int32_t minimum[3];
    int32_t maximum[3];
    int32_t shape_id;
    bool ambiguous_id;
    RifMaterials *materials;
    RifNormals *normals;
    RifMorph morph;
} RifMesh;

typedef struct {
    int32_t shape_id;
    int32_t index;
    uint32_t flags;
    int32_t position[3];
    float orientation[4];
    char name[RIF_OBJECT_NAME_BYTES];
    RifObjectId id;
    RifStrategy strategy;
} RifObject;

typedef struct {
    RifObject *objects;
    uint32_t capacity;
    uint32_t count;
    uint32_t omitted;
} RifScene;

typedef struct RifTopology RifTopology;
typedef struct RifMeshSet RifMeshSet;
struct RifHierarchySet;

typedef struct {
    void (*chunk)(const unsigned char id[AVP_RIF_ID_SIZE], uint32_t size, void *context);
    void *context;
    RifMesh *mesh;
    RifScene *scene;
    RifTopology *topology;
    /* When supplied, mesh serves as the scratch buffer for successive resident meshes. */
    RifMeshSet *mesh_set;
    RifMorphScratch *morph_scratch;
    struct RifHierarchySet *hierarchies;
} RifObserver;

RifProbe avp_probe_rif(FILE *stream, const RifObserver *observer);
/* The caller must supply an entry already bounded by the containing file. */
RifProbe avp_probe_rif_entry(FILE *stream, long offset, uint32_t size,
                             const RifObserver *observer);

#endif
