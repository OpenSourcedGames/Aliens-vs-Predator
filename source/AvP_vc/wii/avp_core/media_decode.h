#ifndef AVP_WII_MEDIA_DECODE_H
#define AVP_WII_MEDIA_DECODE_H

#include "asset_reader.h"

typedef enum {
    MEDIA_OK,
    MEDIA_INVALID,
    MEDIA_UNSUPPORTED,
    MEDIA_IO
} MediaResult;

typedef struct {
    uint32_t rate;
    uint32_t frames;
    uint32_t data_offset;
    uint32_t cursor;
    uint16_t channels;
    uint16_t bits;
} AvpWave;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t pixel_offset;
    uint32_t row_stride;
    uint16_t palette_size;
    uint16_t bits;
    uint16_t rgb_maximum;
    bool top_down;
    uint8_t palette[256][4];
} AvpBitmap;

MediaResult avp_wave_open(AssetReader *reader, AvpWave *wave);
/* dest has space for capacity * wave->channels samples. Samples are signed and native-endian. */
MediaResult avp_wave_read(AssetReader *reader, AvpWave *wave, int16_t *dest, uint32_t capacity,
                           uint32_t *frames_read);
MediaResult avp_bitmap_open(AssetReader *reader, AvpBitmap *bitmap);
/* Read one row in top-to-bottom display order. rgba must hold width * 4 bytes. */
MediaResult avp_bitmap_row(AssetReader *reader, const AvpBitmap *bitmap, uint32_t row,
                            uint8_t *rgba, size_t capacity);

#endif
