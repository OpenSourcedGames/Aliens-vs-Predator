#include "../avp_core/rif_material.h"
#include "../avp_core/rif_mesh_set.h"
#include "../avp_core/rif_probe.h"
#include "../avp_core/asset_bytes.h"

#include <string.h>

#ifdef __wii__
#include <ogc/system.h>
#endif

static RifMaterialStorage material_storage;
static RifNormalStorage normal_storage;
static RifMaterials materials;
static RifNormals normals = { .vertices = normal_storage.vertices, .polygons = normal_storage.polygons };

static void put32(unsigned char *out, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        out[i] = (unsigned char)(value >> (8 * i));
}

static void putf(unsigned char *out, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    put32(out, bits);
}

static size_t chunk(unsigned char *out, const char *id, const unsigned char *data, size_t size)
{
    memcpy(out, id, 8);
    put32(out + 8, (uint32_t)(size + 12));
    memcpy(out + 12, data, size);
    return size + 12;
}

static size_t names(unsigned char *out, const char *id, const char *name)
{
    unsigned char table[64] = { 0 };
    size_t length = strlen(name) + 1;
    put32(table, 1);
    put32(table + 4, RIF_MATERIAL_RELATIVE);
    memcpy(table + 24, name, length);
    return chunk(out, id, table, 24 + (length + 3) / 4 * 4);
}

enum { HAS_GLOBAL = 1, HAS_EXTERNAL = 2, BAD_UV = 4, BAD_NAME = 8, UV_INDEX_MISSING = 16,
       BAD_NORMAL = 32, SHORT_NORMAL = 64 };

static size_t make_textured(unsigned char *out, unsigned flags)
{
    unsigned char children[512] = { 0 }, shape[640], poly[36] = { 0 }, vertices[48] = { 0 };
    unsigned char uv[40] = { 0 }, local[16] = { 0 }, table[128];
    unsigned char vertex_normals[48] = { 0 }, face_normals[24] = { 0 };
    put32(poly, 7);
    put32(poly + 4, 1);
    if ((flags & UV_INDEX_MISSING) != 0)
        put32(poly + 12, 1 << 16);
    for (unsigned i = 0; i < 4; ++i)
        put32(poly + 16 + 4 * i, i);
    put32(poly + 32, UINT32_MAX);
    put32(uv, 1);
    put32(uv + 4, (flags & BAD_UV) != 0 ? 5 : 4);
    for (unsigned i = 0; i < 4; ++i) {
        putf(uv + 8 + i * 8, (float)(i * 65536));
        putf(uv + 12 + i * 8, -(float)(i * 65536));
    }
    put32(local, 1);
    memcpy(local + 4, "local.bm0", 10);
    if ((flags & BAD_NAME) != 0)
        memset(local + 4, 'X', sizeof local - 4);
    for (unsigned i = 0; i < 4; ++i)
        putf(vertex_normals + 12 * i + 8, -1.0f);
    putf(face_normals + 12, 0.5f);
    if ((flags & BAD_NORMAL) != 0)
        put32(vertex_normals + 8, UINT32_C(0x7fc00000));

    /* Polygon first exercises independent ordering of UVs, positions and names. */
    size_t length = chunk(children, "SHPPOLYS", poly, sizeof poly);
    length += chunk(children + length, "SHPRAWVT", vertices, sizeof vertices);
    length += chunk(children + length, "SHPUVCRD", uv, sizeof uv);
    length += chunk(children + length, "SHPTEXFN", local, sizeof local);
    length += chunk(children + length, "SHPVNORM", vertex_normals, sizeof vertex_normals);
    length += chunk(children + length, "SHPPNORM", face_normals,
                    sizeof face_normals - ((flags & SHORT_NORMAL) != 0));
    if ((flags & HAS_EXTERNAL) != 0) {
        size_t bytes = names(table, "BMPLSTST", "external.bm0");
        length += chunk(children + length, "SHPEXTFL", table, bytes);
    }
    length = chunk(shape, "REBSHAPE", children, length);
    if ((flags & HAS_GLOBAL) != 0) {
        size_t bytes = names(table, "BMPNAMES", "global.bm0");
        length += chunk(shape + length, "REBENVDT", table, bytes);
    }
    return chunk(out, "REBINFF2", shape, length);
}

