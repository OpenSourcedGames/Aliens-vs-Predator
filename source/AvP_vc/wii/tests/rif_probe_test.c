#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef __wii__
#include <ogc/system.h>
#endif

#include "../avp_core/rif_probe.h"
#include "../avp_core/fastfile.h"
#include "../avp_core/scene_transform.h"
#include "../avp_core/rif_topology.h"
#include "../avp_core/preview_camera.h"
#include "../avp_core/rif_mesh_set.h"
#include "../avp_core/rif_hierarchy.h"

enum {
    HEADER = 12,
    PACKAGE_HEADER = 316,
    PAYLOAD = 5000,
    PLAIN_SIZE = 3 * HEADER + PAYLOAD,
    PACKED_CAPACITY = PACKAGE_HEADER + (9 * (PLAIN_SIZE + 1) + 31) / 32 * 4
};

static unsigned char plain[PLAIN_SIZE];
static unsigned char packed[PACKED_CAPACITY];
static unsigned char archive[20 + 48 + 1 + PACKED_CAPACITY];

static void write_le32(unsigned char *dest, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        dest[i] = (unsigned char)(value >> (8 * i));
}

static void make_plain(void)
{
    memcpy(plain, "REBINFF2", 8);
    memcpy(plain + HEADER, "BLOCK001", 8);
    write_le32(plain + 8, sizeof plain);
    write_le32(plain + HEADER + 8, HEADER + PAYLOAD);
    memset(plain + 2 * HEADER, 255, PAYLOAD);
    memcpy(plain + 2 * HEADER + PAYLOAD, "BLOCK002", 8);
    write_le32(plain + 2 * HEADER + PAYLOAD + 8, HEADER);
}

static size_t make_packed(void)
{
    memset(packed, 0, sizeof packed);
    memcpy(packed, "REBCRIF1", 8);
    write_le32(packed + 12, sizeof plain);
    /* 255 eight-bit codes, followed by two nine-bit codes. */
    write_le32(packed + 16 + 7 * 4, 255);
    write_le32(packed + 16 + 8 * 4, 2);
    for (unsigned i = 0; i < 256; ++i)
        packed[60 + i] = (unsigned char)(255 - i);

    size_t bit_offset = 0;
    for (size_t i = 0; i <= sizeof plain; ++i) {
        unsigned symbol = i == sizeof plain ? 256 : plain[i];
        unsigned width = symbol >= 255 ? 9 : 8;
        unsigned code = symbol >= 255 ? symbol + 255 : symbol;
        for (unsigned bit = width; bit > 0; --bit, ++bit_offset) {
            if ((code >> (bit - 1)) & 1u)
                packed[PACKAGE_HEADER + bit_offset / 8] |= 1u << (bit_offset % 8);
        }
    }
    size_t payload_size = (bit_offset + 31) / 32 * 4;
    write_le32(packed + 8, (uint32_t)payload_size);
    return PACKAGE_HEADER + payload_size;
}

static size_t make_archive(size_t packed_size)
{
    memset(archive, 0, sizeof archive);
    memcpy(archive, "RFFL", 4);
    write_le32(archive + 8, 2);
    write_le32(archive + 12, 48);
    write_le32(archive + 16, (uint32_t)packed_size + 1);
    write_le32(archive + 24, 1);
    memcpy(archive + 28, "dummy", 6);
    write_le32(archive + 36, 1);
    write_le32(archive + 40, (uint32_t)packed_size);
    memcpy(archive + 44, "AvP_Rifs\\GENSHD1.RIF", 21);
    memcpy(archive + 69, packed, packed_size);
    return 69 + packed_size;
}

static int check_archive(const char *label, size_t size, const char *path, FastFileResult expected,
                         RifFormat expected_rif)
{
    FILE *stream = fmemopen(archive, size, "rb");
    FastFileResult result = FASTFILE_IO_ERROR;
    RifProbe rif = { .format = RIF_IO_ERROR };
    FastFileEntry entry;
    if (stream != NULL) {
        result = avp_fastfile_find(stream, path, &entry);
        if (result == FASTFILE_FOUND)
            rif = avp_probe_rif_entry(stream, entry.offset, entry.size, NULL);
        fclose(stream);
    }

    bool passed = result == expected && (result != FASTFILE_FOUND ||
                  (rif.format == expected_rif &&
                   (expected_rif == RIF_INVALID || rif.chunk_count == 2)));
    const char *status = passed ? "OK" : "FALHA";
    printf("%s %s\n", status, label);
#ifdef __wii__
    SYS_Report("AVP FastFile: %s %s\n", status, label);
#endif
    return passed ? 0 : 1;
}

static void make_geometry(void)
{
    static const int32_t coords[] = { -30, 8, 0, INT32_MIN, -2, 45, 20, 0, -10 };
    memset(plain, 0, sizeof plain);
    memcpy(plain, "REBINFF2", 8);
    write_le32(plain + 8, sizeof plain);
    memcpy(plain + 12, "REBSHAPE", 8);
    write_le32(plain + 20, 108);
    memcpy(plain + 24, "SHPRAWVT", 8);
    write_le32(plain + 32, 48);
    for (unsigned i = 0; i < sizeof coords / sizeof coords[0]; ++i)
        write_le32(plain + 36 + 4 * i, (uint32_t)coords[i]);
    memcpy(plain + 72, "SHPPOLYS", 8);
    write_le32(plain + 80, 48);
    write_le32(plain + 104, 1);
    write_le32(plain + 108, 2);
    write_le32(plain + 112, UINT32_MAX);
    write_le32(plain + 116, UINT32_MAX);
    memcpy(plain + 120, "TESTPAD ", 8);
    write_le32(plain + 128, sizeof plain - 120);
}

static int check_geometry(const char *label, unsigned char *data, size_t size, RifFormat format)
{
    FILE *stream = fmemopen(data, size, "rb");
    RifProbe rif = { .format = RIF_IO_ERROR };
    if (stream != NULL) {
        rif = avp_probe_rif(stream, NULL);
        fclose(stream);
    }

    const RifGeometry *geo = &rif.geometry;
    bool passed = rif.format == format && (format == RIF_INVALID ||
                  (rif.chunk_count == 2 && geo->shapes == 1 && geo->vertices == 3 &&
                   geo->polygons == 1 && geo->minimum[0] == INT32_MIN &&
                   geo->minimum[1] == -2 && geo->minimum[2] == -10 &&
                   geo->maximum[0] == 20 && geo->maximum[1] == 8 && geo->maximum[2] == 45));
    const char *status = passed ? "OK" : "FALHA";
    printf("%s %s\n", status, label);
#ifdef __wii__
    SYS_Report("AVP geometria: %s %s\n", status, label);
#endif
    return passed ? 0 : 1;
}

