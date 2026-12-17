#include "../avp_core/asset_source.h"
#include "../avp_core/media_decode.h"

#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

#ifdef __wii__
#include <fat.h>
#include <ogc/system.h>
#endif

static void put32(unsigned char *bytes, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        bytes[i] = (unsigned char)(value >> (8 * i));
}

static int check(const char *name, bool passed)
{
    const char *status = passed ? "OK" : "FALHA";
    printf("%s %s\n", status, name);
#ifdef __wii__
    SYS_Report("AVP midia: %s %s\n", status, name);
#endif
    return passed ? 0 : 1;
}

static size_t make_wave(unsigned char *data, bool stereo)
{
    memcpy(data, "RIFF", 4);
    memcpy(data + 8, "WAVEJUNK", 8);
    put32(data + 16, 1);
    data[20] = 42;
    memcpy(data + 22, "fmt ", 4);
    put32(data + 26, 16);
    data[30] = 1;
    data[32] = stereo ? 2 : 1;
    put32(data + 34, 22050);
    put32(data + 38, stereo ? 88200 : 22050);
    data[42] = stereo ? 4 : 1;
    data[44] = stereo ? 16 : 8;
    memcpy(data + 46, "data", 4);
    if (stereo) {
        put32(data + 50, 8);
        put32(data + 54, UINT32_C(0x7fff8000));
        put32(data + 58, UINT32_C(0xffff0001));
        put32(data + 4, 54);
        return 62;
    }
    put32(data + 50, 3);
    data[54] = 0;
    data[55] = 128;
    data[56] = 255;
    put32(data + 4, 50);
    return 58;
}

static size_t make_bitmap(unsigned char *data, bool indexed)
{
    data[0] = 'B';
    data[1] = 'M';
    put32(data + 14, 40);
    put32(data + 18, 2);
    put32(data + 22, indexed ? UINT32_MAX : 2);
    data[26] = 1;
    data[28] = indexed ? 2 : 24;
    if (indexed) {
        put32(data + 10, 62);
        put32(data + 46, 2);
        memcpy(data + 54, (unsigned char[]){ 10, 20, 30, 0, 60, 50, 40, 0 }, 8);
        data[62] = 0x10;
        put32(data + 2, 66);
        return 66;
    }
    put32(data + 10, 54);
    memcpy(data + 54, (unsigned char[]){ 1, 2, 3, 4, 5, 6, 0, 0,
                                         7, 8, 9, 10, 11, 12, 0, 0 }, 16);
    put32(data + 2, 70);
    return 70;
}

static void make_media_archive(unsigned char *archive, size_t *length,
                               const unsigned char *a, uint32_t a_size,
                               const unsigned char *b, uint32_t b_size)
{
    memcpy(archive, "RFFL", 4);
    put32(archive + 8, 2);
    put32(archive + 12, 48);
    put32(archive + 16, a_size + b_size);
    put32(archive + 24, a_size);
    memcpy(archive + 28, "SOUND\\TONE.WAV", 15);
    put32(archive + 44, a_size);
    put32(archive + 48, b_size);
    memcpy(archive + 52, "TEX\\SAMPLE.BM0", 15);
    memcpy(archive + 68, a, a_size);
    memcpy(archive + 68 + a_size, b, b_size);
    *length = 68 + a_size + b_size;
}

static int check_cached_directory(const unsigned char *data, size_t length)
{
    FILE *stream = fmemopen((void *)data, length, "rb");
    FastFileDirectory directory = {0};
    FastFileEntry entry;
    bool ok = stream != NULL &&
              avp_fastfile_find_cached(stream, "sound/tone.wav", &entry, &directory, 1) == FASTFILE_FOUND &&
              directory.bytes == NULL &&
              avp_fastfile_find_cached(stream, "sound/tone.wav", &entry, &directory, 256) == FASTFILE_FOUND &&
              directory.size == 48 && directory.bytes != NULL && entry.offset == 68 &&
              avp_fastfile_find_cached(stream, "TEX/sample.bm0", &entry, &directory, 0) == FASTFILE_FOUND &&
              entry.offset > 68 &&
              avp_fastfile_find_cached(stream, "TEX/sample.bm", &entry, &directory, 0) == FASTFILE_MISSING;
    free(directory.bytes);
    if (stream != NULL)
        fclose(stream);

    unsigned char invalid[240];
    memcpy(invalid, data, length);
    put32(invalid + 44, UINT32_MAX);
    stream = fmemopen(invalid, length, "rb");
    directory = (FastFileDirectory){0};
    ok = ok && stream != NULL &&
         avp_fastfile_find_cached(stream, "sound/tone.wav", &entry, &directory, 256) == FASTFILE_INVALID &&
         directory.bytes == NULL;
    free(directory.bytes);
    if (stream != NULL)
        fclose(stream);
    return check("indice RFFL reutilizado, limite e registro posterior invalido", ok);
}