static int check(const char *label, unsigned flags, const char *expected)
{
    unsigned char bytes[680];
    size_t length = make_textured(bytes, flags);
    int32_t positions[4][3];
    uint16_t triangles[2][3];
    RifMesh mesh = { .positions = positions, .triangles = triangles,
                     .vertex_capacity = 4, .triangle_capacity = 2, .materials = &materials,
                     .normals = &normals };
    RifObserver observer = { .mesh = &mesh };
    FILE *stream = fmemopen(bytes, length, "rb");
    RifProbe probe = { .format = RIF_IO_ERROR };
    if (stream != NULL) {
        probe = avp_probe_rif(stream, &observer);
        fclose(stream);
    }
    bool passed;
    if (expected == NULL) {
        passed = probe.format == RIF_INVALID;
    } else {
        const RifTextureName *name = avp_rif_texture_name(&materials, 0);
        const RifTriangleMaterial *second = &materials.triangles[1];
        const RifUVGroup *uv = avp_rif_material_uv(&materials, second);
        passed = probe.format == RIF_UNCOMPRESSED && mesh.triangle_count == 2 &&
                 name != NULL && strcmp(name->path, expected) == 0 &&
                 probe.geometry.vertex_normals == 4 && probe.geometry.polygon_normals == 2 &&
                 normals.vertex_count == 4 && normals.polygon_count == 2 &&
                 normals.vertices[3][2] == -1 && normals.polygons[1][0] == 0.5f &&
                 second->normal_index == 1;
        if ((flags & UV_INDEX_MISSING) != 0)
            passed = passed && uv == NULL;
        else
            passed = passed && uv != NULL && second->corner[1] == 2 && second->corner[2] == 3 &&
                     uv->values[second->corner[2]][0] == 196608 &&
                     uv->values[second->corner[2]][1] == -196608;
    }
    const char *status = passed ? "OK" : "FALHA";
    printf("%s %s\n", status, label);
#ifdef __wii__
    SYS_Report("AVP material: %s %s\n", status, label);
#endif
    return passed ? 0 : 1;
}

static int check_resident_materials(void)
{
    unsigned char first[680], second[680], combined[1360];
    size_t first_size = make_textured(first, HAS_GLOBAL);
    size_t second_size = make_textured(second, HAS_EXTERNAL);
    size_t first_shape_size = avp_read_le32(first + 20);
    memcpy(combined, first, 12 + first_shape_size);
    memcpy(combined + 12 + first_shape_size, second + 12, second_size - 12);
    memcpy(combined + first_shape_size + second_size, first + 12 + first_shape_size,
           first_size - 12 - first_shape_size);
    size_t size = first_size + second_size - 12;
    put32(combined + 8, (uint32_t)size);

    int32_t positions[4][3];
    uint16_t triangles[2][3];
    RifMesh mesh = { .positions = positions, .triangles = triangles,
                     .vertex_capacity = 4, .triangle_capacity = 2, .materials = &materials,
                     .normals = &normals };
    RifMeshSet set = { .budget = 65536 };
    RifObserver observer = { .mesh = &mesh, .mesh_set = &set };
    RifProbe probe = { .format = RIF_IO_ERROR };
    FILE *stream = fmemopen(combined, size, "rb");
    if (stream != NULL) {
        probe = avp_probe_rif(stream, &observer);
        fclose(stream);
    }
    bool ok = probe.format == RIF_UNCOMPRESSED && set.count == 2;
    if (ok) {
        const RifMesh *a = set.meshes[0], *b = set.meshes[1];
        const RifTextureName *global = avp_rif_texture_name(a->materials, 0);
        const RifTextureName *external = avp_rif_texture_name(b->materials, 0);
        ok = global != NULL && strcmp(global->path, "global.bm0") == 0 &&
             external != NULL && strcmp(external->path, "external.bm0") == 0 &&
             a->materials->global == b->materials->global && global == a->materials->global &&
             a->materials->uvs != b->materials->uvs && a->normals->vertices != b->normals->vertices &&
             a->normals->vertices[3][2] == -1 && b->normals->polygons[1][0] == 0.5f;
    }
    avp_mesh_set_dispose(&set);
    printf("%s materiais residentes e nomes globais compartilhados\n", ok ? "OK" : "FALHA");
#ifdef __wii__
    SYS_Report("AVP material: %s materiais residentes e nomes globais compartilhados\n",
               ok ? "OK" : "FALHA");
#endif
    return ok ? 0 : 1;
}

int avp_run_material_tests(void)
{
    materials = avp_rif_material_buffer(&material_storage);
    int failures = check("SHPTEXFN, UV por canto e normais", 0, "local.bm0");
    failures += check("BMPNAMES tem prioridade sobre SHPTEXFN", HAS_GLOBAL, "global.bm0");
    failures += check("BMPLSTST tem prioridade sobre BMPNAMES",
                      HAS_GLOBAL | HAS_EXTERNAL, "external.bm0");
    failures += check("grupo UV alem dos quatro cantos", BAD_UV, NULL);
    failures += check("nome local sem terminador", BAD_NAME, NULL);
    failures += check("indice de UV ausente usa cor solida", UV_INDEX_MISSING, "local.bm0");
    failures += check("normal de vertice nao finita", BAD_NORMAL, NULL);
    failures += check("normal de poligono parcial", SHORT_NORMAL, NULL);
    failures += check_resident_materials();
    return failures;
}