static int check_mesh(const char *label, unsigned char *data, size_t size, RifFormat format,
                      uint32_t capacity, uint32_t expected_triangles)
{
    int32_t positions[3][3];
    uint16_t triangles[2][3];
    RifMesh mesh = { .positions = positions, .triangles = triangles,
                     .vertex_capacity = 3, .triangle_capacity = capacity };
    const RifObserver observer = { .mesh = &mesh };
    RifProbe result = { .format = RIF_IO_ERROR };
    FILE *stream = fmemopen(data, size, "rb");
    if (stream != NULL) {
        result = avp_probe_rif(stream, &observer);
        fclose(stream);
    }

    bool passed = result.format == format && mesh.triangle_count == expected_triangles;
    if (passed && expected_triangles != 0) {
        passed = mesh.vertices == 3 && positions[1][0] == INT32_MIN &&
                 triangles[0][0] == 0 && triangles[0][1] == 1 && triangles[0][2] == 2;
        if (expected_triangles == 2)
            passed = passed && triangles[1][0] == 0 && triangles[1][1] == 2 &&
                     triangles[1][2] == 1;
    }
    const char *status = passed ? "OK" : "FALHA";
    printf("%s %s\n", status, label);
#ifdef __wii__
    SYS_Report("AVP malha: %s %s\n", status, label);
#endif
    return passed ? 0 : 1;
}

enum { OBJECT_SIZE = 88, SHAPE_WITH_HEADER_SIZE = 188 };

static void write_object(unsigned char *out, int32_t position, uint32_t shape, bool rotated)
{
    memcpy(out, "RBOBJECT", 8);
    write_le32(out + 8, OBJECT_SIZE);
    memcpy(out + 12, "OBJHEAD1", 8);
    write_le32(out + 20, OBJECT_SIZE - 12);
    write_le32(out + 44, (uint32_t)position);
    write_le32(out + 64, rotated ? UINT32_C(0x3f800000) : 0);
    write_le32(out + 68, UINT32_C(0x3f800000));
    write_le32(out + 72, position < 0 ? 1201 : 1202);
    write_le32(out + 80, shape);
    out[84] = 'O';
}

static void make_scene(void)
{
    enum { SHAPE_OFFSET = HEADER + OBJECT_SIZE, SECOND_OBJECT = SHAPE_OFFSET + SHAPE_WITH_HEADER_SIZE };
    make_geometry();
    unsigned char children[96];
    memcpy(children, plain + 24, sizeof children);
    memset(plain + HEADER, 0, sizeof plain - HEADER);
    write_object(plain + HEADER, -120, 41, false);

    unsigned char *shape = plain + SHAPE_OFFSET;
    memcpy(shape, "REBSHAPE", 8);
    write_le32(shape + 8, SHAPE_WITH_HEADER_SIZE);
    memcpy(shape + HEADER, "SHPHEAD1", 8);
    write_le32(shape + 20, 80);
    write_le32(shape + 44, 41);
    memcpy(shape + 92, children, sizeof children);
    write_object(plain + SECOND_OBJECT, 120, 41, true);
    memcpy(plain + SECOND_OBJECT + OBJECT_SIZE, "TESTPAD ", 8);
    write_le32(plain + SECOND_OBJECT + OBJECT_SIZE + 8,
               sizeof plain - (SECOND_OBJECT + OBJECT_SIZE));
}

static int check_scene(const char *label, unsigned char *data, size_t size, RifFormat format,
                       uint32_t capacity, uint32_t expected, bool duplicate)
{
    int32_t positions[3][3];
    uint16_t triangles[2][3];
    RifMesh mesh = { .positions = positions, .triangles = triangles,
                     .vertex_capacity = 3, .triangle_capacity = 2 };
    RifObject objects[2];
    RifScene scene = { .objects = objects, .capacity = capacity };
    const RifObserver observer = { .mesh = &mesh, .scene = &scene };
    RifProbe result = { .format = RIF_IO_ERROR };
    FILE *stream = fmemopen(data, size, "rb");
    if (stream != NULL) {
        result = avp_probe_rif(stream, &observer);
        fclose(stream);
    }

    bool passed = result.format == format;
    if (passed && format != RIF_INVALID) {
        RifInstance instances[2];
        uint32_t linked = avp_collect_instances(&mesh, &scene, instances, 2);
        passed = linked == expected && mesh.shape_id == 41 && mesh.ambiguous_id == duplicate &&
                 scene.omitted == 2 - capacity && objects[0].index == 1201 &&
                 (capacity == 1 || objects[1].index == 1202);
        if (passed && linked > 0)
            passed = instances[0].position[0] == -120 && instances[0].rotation[0][0] == 1;
        if (passed && linked > 1)
            passed = instances[1].position[0] == 120 && instances[1].rotation[1][0] == -1 &&
                     instances[1].rotation[0][1] == 1;
    }
    const char *status = passed ? "OK" : "FALHA";
    printf("%s %s\n", status, label);
#ifdef __wii__
    SYS_Report("AVP cena: %s %s\n", status, label);
#endif
    return passed ? 0 : 1;
}

static void make_modules(void)
{
    memset(plain, 0, sizeof plain);
    memcpy(plain, "REBINFF2", 8);
    write_le32(plain + 8, sizeof plain);
    memcpy(plain + 12, "RBOBJECT", 8);
    write_le32(plain + 20, 128);
    memcpy(plain + 24, "MODULEDT", 8);
    write_le32(plain + 32, 116);
    memcpy(plain + 36, "VMDARRAY", 8);
    write_le32(plain + 44, 48);
    write_le32(plain + 48, 2);
    write_le32(plain + 52, 1202);
    write_le32(plain + 56, 3);
    write_le32(plain + 68, UINT32_MAX);
    memcpy(plain + 84, "ADJMDLEP", 8);
    write_le32(plain + 92, 56);
    write_le32(plain + 96, 2);
    write_le32(plain + 100, 1202);
    write_le32(plain + 108, (uint32_t)-8);
    write_le32(plain + 112, 20);
    write_le32(plain + 116, 3);
    write_le32(plain + 120, UINT32_MAX);
    write_le32(plain + 128, 12);
    write_le32(plain + 132, (uint32_t)-4);
    write_le32(plain + 136, 7);
    memcpy(plain + 140, "TESTPAD ", 8);
    write_le32(plain + 148, sizeof plain - 140);
}

static int check_modules(const char *label, unsigned char *data, size_t size, RifFormat format)
{
    FILE *stream = fmemopen(data, size, "rb");
    RifProbe probe = { .format = RIF_IO_ERROR };
    if (stream != NULL) {
        probe = avp_probe_rif(stream, NULL);
        fclose(stream);
    }
    const RifModules *m = &probe.modules;
    bool passed = probe.format == format && (format == RIF_INVALID ||
                  (m->modules == 1 && m->links == 2 && m->branches == 1 &&
                   m->unassigned_links == 1 && m->entry_points == 2 &&
                   m->unassigned_entry_points == 1 && m->entry_minimum[0] == -8 &&
                   m->entry_minimum[1] == -4 && m->entry_minimum[2] == 3 &&
                   m->entry_maximum[0] == 12 && m->entry_maximum[1] == 20 &&
                   m->entry_maximum[2] == 7));
    const char *status = passed ? "OK" : "FALHA";
    printf("%s %s\n", status, label);
#ifdef __wii__
    SYS_Report("AVP modulos: %s %s\n", status, label);
#endif
    return passed ? 0 : 1;
}