static int check_pnm(const char *label, unsigned char *data, size_t size,
                     MediaResult expected, const unsigned char rgba[8])
{
    FILE *stream = fmemopen(data, size, "rb");
    AssetReader reader;
    AvpBitmap bitmap;
    bool passed = false;
    if (stream != NULL) {
        if (avp_asset_reader_open(&reader, stream, NULL) == ASSET_READ_OK) {
            MediaResult status = avp_bitmap_open(&reader, &bitmap);
            passed = status == expected;
            if (passed && status == MEDIA_OK) {
                unsigned char row[8];
                passed = bitmap.width == 2 && bitmap.height == 1 &&
                         avp_bitmap_row(&reader, &bitmap, 0, row, sizeof row) == MEDIA_OK &&
                         memcmp(row, rgba, sizeof row) == 0;
            }
        }
        fclose(stream);
    }
    return check(label, passed);
}

int avp_run_media_tests(void)
{
    unsigned char wave_bytes[80] = { 0 }, bmp_bytes[80] = { 0 }, archive[240] = { 0 };
    size_t wave_size = make_wave(wave_bytes, true);
    size_t bmp_size = make_bitmap(bmp_bytes, true);
    size_t archive_size;
    make_media_archive(archive, &archive_size, wave_bytes, (uint32_t)wave_size,
                        bmp_bytes, (uint32_t)bmp_size);
    FILE *stream = fmemopen(archive, archive_size, "rb");
    if (stream == NULL)
        return check("abertura dos dados de teste", false);

    AssetReader reader;
    FastFileEntry entry;
    AvpWave wave;
    AvpBitmap bmp;
    int16_t samples[4];
    uint8_t rgba[8];
    uint32_t frames;
    bool opened = avp_fastfile_find(stream, "sound/tone.wav", &entry) == FASTFILE_FOUND &&
                  avp_asset_reader_open(&reader, stream, &entry) == ASSET_READ_OK;
    int failures = check("PCM16 em uma entrada FastFile", opened &&
                         avp_wave_open(&reader, &wave) == MEDIA_OK && wave.channels == 2 &&
                         wave.rate == 22050 && wave.frames == 2 &&
                         avp_wave_read(&reader, &wave, samples, 1, &frames) == MEDIA_OK &&
                         frames == 1 && samples[0] == INT16_MIN && samples[1] == INT16_MAX &&
                         avp_wave_read(&reader, &wave, samples, 2, &frames) == MEDIA_OK &&
                         frames == 1 && samples[0] == 1 && samples[1] == -1);
    failures += check_cached_directory(archive, archive_size);
    unsigned char marker = 0;
    failures += check("leitura nao invade a entrada vizinha", opened &&
                      avp_asset_seek(&reader, reader.size - 1) == ASSET_READ_OK &&
                      avp_asset_read(&reader, rgba, 2) == ASSET_READ_BOUNDS &&
                      reader.position == reader.size - 1 &&
                      avp_asset_read(&reader, &marker, 1) == ASSET_READ_OK && marker == 255 &&
                      avp_asset_read(&reader, &marker, 1) == ASSET_READ_BOUNDS &&
                      avp_asset_seek(&reader, reader.size + 1) == ASSET_READ_BOUNDS);
    bool texture = avp_fastfile_find(stream, "TEX/sample.bm0", &entry) == FASTFILE_FOUND &&
                   avp_asset_reader_open(&reader, stream, &entry) == ASSET_READ_OK;
    failures += check("bitmap paletizado top-down em FastFile", texture &&
                      avp_bitmap_open(&reader, &bmp) == MEDIA_OK && bmp.top_down &&
                      avp_bitmap_row(&reader, &bmp, 0, rgba, sizeof rgba) == MEDIA_OK &&
                      memcmp(rgba, (unsigned char[]){30,20,10,255, 40,50,60,255}, 8) == 0);
    if (texture) {
        archive[entry.offset + 62] = 0x30;
        /* Reopen the buffer so the test sees the modified palette index. */
        fclose(stream);
        stream = fmemopen(archive, archive_size, "rb");
        texture = stream != NULL;
    }
    failures += check("indice fora da paleta", texture &&
                      avp_asset_reader_open(&reader, stream, &entry) == ASSET_READ_OK &&
                      avp_bitmap_open(&reader, &bmp) == MEDIA_OK &&
                      avp_bitmap_row(&reader, &bmp, 0, rgba, sizeof rgba) == MEDIA_INVALID);
    if (stream != NULL)
        fclose(stream);

    memset(bmp_bytes, 0, sizeof bmp_bytes);
    bmp_size = make_bitmap(bmp_bytes, false);
    stream = fmemopen(bmp_bytes, bmp_size, "rb");
    failures += check("BMP24 bottom-up com preenchimento de linha", stream != NULL &&
                      avp_asset_reader_open(&reader, stream, NULL) == ASSET_READ_OK &&
                      avp_bitmap_open(&reader, &bmp) == MEDIA_OK && !bmp.top_down &&
                      avp_bitmap_row(&reader, &bmp, 0, rgba, sizeof rgba) == MEDIA_OK &&
                      memcmp(rgba, (unsigned char[]){9,8,7,255, 12,11,10,255}, 8) == 0);
    if (stream != NULL)
        fclose(stream);
    stream = fmemopen(bmp_bytes, bmp_size - 1, "rb");
    failures += check("BMP cortado ao fim do recurso", stream != NULL &&
                      avp_asset_reader_open(&reader, stream, NULL) == ASSET_READ_OK &&
                      avp_bitmap_open(&reader, &bmp) == MEDIA_INVALID);
    if (stream != NULL)
        fclose(stream);

    memset(wave_bytes, 0, sizeof wave_bytes);
    wave_size = make_wave(wave_bytes, false);
    stream = fmemopen(wave_bytes, wave_size, "rb");
    failures += check("PCM8 mono com JUNK impar", stream != NULL &&
                      avp_asset_reader_open(&reader, stream, NULL) == ASSET_READ_OK &&
                      avp_wave_open(&reader, &wave) == MEDIA_OK &&
                      avp_wave_read(&reader, &wave, samples, 4, &frames) == MEDIA_OK &&
                      frames == 3 && samples[0] == -32768 && samples[1] == 0 && samples[2] == 32512);
    if (stream != NULL)
        fclose(stream);
    stream = fmemopen(wave_bytes, wave_size - 1, "rb");
    failures += check("RIFF declarado ultrapassa o recurso", stream != NULL &&
                      avp_asset_reader_open(&reader, stream, NULL) == ASSET_READ_OK &&
                      avp_wave_open(&reader, &wave) == MEDIA_INVALID);
    if (stream != NULL)
        fclose(stream);

    AssetSource source;
    failures += check("nomes de recurso sao relativos ao volume",
                      avp_open_asset("sd:/apps/avp-gold/data", "../tone.wav", &source) == FASTFILE_INVALID &&
                      source.reader.stream == NULL);

    unsigned char ppm[] = "P6\n# linha de comentario\n2 1\n15\r\n\012\000\017\000\001\002";
    failures += check_pnm("P6 RGB com CRLF e primeiro byte de imagem branco", ppm, sizeof ppm - 1,
                          MEDIA_OK, (unsigned char[]){170,0,255,255, 0,17,34,255});
    unsigned char pgm[] = "P5\n2 1\n3\n\001\003";
    failures += check_pnm("P5 com escala de cinza", pgm, sizeof pgm - 1, MEDIA_OK,
                          (unsigned char[]){85,85,85,255, 255,255,255,255});
    unsigned char pbm[] = "P4\n2 1\n\100";
    failures += check_pnm("P4 com bits em ordem MSB", pbm, sizeof pbm - 1, MEDIA_OK,
                          (unsigned char[]){255,255,255,255, 0,0,0,255});
    failures += check_pnm("PNM com raster truncado", ppm, sizeof ppm - 2, MEDIA_INVALID, NULL);
    return failures;
}