enum { TOPOLOGY_MODULE = HEADER + OBJECT_SIZE, TOPOLOGY_FLAGS = TOPOLOGY_MODULE + 116,
       TOPOLOGY_ACOUSTICS = TOPOLOGY_FLAGS + 20, TOPOLOGY_TARGET = TOPOLOGY_ACOUSTICS + 24 };

static void make_topology(int32_t target, bool duplicate)
{
    make_modules();
    memmove(plain + TOPOLOGY_MODULE, plain + 24, 116);
    memset(plain + HEADER, 0, OBJECT_SIZE);
    write_object(plain + HEADER, -1, 41, false);
    write_le32(plain + HEADER + 44, INT32_MAX);
    write_le32(plain + HEADER + 8, TOPOLOGY_TARGET - HEADER);
    write_le32(plain + TOPOLOGY_MODULE + 8, TOPOLOGY_TARGET - TOPOLOGY_MODULE);
    write_le32(plain + TOPOLOGY_MODULE + 28, (uint32_t)target);
    write_le32(plain + TOPOLOGY_MODULE + 36, 0x1024);
    write_le32(plain + TOPOLOGY_MODULE + 40, 71);
    write_le32(plain + TOPOLOGY_MODULE + 76, (uint32_t)target);
    write_le32(plain + TOPOLOGY_MODULE + 80, 0x21);
    memcpy(plain + TOPOLOGY_FLAGS, "MODFLAGS", 8);
    write_le32(plain + TOPOLOGY_FLAGS + 8, 20);
    write_le32(plain + TOPOLOGY_FLAGS + 12, 0x400021);
    memcpy(plain + TOPOLOGY_ACOUSTICS, "MODACOUS", 8);
    write_le32(plain + TOPOLOGY_ACOUSTICS + 8, 24);
    write_le32(plain + TOPOLOGY_ACOUSTICS + 12, 5);
    write_le32(plain + TOPOLOGY_ACOUSTICS + 16, UINT32_C(0x3f000000));
    size_t padding = TOPOLOGY_TARGET;
    unsigned copies = duplicate ? 2 : 1;
    for (unsigned i = 0; i < copies; ++i) {
        memset(plain + padding, 0, OBJECT_SIZE);
        write_object(plain + padding, 1, UINT32_MAX, false);
        write_le32(plain + padding + 72, (uint32_t)target);
        padding += OBJECT_SIZE;
    }
    memset(plain + padding, 0, 92);
    memcpy(plain + padding, "REBSHAPE", 8);
    write_le32(plain + padding + 8, 92);
    memcpy(plain + padding + 12, "SHPHEAD1", 8);
    write_le32(plain + padding + 20, 80);
    write_le32(plain + padding + 44, 41);
    write_le32(plain + padding + 60, 12);
    write_le32(plain + padding + 64, (uint32_t)-8);
    write_le32(plain + padding + 68, 20);
    write_le32(plain + padding + 72, (uint32_t)-4);
    write_le32(plain + padding + 76, 7);
    write_le32(plain + padding + 80, 3);
    padding += 92;
    memcpy(plain + padding, "TESTPAD ", 8);
    write_le32(plain + padding + 8, (uint32_t)(sizeof plain - padding));
}

static int check_topology(const char *label, unsigned char *data, size_t size, RifFormat format,
                          int32_t target, RifReferenceStatus status, bool bounds)
{
    RifTopology topology = { 0 };
    const RifObserver observer = { .topology = &topology };
    RifProbe probe = { .format = RIF_IO_ERROR };
    FILE *stream = fmemopen(data, size, "rb");
    if (stream != NULL) {
        probe = avp_probe_rif(stream, &observer);
        fclose(stream);
    }
    bool passed = probe.format == format;
    if (passed && format == RIF_INVALID) {
        passed = topology.object_count == 0 && topology.reference_count == 0 &&
                 topology.shape_count == 0;
    } else if (passed) {
        const RifMapObject *source, *destination;
        passed = avp_topology_lookup(&topology, 1201, &source) == RIF_REFERENCE_RESOLVED &&
                 source->has_module && source->has_flags && source->flags == 0x400021 &&
                 source->has_acoustics && source->acoustic_environment == 5 &&
                 source->reverb == 0.5f && source->has_bounds == bounds &&
                 (!bounds || (source->origin[0] == INT32_MAX &&
                              source->minimum[0] == INT64_C(2147483639) &&
                              source->maximum[0] == INT64_C(2147483659) &&
                              source->minimum[1] == -4 && source->maximum[1] == 20 &&
                              source->minimum[2] == 3 && source->maximum[2] == 7)) &&
                 avp_topology_lookup(&topology, target, &destination) == status &&
                 (status == RIF_REFERENCE_RESOLVED ? !destination->has_module : destination == NULL);
        if (passed && topology.reference_count == 4) {
            const RifReference *ref = topology.references;
            passed = ref[0].source == 1201 && ref[0].destination == target && !ref[0].entry &&
                     ref[0].status == status && ref[0].flags == 0x1024 &&
                     ref[0].data.link.branch == 3 && ref[0].data.link.spare == 71 &&
                     ref[1].status == RIF_REFERENCE_UNASSIGNED &&
                     ref[2].source == 1201 && ref[2].destination == target && ref[2].entry &&
                     ref[2].status == status && ref[2].flags == 0x21 &&
                     ref[2].data.position[0] == -8 && ref[2].data.position[1] == 20 &&
                     ref[3].status == RIF_REFERENCE_UNASSIGNED;
        } else {
            passed = false;
        }
    }
    avp_topology_dispose(&topology);
    const char *result = passed ? "OK" : "FALHA";
    printf("%s %s\n", result, label);
#ifdef __wii__
    SYS_Report("AVP topologia: %s %s\n", result, label);
#endif
    return passed ? 0 : 1;
}

static int check_topology_reuse(void)
{
    RifTopology topology = { 0 };
    const RifObserver observer = { .topology = &topology };
    make_topology(1202, false);
    FILE *stream = fmemopen(plain, sizeof plain, "rb");
    if (stream == NULL)
        return 1;

    RifProbe first = avp_probe_rif(stream, &observer);
    bool passed = first.format == RIF_UNCOMPRESSED && topology.object_count == 2 &&
                  topology.shape_count == 1 && topology.reference_count == 4;
    void *saved_references = topology.references;
    fclose(stream);

    write_le32(plain + TOPOLOGY_ACOUSTICS + 8, 23);
    stream = fmemopen(plain, sizeof plain, "rb");
    if (stream != NULL) {
        RifProbe bad = avp_probe_rif(stream, &observer);
        passed = passed && bad.format == RIF_INVALID && topology.object_count == 0 &&
                 topology.shape_count == 0 && topology.reference_count == 0 &&
                 topology.references == saved_references;
        fclose(stream);
    } else {
        passed = false;
    }

    make_topology(1202, false);
    stream = fmemopen(plain, sizeof plain, "rb");
    if (stream != NULL) {
        RifProbe last = avp_probe_rif(stream, &observer);
        passed = passed && last.format == RIF_UNCOMPRESSED && topology.object_count == 2 &&
                 topology.shape_count == 1 && topology.reference_count == 4 &&
                 topology.references == saved_references;
        fclose(stream);
    } else {
        passed = false;
    }
    avp_topology_dispose(&topology);
    passed = passed && topology.objects == NULL && topology.shapes == NULL &&
             topology.references == NULL && topology.object_capacity == 0 &&
             topology.shape_capacity == 0 && topology.reference_capacity == 0;
    const char *status = passed ? "OK" : "FALHA";
    printf("%s recarga e descarte da topologia\n", status);
#ifdef __wii__
    SYS_Report("AVP topologia: %s recarga e descarte\n", status);
#endif
    return passed ? 0 : 1;
}

typedef struct {
    unsigned count;
    bool wrong;
} ObservedChunks;

static void inspect_test_chunk(const unsigned char id[AVP_RIF_ID_SIZE], uint32_t size,
                               void *context)
{
    ObservedChunks *observed = context;
    if (observed->count == 0)
        observed->wrong = memcmp(id, "BLOCK001", AVP_RIF_ID_SIZE) != 0 ||
                          size != HEADER + PAYLOAD;
    else if (observed->count == 1)
        observed->wrong |= memcmp(id, "BLOCK002", AVP_RIF_ID_SIZE) != 0 || size != HEADER;
    else
        observed->wrong = true;
    ++observed->count;
}

static int check(const char *name, unsigned char *data, size_t size, RifFormat format)
{
    FILE *stream = fmemopen(data, size, "rb");
    if (stream == NULL) {
        printf("FALHA %s (fmemopen)\n", name);
#ifdef __wii__
        SYS_Report("AVP RIF: FALHA %s (fmemopen)\n", name);
#endif
        return 1;
    }

    ObservedChunks observed = { 0 };
    const RifObserver observer = { .chunk = inspect_test_chunk, .context = &observed };
    RifProbe result = avp_probe_rif(stream, &observer);
    fclose(stream);
    if (result.format != format ||
        (format != RIF_INVALID && (result.chunk_count != 2 ||
                                   result.unpacked_size != sizeof plain ||
                                   observed.wrong || observed.count != 2))) {
        printf("FALHA %s (formato %d, blocos %lu, bytes %lu)\n", name,
               (int)result.format, (unsigned long)result.chunk_count,
               (unsigned long)result.unpacked_size);
#ifdef __wii__
        SYS_Report("AVP RIF: FALHA %s (formato %d, blocos %lu, bytes %lu)\n",
                   name, (int)result.format, (unsigned long)result.chunk_count,
                   (unsigned long)result.unpacked_size);
#endif
        return 1;
    }

    printf("OK %s\n", name);
#ifdef __wii__
    SYS_Report("AVP RIF: OK %s\n", name);
#endif
    return 0;
}

enum { START_BLOCK = 3 * HEADER, START_SIZE = 68, START_RECORD = START_BLOCK + HEADER };

static void make_player_starts(void)
{
    make_plain();
    memcpy(plain + HEADER, "REBENVDT", 8);
    memcpy(plain + 2 * HEADER, "SPECLOBJ", 8);
    write_le32(plain + 2 * HEADER + 8, HEADER + 2 * START_SIZE);
    for (unsigned i = 0; i < 2; ++i) {
        unsigned char *chunk = plain + START_BLOCK + i * START_SIZE;
        memcpy(chunk, "AVPSTART", 8);
        write_le32(chunk + 8, START_SIZE);
        static const int32_t record[] = { -100, 200, -300, 0, 0, -65536, 0, 65536, 0,
                                          65536, 0, 0, -342, 567 };
        for (unsigned j = 0; j < sizeof record / sizeof record[0]; ++j)
            write_le32(chunk + HEADER + 4 * j, (uint32_t)record[j]);
    }
    write_le32(plain + START_RECORD + START_SIZE, 999);
    unsigned filler = START_BLOCK + 2 * START_SIZE;
    memcpy(plain + filler, "FILLER01", 8);
    write_le32(plain + filler + 8, sizeof plain - filler - HEADER);
}

static int check_player_start(const char *label, unsigned char *data, size_t size,
                              RifFormat format, bool present)
{
    RifProbe result = { .format = RIF_IO_ERROR };
    FILE *stream = fmemopen(data, size, "rb");
    if (stream != NULL) {
        result = avp_probe_rif(stream, NULL);
        fclose(stream);
    }
    const RifPlayerStart *start = &result.player_start;
    bool passed = result.format == format && start->present == present;
    if (passed && present) {
        passed = start->position[0] == -100 && start->position[1] == 200 &&
                 start->position[2] == -300 && start->orientation[2][0] == 65536 &&
                 start->orientation[0][2] == -65536 && start->orientation[1][1] == 65536 &&
                 start->module_id[0] == -342 && start->module_id[1] == 567;
    }
    printf("%s %s\n", passed ? "OK" : "FALHA", label);
#ifdef __wii__
    SYS_Report("AVP inicio: %s %s\n", passed ? "OK" : "FALHA", label);
#endif
    return passed ? 0 : 1;
}

static int check_camera(void)
{
    const RifPlayerStart start = {
        .present = true,
        .position = { 500, 900, -1000 },
        .orientation = { { 0, 0, -65536 }, { 0, 65536, 0 }, { 65536, 0, 0 } }
    };
    const double center[3] = { 0, 900, -1000 };
    PreviewCamera at_50, at_60;
    const PreviewMotion forward = { .forward = 1 };
    bool passed = avp_preview_camera_start(&at_50, &start, center, 0.001) &&
                  avp_preview_camera_start(&at_60, &start, center, 0.001);
    if (passed) {
        float view[3][4];
        avp_preview_camera_view(&at_50, view);
        passed = fabsf(view[2][0] + 1) < 1e-5f && fabsf(view[2][3] - 0.5f) < 1e-5f &&
                 fabsf(view[0][2] + 1) < 1e-5f && fabsf(view[1][1] + 1) < 1e-5f;
        for (unsigned i = 0; i < 50; ++i)
            avp_preview_camera_step(&at_50, &forward, 1.0f / 50, 0.8f);
        for (unsigned i = 0; i < 60; ++i)
            avp_preview_camera_step(&at_60, &forward, 1.0f / 60, 0.8f);
        passed = passed && fabsf(at_50.position[0] - 1.3f) < 1e-5f &&
                 fabsf(at_50.position[0] - at_60.position[0]) < 1e-5f &&
                 fabsf(at_60.position[2]) < 1e-5f;
    }
    puts(passed ? "OK camera: eixos e cadencia" : "FALHA camera: eixos e cadencia");
#ifdef __wii__
    SYS_Report("AVP camera: %s eixos e cadencia 50 e 60 Hz\n", passed ? "OK" : "FALHA");
#endif
    return passed ? 0 : 1;
}

static RifFormat probe_mesh_set(unsigned char *data, size_t size, RifObserver *observer)
{
    FILE *stream = fmemopen(data, size, "rb");
    if (stream == NULL)
        return RIF_IO_ERROR;
    RifFormat result = avp_probe_rif(stream, observer).format;
    fclose(stream);
    return result;
}