#ifdef __wii__
int avp_run_sd_media_tests(void)
{
    static const char root[] = "sd:/apps/avp-tests/data";
    if (!fatInitDefault())
        return 0;
    FILE *marker = fopen("sd:/apps/avp-tests/data/media.enabled", "rb");
    if (marker == NULL)
        return 0;
    fclose(marker);

    AssetSource source;
    AvpWave wave;
    int16_t samples[4];
    uint32_t frames;
    bool ok = avp_open_asset(root, ".\\sound\\tone.wav", &source) == FASTFILE_FOUND &&
              source.archived && avp_wave_open(&source.reader, &wave) == MEDIA_OK &&
              wave.channels == 2 &&
              avp_wave_read(&source.reader, &wave, samples, 1, &frames) == MEDIA_OK &&
              frames == 1 && samples[0] == INT16_MIN && samples[1] == INT16_MAX &&
              avp_wave_read(&source.reader, &wave, samples, 1, &frames) == MEDIA_OK &&
              frames == 1 && samples[0] == 1 && samples[1] == -1;
    SYS_Report("AVP SD: WAV %" PRIu32 " leituras, %" PRIu64 " bytes, %" PRIu32 " saltos\n",
               source.reader.reads, source.reader.bytes_read, source.reader.seeks);
    avp_close_asset(&source);
    int failures = check("WAV em FastFile no SD virtual", ok);

    AvpBitmap bitmap;
    uint8_t rgba[8];
    ok = avp_open_asset(root, "tex/sample.bm0", &source) == FASTFILE_FOUND && source.archived &&
         avp_bitmap_open(&source.reader, &bitmap) == MEDIA_OK && bitmap.width == 2 &&
         avp_bitmap_row(&source.reader, &bitmap, 0, rgba, sizeof rgba) == MEDIA_OK &&
         memcmp(rgba, (unsigned char[]){30,20,10,255, 40,50,60,255}, 8) == 0;
    SYS_Report("AVP SD: BMP %" PRIu32 " leituras, %" PRIu64 " bytes, %" PRIu32 " saltos\n",
               source.reader.reads, source.reader.bytes_read, source.reader.seeks);
    avp_close_asset(&source);
    failures += check("bitmap em FastFile no SD virtual", ok);
    return failures;
}
#endif