static int check_mesh_set(void)
{
    enum { FIRST = HEADER + OBJECT_SIZE, SECOND_OBJECT = FIRST + SHAPE_WITH_HEADER_SIZE,
           SECOND = SECOND_OBJECT + OBJECT_SIZE, TAIL = SECOND + SHAPE_WITH_HEADER_SIZE };
    make_scene();
    memcpy(plain + SECOND, plain + FIRST, SHAPE_WITH_HEADER_SIZE);
    write_le32(plain + SECOND + 44, 99);
    write_le32(plain + SECOND + 92 + HEADER + 12, (uint32_t)-50);
    write_le32(plain + SECOND_OBJECT + 80, 99);
    memcpy(plain + TAIL, "TESTPAD ", 8);
    write_le32(plain + TAIL + 8, sizeof plain - TAIL);

    int32_t positions[3][3];
    uint16_t triangles[2][3];
    RifObject objects[2];
    RifScene scene = { .objects = objects, .capacity = 2 };
    RifMesh mesh = { .positions = positions, .triangles = triangles,
                     .vertex_capacity = 3, .triangle_capacity = 2 };
    RifMeshSet set = { .budget = 8192 };
    RifObserver observer = { .mesh = &mesh, .mesh_set = &set, .scene = &scene };
    int failures = 0;
    for (unsigned compressed = 0; compressed < 2; ++compressed) {
        size_t size = compressed ? make_packed() : sizeof plain;
        RifFormat expected = compressed ? RIF_COMPRESSED : RIF_UNCOMPRESSED;
        bool ok = probe_mesh_set(compressed ? packed : plain, size, &observer) == expected &&
                  set.count == 2 && set.omitted == 0 && scene.count == 2;
        if (ok) {
            RifInstance instance[1];
            const RifMesh *first = set.meshes[0], *second = set.meshes[1];
            ok = first->minimum[0] == INT32_MIN && first->maximum[0] == 20 &&
                 second->minimum[0] == -50 && second->maximum[0] == 20 &&
                 first->triangles[0][2] == 2 && second->triangles[0][2] == 2 &&
                 avp_collect_instances(first, &scene, instance, 1) == 1 &&
                 instance[0].position[0] == -120 &&
                 avp_collect_instances(second, &scene, instance, 1) == 1 &&
                 instance[0].position[0] == 120;
        }
        if (!ok)
            ++failures;
    }

    /* A duplicate that exceeds the resident budget still makes the ID ambiguous. */
    bool ok = set.count == 2;
    size_t one_mesh = set.bytes / 2;
    write_le32(plain + SECOND + 44, 41);
    avp_mesh_set_dispose(&set);
    set.budget = one_mesh;
    ok = ok && probe_mesh_set(plain, sizeof plain, &observer) == RIF_UNCOMPRESSED &&
         set.count == 1 && set.omitted == 1 && set.bytes <= set.budget &&
         set.meshes[0]->ambiguous_id;
    if (!ok)
        ++failures;

    write_le32(plain + TAIL + 8, 0);
    ok = probe_mesh_set(plain, sizeof plain, &observer) == RIF_INVALID &&
         set.count == 0 && set.bytes == 0 && set.omitted == 0;
    avp_mesh_set_dispose(&set);
    if (!ok)
        ++failures;
    printf("%s malhas residentes, indices, limites e descarte\n", failures == 0 ? "OK" : "FALHA");
#ifdef __wii__
    SYS_Report("AVP malhas: %s malhas residentes, indices, limites e descarte\n",
               failures == 0 ? "OK" : "FALHA");
#endif
    return failures;
}

static unsigned char *test_chunk(unsigned char *out, const char *name, size_t payload)
{
    memcpy(out, name, 8);
    write_le32(out + 8, (uint32_t)payload + HEADER);
    return out + HEADER;
}

static size_t write_strategy_object(unsigned char *out, const char *name, int32_t x, int32_t shape,
                                    uint32_t type, const uint32_t *fields, size_t count)
{
    size_t bytes = RIF_STRATEGY_HEADER_BYTES + 4 * count;
    write_object(out, x, (uint32_t)shape, false);
    memcpy(out + 84, name, 3);
    write_le32(out + 8, (uint32_t)(OBJECT_SIZE + 2 * HEADER + bytes));
    unsigned char *project = test_chunk(out + OBJECT_SIZE, "OBJPRJDT", HEADER + bytes);
    unsigned char *strategy = test_chunk(project, "AVPSTRAT", bytes);
    memset(strategy, 0, RIF_STRATEGY_HEADER_BYTES);
    write_le32(strategy + 8, type);
    for (size_t i = 0; i < count; ++i)
        write_le32(strategy + RIF_STRATEGY_HEADER_BYTES + 4 * i, fields[i]);
    return OBJECT_SIZE + 2 * HEADER + bytes;
}

static int check_door_records(void)
{
    enum { MORPH_PAYLOAD = 12 + 44 + 12 + 36 + 12 + 12 + 24 };
    make_scene();
    unsigned char shape[SHAPE_WITH_HEADER_SIZE];
    memcpy(shape, plain + HEADER + OBJECT_SIZE, sizeof shape);
    memset(plain + HEADER, 0, sizeof plain - HEADER);

    const uint32_t binary[] = { 0, 2, 7, 0, UINT32_C(0xce363eb3), UINT32_C(0x000e5720), 0 };
    const uint32_t door[] = { 0, 0, 123, 321 };
    size_t next = HEADER;
    next += write_strategy_object(plain + next, "P1", -120, 99, RIF_STRATEGY_BINARY_SWITCH,
                                  binary, sizeof binary / sizeof binary[0]);
    next += write_strategy_object(plain + next, "D1", 120, 41, RIF_STRATEGY_SWITCH_DOOR,
                                  door, sizeof door / sizeof door[0]);
    memcpy(plain + next, shape, sizeof shape);
    write_le32(plain + next + 8, sizeof shape + HEADER + MORPH_PAYLOAD);
    next += sizeof shape;
    unsigned char *morph = test_chunk(plain + next, "SHPMORPH", MORPH_PAYLOAD);
    unsigned char *sub = test_chunk(morph, "SUBSHAPE", 2 * HEADER + 44 + 36);
    unsigned char *head = test_chunk(sub, "SUBSHPHD", 44);
    write_le32(head + 4, 7);
    unsigned char *vertices = test_chunk(head + 44, "SHPRAWVT", 36);
    write_le32(vertices + 4, (uint32_t)-113);
    unsigned char *frame = test_chunk(vertices + 36, "FRMMORPH", 24);
    write_le32(frame, 4);
    write_le32(frame + 4, 32768);
    write_le32(frame + 8, 1);
    write_le32(frame + 12, UINT32_MAX);
    write_le32(frame + 16, 7);
    next += HEADER + MORPH_PAYLOAD;
    const char name[] = "ColonyFixture";
    unsigned char *env = test_chunk(plain + next, "REBENVDT", HEADER + sizeof name);
    memcpy(test_chunk(env, "RIFFNAME", sizeof name), name, sizeof name);
    next += 2 * HEADER + sizeof name;
    test_chunk(plain + next, "TESTPAD ", sizeof plain - next - HEADER);

    static RifMorphScratch scratch;
    int32_t positions[3][3];
    uint16_t triangles[2][3];
    RifMesh mesh = { .positions = positions, .triangles = triangles,
                     .vertex_capacity = 3, .triangle_capacity = 2 };
    RifObject objects[2];
    RifScene scene = { .objects = objects, .capacity = 2 };
    RifMeshSet set = { .budget = 8192 };
    RifObserver observer = { .mesh = &mesh, .mesh_set = &set, .scene = &scene, .morph_scratch = &scratch };
    bool ok = true;
    for (unsigned compressed = 0; compressed < 2; ++compressed) {
        size_t size = compressed ? make_packed() : sizeof plain;
        RifFormat expected = compressed ? RIF_COMPRESSED : RIF_UNCOMPRESSED;
        ok = probe_mesh_set(compressed ? packed : plain, size, &observer) == expected &&
             scene.count == 2 && set.count == 1 && ok;
        if (!ok)
            break;
        const RifObject *panel = &scene.objects[0], *door_object = &scene.objects[1];
        const RifMorph *poses = &set.meshes[0]->morph;
        ok = panel->strategy.type == RIF_STRATEGY_BINARY_SWITCH && panel->strategy.data.binary.mode == 2 &&
             panel->id.low == UINT32_C(0x332d0186) && panel->id.high == UINT32_C(0x00287ebc) &&
             door_object->strategy.type == RIF_STRATEGY_SWITCH_DOOR &&
             door_object->id.low == panel->strategy.data.binary.target.low &&
             door_object->id.high == panel->strategy.data.binary.target.high &&
             poses->frames == 1 && poses->flags == 4 && poses->speed == 32768 &&
             poses->shape[0] == -1 && poses->shape[1] == 7 &&
             poses->positions[0] == set.meshes[0]->positions &&
             poses->positions[1] != NULL && poses->positions[1][0][1] == -113;
    }
    write_le32(frame + 8, 2);
    bool rejects = probe_mesh_set(plain, sizeof plain, &observer) == RIF_INVALID && set.count == 0;
    avp_mesh_set_dispose(&set);
    printf("%s IDs Gold, alvo do painel e poses da porta\n", ok && rejects ? "OK" : "FALHA");
#ifdef __wii__
    SYS_Report("AVP objetos: %s IDs Gold, alvo do painel e poses da porta\n", ok && rejects ? "OK" : "FALHA");
#endif
    return ok && rejects ? 0 : 1;
}

static int check_hierarchy_records(void)
{
    enum {
        NAMED_DATA = HEADER + 12,
        EMPTY_DATA = HEADER + 8,
        FRAMES = 4 + 16 + 2 * 36,
        LEAF_SIZE = HEADER + NAMED_DATA,
        PIVOT_SIZE = HEADER + EMPTY_DATA + LEAF_SIZE,
        ROOT_SIZE = HEADER + NAMED_DATA + HEADER + FRAMES + PIVOT_SIZE + LEAF_SIZE,
        MODEL_SIZE = HEADER + HEADER + 16 + ROOT_SIZE,
        PLACEMENT_SIZE = HEADER + HEADER + 8 + 44 + 4
    };
    make_plain();
    memset(plain + HEADER, 0, sizeof plain - HEADER);
    unsigned char *model = test_chunk(plain + HEADER, "OBJCHIER", MODEL_SIZE - HEADER);
    memcpy(test_chunk(model, "OBHIERNM", 16), "MarineFixture", 14);
    unsigned char *root = test_chunk(model + HEADER + 16, "OBJCHIER", ROOT_SIZE - HEADER);
    unsigned char *name = test_chunk(root, "OBJHIERD", 12);
    write_le32(name, 1);
    write_le32(name + 4, 88);
    memcpy(name + 8, "Tor", 4);
    unsigned char *sequences = test_chunk(root + NAMED_DATA, "OBANALLS", FRAMES);
    write_le32(sequences, 1);
    write_le32(sequences + 4, 2);
    write_le32(sequences + 8, 5);
    write_le32(sequences + 12, 19);
    write_le32(sequences + 16, 1200);
    unsigned char *keyframe = sequences + 20;
    write_le32(keyframe + 12, UINT32_C(0x3f800000));
    write_le32(keyframe + 16, (uint32_t)-210);
    write_le32(keyframe + 32, UINT32_C(0x07000002));
    write_le32(keyframe + 36 + 12, UINT32_C(0x3f800000));
    write_le32(keyframe + 36 + 20, 400);
    write_le32(keyframe + 36 + 28, 45000);
    unsigned char *pivot = test_chunk(sequences + FRAMES, "OBJCHIER", PIVOT_SIZE - HEADER);
    test_chunk(pivot, "OBJHIERD", 8);
    unsigned char *leaf = test_chunk(pivot + EMPTY_DATA, "OBJCHIER", LEAF_SIZE - HEADER);
    memcpy(test_chunk(leaf, "OBJHIERD", 12) + 4, "Lf", 3);
    unsigned char *missing = test_chunk(leaf + NAMED_DATA, "OBJCHIER", LEAF_SIZE - HEADER);
    memcpy(test_chunk(missing, "OBJHIERD", 12) + 4, "Missing", 8);

    size_t next = HEADER + MODEL_SIZE;
    const char *names[] = {"Tor", "Lf", "Lf"};
    for (uint32_t i = 0; i < 3; ++i) {
        unsigned char *object = plain + next;
        write_object(object, 0, 41 + i, false);
        write_le32(object + 24 + 48, 10 + i);
        memcpy(object + 84, names[i], strlen(names[i]) + 1);
        next += OBJECT_SIZE;
    }
    unsigned char *env = test_chunk(plain + next, "REBENVDT", HEADER + PLACEMENT_SIZE);
    unsigned char *special = test_chunk(env, "SPECLOBJ", PLACEMENT_SIZE);
    unsigned char *placement = test_chunk(special, "PLACHIER", PLACEMENT_SIZE - HEADER);
    unsigned char *data = test_chunk(placement, "PLACHIDT", 8 + 44 + 4);
    memcpy(data, "drop", 5);
    write_le32(data + 8, 2);
    write_le32(data + 12, (uint32_t)-237);
    write_le32(data + 36, UINT32_C(0x3f800000));
    write_le32(data + 40, 119);
    write_le32(data + 44, 789);
    write_le32(data + 48, 1);
    next += 2 * HEADER + PLACEMENT_SIZE;
    test_chunk(plain + next, "TESTPAD ", sizeof plain - next - HEADER);

    RifObject objects[4];
    RifScene scene = { .objects = objects, .capacity = 4 };
    RifHierarchySet set = {0};
    RifObserver observer = { .scene = &scene, .hierarchies = &set };
    bool ok = true;
    for (unsigned compressed = 0; compressed < 2 && ok; ++compressed) {
        size_t size = compressed ? make_packed() : sizeof plain;
        RifFormat expected = compressed ? RIF_COMPRESSED : RIF_UNCOMPRESSED;
        ok = probe_mesh_set(compressed ? packed : plain, size, &observer) == expected &&
             set.model_count == 1 && set.section_count == 4 && set.sequence_count == 1 &&
             set.frame_count == 2 && set.placement_count == 1;
        if (!ok)
            break;
        ok = strcmp(set.models[0].name, "MarineFixture") == 0 && set.models[0].section_count == 4 &&
             set.sections[0].parent == -1 && set.sections[0].shape_id == 41 && set.sections[0].object_index == 10 &&
             set.sections[1].parent == 0 && set.sections[1].reference == RIF_REFERENCE_UNASSIGNED &&
             set.sections[2].parent == 1 && set.sections[2].reference == RIF_REFERENCE_AMBIGUOUS &&
             set.sections[3].parent == 0 && set.sections[3].reference == RIF_REFERENCE_MISSING &&
             set.sequences[0].number == 5 && set.sequences[0].sub_number == 19 &&
             set.sequences[0].milliseconds == 1200 && set.frames[0].offset[0] == -210 &&
             set.frames[0].flags == UINT32_C(0x07000002) && set.frames[1].offset[1] == 400 &&
             set.frames[1].time == 45000 && set.placements[0].library_index == 2 &&
             set.placements[0].position[0] == -237 && set.placements[0].orientation[3] == 1 &&
             set.placements[0].id.low == 119 && set.placements[0].id.high == 789;
    }
    write_le32(sequences + 4, 3);
    bool rejects = probe_mesh_set(plain, sizeof plain, &observer) == RIF_INVALID &&
                   set.models == NULL && set.frames == NULL && set.section_count == 0;
    avp_hierarchy_dispose(&set);
    printf("%s hierarquias aninhadas, vinculos, quadros e instancia externa\n", ok && rejects ? "OK" : "FALHA");
#ifdef __wii__
    SYS_Report("AVP hierarquia: %s secoes, vinculos, quadros e instancia externa\n", ok && rejects ? "OK" : "FALHA");
#endif
    return ok && rejects ? 0 : 1;
}

int avp_run_rif_tests(void)
{
    make_plain();
    size_t packed_size = make_packed();
    int failures = check("RIF simples", plain, sizeof plain, RIF_UNCOMPRESSED);
    failures += check("RIF Huffman em varios buffers", packed, packed_size, RIF_COMPRESSED);
    failures += check("RIF simples truncado", plain, sizeof plain - 1, RIF_INVALID);
    failures += check("RIF Huffman truncado", packed, packed_size - 4, RIF_INVALID);

    write_le32(packed + 8, (uint32_t)(packed_size - PACKAGE_HEADER - 4));
    failures += check("dados Huffman insuficientes", packed, packed_size - 4, RIF_INVALID);
    write_le32(packed + 8, (uint32_t)(packed_size - PACKAGE_HEADER));
    write_le32(packed + 16 + 7 * 4, 256);
    failures += check("tabela Huffman invalida", packed, packed_size, RIF_INVALID);

    packed_size = make_packed();
    packed[PACKAGE_HEADER] = 255;
    packed[PACKAGE_HEADER + 1] |= 1;
    failures += check("marcador Huffman adiantado", packed, packed_size, RIF_INVALID);

    plain[0] = 'X';
    packed_size = make_packed();
    failures += check("assinatura interna errada", packed, packed_size, RIF_INVALID);
    make_plain();
    write_le32(plain + HEADER + 8, 0);
    failures += check("bloco com tamanho zero", plain, sizeof plain, RIF_INVALID);
    packed_size = make_packed();
    failures += check("bloco comprimido com tamanho zero", packed, packed_size, RIF_INVALID);

    static const char *const level = "avp_rifs/genshd1.rif";
    make_plain();
    packed_size = make_packed();
    size_t archive_size = make_archive(packed_size);
    failures += check_archive("RFFL com caminho Windows e RIF comprimido", archive_size, level,
                              FASTFILE_FOUND, RIF_COMPRESSED);
    failures += check_archive("entrada ausente no RFFL", archive_size, "avp_rifs/gen.rif",
                              FASTFILE_MISSING, RIF_INVALID);
    failures += check_archive("carga RFFL truncada", archive_size - 1, level,
                              FASTFILE_INVALID, RIF_INVALID);

    write_le32(archive + 40, (uint32_t)packed_size - 4);
    failures += check_archive("RIF limitado ao tamanho da entrada", archive_size, level,
                              FASTFILE_FOUND, RIF_INVALID);
    write_le32(archive + 36, (uint32_t)packed_size + 2);
    failures += check_archive("offset RFFL fora da carga", archive_size, level,
                              FASTFILE_INVALID, RIF_INVALID);
    make_archive(packed_size);
    memset(archive + 44, 'A', 24);
    failures += check_archive("nome RFFL sem terminador", archive_size, level,
                              FASTFILE_INVALID, RIF_INVALID);

    make_geometry();
    packed_size = make_packed();
    failures += check_geometry("vertices assinados e poligono em RIF simples", plain,
                               sizeof plain, RIF_UNCOMPRESSED);
    failures += check_geometry("vertices assinados e poligono em RIF Huffman", packed,
                               packed_size, RIF_COMPRESSED);
    write_le32(plain + 32, 47);
    failures += check_geometry("vertice parcial no bloco", plain, sizeof plain, RIF_INVALID);
    make_geometry();
    write_le32(plain + 80, 49);
    failures += check_geometry("filho que ultrapassa o bloco de forma", plain,
                               sizeof plain, RIF_INVALID);
    make_geometry();
    write_le32(plain + 80, 47);
    failures += check_geometry("poligono parcial no bloco", plain, sizeof plain, RIF_INVALID);

    make_geometry();
    failures += check_mesh("triangulo com indices locais", plain, sizeof plain,
                           RIF_UNCOMPRESSED, 2, 1);
    packed_size = make_packed();
    failures += check_mesh("malha em RIF comprimido", packed, packed_size, RIF_COMPRESSED, 2, 1);
    write_le32(plain + 112, 1);
    failures += check_mesh("quadrilatero convertido em dois triangulos", plain, sizeof plain,
                           RIF_UNCOMPRESSED, 2, 2);
    failures += check_mesh("quadrilatero acima da capacidade do preview", plain, sizeof plain,
                           RIF_UNCOMPRESSED, 1, 0);
    write_le32(plain + 116, 0);
    failures += check_mesh("poligono sem terminador", plain, sizeof plain, RIF_INVALID, 2, 0);
    make_geometry();
    write_le32(plain + 108, 3);
    failures += check_mesh("indice alem dos vertices locais", plain, sizeof plain,
                           RIF_INVALID, 2, 0);
    write_le32(plain + 108, UINT32_MAX - 1);
    failures += check_mesh("indice negativo diferente do terminador", plain, sizeof plain,
                           RIF_INVALID, 2, 0);
    make_geometry();
    unsigned char vertex_chunk[48];
    memcpy(vertex_chunk, plain + 24, sizeof vertex_chunk);
    memcpy(plain + 24, plain + 72, sizeof vertex_chunk);
    memcpy(plain + 72, vertex_chunk, sizeof vertex_chunk);
    failures += check_mesh("poligonos antes dos vertices", plain, sizeof plain,
                           RIF_UNCOMPRESSED, 2, 1);

    make_scene();
    enum { SECOND_OBJECT = HEADER + OBJECT_SIZE + SHAPE_WITH_HEADER_SIZE,
           PADDING = SECOND_OBJECT + OBJECT_SIZE };
    failures += check_scene("objetos antes e depois da forma", plain, sizeof plain,
                            RIF_UNCOMPRESSED, 2, 2, false);
    packed_size = make_packed();
    failures += check_scene("objetos e forma em RIF comprimido", packed, packed_size,
                            RIF_COMPRESSED, 2, 2, false);
    failures += check_scene("registro de objetos cheio", plain, sizeof plain,
                            RIF_UNCOMPRESSED, 1, 1, false);
    write_le32(plain + SECOND_OBJECT + 80, 99);
    failures += check_scene("objeto com outro ID", plain, sizeof plain,
                            RIF_UNCOMPRESSED, 2, 1, false);
    make_scene();
    write_le32(plain + SECOND_OBJECT + 68, UINT32_C(0x7f800000));
    failures += check_scene("orientacao infinita excluida da previa", plain, sizeof plain,
                            RIF_UNCOMPRESSED, 2, 1, false);
    write_le32(plain + SECOND_OBJECT + 64, 0);
    write_le32(plain + SECOND_OBJECT + 68, 0);
    failures += check_scene("orientacao nula excluida da previa", plain, sizeof plain,
                            RIF_UNCOMPRESSED, 2, 1, false);
    make_scene();
    memset(plain + SECOND_OBJECT + 84, 'X', 4);
    failures += check_scene("nome de objeto sem terminador", plain, sizeof plain,
                            RIF_INVALID, 2, 0, false);
    make_scene();
    memcpy(plain + PADDING, plain + HEADER + OBJECT_SIZE, SHAPE_WITH_HEADER_SIZE);
    memcpy(plain + PADDING + SHAPE_WITH_HEADER_SIZE, "TESTPAD ", 8);
    write_le32(plain + PADDING + SHAPE_WITH_HEADER_SIZE + 8,
               sizeof plain - PADDING - SHAPE_WITH_HEADER_SIZE);
    failures += check_scene("ID de forma duplicado nao e instanciado", plain, sizeof plain,
                            RIF_UNCOMPRESSED, 2, 0, true);
    make_scene();
    enum { SHAPE_START = HEADER + OBJECT_SIZE, EMPTY_SHAPE = 92 };
    memmove(plain + SHAPE_START + EMPTY_SHAPE, plain + SHAPE_START, PADDING - SHAPE_START);
    write_le32(plain + SHAPE_START + 8, EMPTY_SHAPE);
    memcpy(plain + PADDING + EMPTY_SHAPE, "TESTPAD ", 8);
    write_le32(plain + PADDING + EMPTY_SHAPE + 8, sizeof plain - PADDING - EMPTY_SHAPE);
    failures += check_scene("forma anterior sem malha tambem torna ID ambiguo", plain,
                            sizeof plain, RIF_UNCOMPRESSED, 2, 0, true);

    make_modules();
    failures += check_modules("ligacoes e coordenadas assinadas", plain, sizeof plain,
                              RIF_UNCOMPRESSED);
    packed_size = make_packed();
    failures += check_modules("topologia em RIF Huffman", packed, packed_size, RIF_COMPRESSED);
    write_le32(plain + 48, UINT32_MAX);
    failures += check_modules("contagem de ligacoes fora do bloco", plain, sizeof plain, RIF_INVALID);
    make_modules();
    write_le32(plain + 92, 55);
    failures += check_modules("registro de passagem parcial", plain, sizeof plain, RIF_INVALID);
    make_modules();
    write_le32(plain + 32, 117);
    failures += check_modules("modulo ultrapassa o objeto pai", plain, sizeof plain, RIF_INVALID);

    make_topology(2, false);
    failures += check_topology("destino posterior com indice fora de ordem", plain, sizeof plain,
                               RIF_UNCOMPRESSED, 2, RIF_REFERENCE_RESOLVED, true);
    make_topology(INT32_MAX, false);
    packed_size = make_packed();
    failures += check_topology("indice esparso e metadados em RIF Huffman", packed, packed_size,
                               RIF_COMPRESSED, INT32_MAX, RIF_REFERENCE_RESOLVED, true);
    write_le32(plain + TOPOLOGY_TARGET + 72, 9);
    failures += check_topology("destino ausente", plain, sizeof plain, RIF_UNCOMPRESSED,
                               INT32_MAX, RIF_REFERENCE_MISSING, true);
    make_topology(1202, true);
    failures += check_topology("destino com indice duplicado", plain, sizeof plain, RIF_UNCOMPRESSED,
                               1202, RIF_REFERENCE_AMBIGUOUS, true);
    make_topology(1202, false);
    write_le32(plain + TOPOLOGY_TARGET + OBJECT_SIZE + 44, 42);
    failures += check_topology("modulo sem forma correspondente", plain, sizeof plain,
                               RIF_UNCOMPRESSED, 1202, RIF_REFERENCE_RESOLVED, false);
    make_topology(1202, false);
    write_le32(plain + TOPOLOGY_FLAGS + 8, 19);
    failures += check_topology("flags de modulo incompletas", plain, sizeof plain, RIF_INVALID,
                               1202, RIF_REFERENCE_MISSING, false);
    make_topology(1202, false);
    write_le32(plain + TOPOLOGY_ACOUSTICS + 8, 23);
    failures += check_topology("acustica de modulo incompleta", plain, sizeof plain, RIF_INVALID,
                               1202, RIF_REFERENCE_MISSING, false);
    failures += check_topology_reuse();

    make_player_starts();
    failures += check_player_start("primeiro AVPSTART com posicao, matriz e ID", plain,
                                   sizeof plain, RIF_UNCOMPRESSED, true);
    packed_size = make_packed();
    failures += check_player_start("AVPSTART em RIF Huffman", packed, packed_size,
                                   RIF_COMPRESSED, true);
    memcpy(plain + 2 * HEADER, "IGNORADO", 8);
    failures += check_player_start("AVPSTART fora do grupo de objetos especiais", plain,
                                   sizeof plain, RIF_UNCOMPRESSED, false);
    make_player_starts();
    write_le32(plain + START_BLOCK + 8, START_SIZE - 4);
    failures += check_player_start("AVPSTART com matriz ou ID truncado", plain,
                                   sizeof plain, RIF_INVALID, false);
    failures += check_camera();
    failures += check_mesh_set();
    failures += check_door_records();
    failures += check_hierarchy_records();

    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

#ifndef __wii__
int avp_run_media_tests(void);
int avp_run_material_tests(void);

int main(void)
{
    int rif = avp_run_rif_tests();
    int media = avp_run_media_tests();
    int materials = avp_run_material_tests();
    return rif == EXIT_SUCCESS && media == 0 && materials == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
#endif
