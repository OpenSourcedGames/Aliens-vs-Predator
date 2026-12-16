#include "media_decode.h"

#include <string.h>

#include "asset_bytes.h"

static MediaResult media_read(AssetReader *reader, void *dest, uint32_t size)
{
    AssetReadResult result = avp_asset_read(reader, dest, size);
    return result == ASSET_READ_OK ? MEDIA_OK :
           result == ASSET_READ_BOUNDS ? MEDIA_INVALID : MEDIA_IO;
}

static MediaResult read_wave_format(AssetReader *reader, uint32_t size, AvpWave *wave)
{
    unsigned char format[16];
    if (size < sizeof format)
        return MEDIA_INVALID;
    MediaResult result = media_read(reader, format, sizeof format);
    if (result != MEDIA_OK)
        return result;

    wave->channels = avp_read_le16(format + 2);
    wave->rate = avp_read_le32(format + 4);
    wave->bits = avp_read_le16(format + 14);
    if (avp_read_le16(format) != 1 || (wave->channels != 1 && wave->channels != 2) ||
        (wave->bits != 8 && wave->bits != 16))
        return MEDIA_UNSUPPORTED;

    uint32_t stride = wave->channels * (wave->bits / 8);
    return wave->rate != 0 && avp_read_le16(format + 12) == stride &&
           avp_read_le32(format + 8) == (uint64_t)wave->rate * stride
         ? MEDIA_OK : MEDIA_INVALID;
}

MediaResult avp_wave_open(AssetReader *reader, AvpWave *wave)
{
    unsigned char header[12];
    *wave = (AvpWave){ 0 };
    if (avp_asset_seek(reader, 0) != ASSET_READ_OK)
        return MEDIA_IO;
    MediaResult result = media_read(reader, header, sizeof header);
    if (result != MEDIA_OK)
        return result;
    if (memcmp(header, "RIFF", 4) != 0 || memcmp(header + 8, "WAVE", 4) != 0)
        return MEDIA_UNSUPPORTED;

    uint32_t size = avp_read_le32(header + 4);
    if (size < 4 || size > reader->size - 8)
        return MEDIA_INVALID;
    uint32_t limit = size + 8;
    AvpWave parsed = { 0 };
    uint32_t data_size = 0;
    bool has_format = false, has_data = false;
    while (reader->position < limit && !(has_format && has_data)) {
        unsigned char chunk[8];
        if (limit - reader->position < sizeof chunk)
            return MEDIA_INVALID;
        result = media_read(reader, chunk, sizeof chunk);
        if (result != MEDIA_OK)
            return result;
        uint32_t length = avp_read_le32(chunk + 4);
        if ((uint64_t)length + length % 2 > limit - reader->position)
            return MEDIA_INVALID;
        uint32_t next = reader->position + length + length % 2;
        if (memcmp(chunk, "fmt ", 4) == 0 && !has_format) {
            result = read_wave_format(reader, length, &parsed);
            if (result != MEDIA_OK)
                return result;
            has_format = true;
        } else if (memcmp(chunk, "data", 4) == 0 && !has_data) {
            parsed.data_offset = reader->position;
            data_size = length;
            has_data = true;
        }
        if (avp_asset_seek(reader, next) != ASSET_READ_OK)
            return MEDIA_IO;
    }
    if (!has_format || !has_data)
        return MEDIA_INVALID;

    uint32_t stride = parsed.channels * (parsed.bits / 8);
    if (data_size % stride != 0)
        return MEDIA_INVALID;
    parsed.frames = data_size / stride;
    *wave = parsed;
    return MEDIA_OK;
}

MediaResult avp_wave_read(AssetReader *reader, AvpWave *wave, int16_t *dest, uint32_t capacity,
                           uint32_t *frames_read)
{
    unsigned char buffer[512];
    uint32_t stride = wave->channels * (wave->bits / 8);
    uint32_t remaining = wave->frames - wave->cursor;
    if (remaining > capacity)
        remaining = capacity;
    *frames_read = 0;
    if (remaining == 0)
        return MEDIA_OK;
    if (avp_asset_seek(reader, wave->data_offset + wave->cursor * stride) != ASSET_READ_OK)
        return MEDIA_IO;
    while (remaining != 0) {
        uint32_t count = remaining < sizeof buffer / stride ? remaining : sizeof buffer / stride;
        MediaResult result = media_read(reader, buffer, count * stride);
        if (result != MEDIA_OK)
            return result;
        for (uint32_t sample = 0; sample < count * wave->channels; ++sample) {
            int32_t value = wave->bits == 8
                          ? ((int32_t)buffer[sample] - 128) * 256
                          : (int32_t)avp_read_le16(buffer + 2 * sample);
            if (value > INT16_MAX)
                value -= 65536;
            *dest++ = (int16_t)value;
        }
        wave->cursor += count;
        *frames_read += count;
        remaining -= count;
    }
    return MEDIA_OK;
}

static bool pnm_space(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

static MediaResult pnm_number(AssetReader *reader, uint32_t *out, bool last)
{
    unsigned char byte;
    bool comment = false;
    for (;;) {
        MediaResult result = media_read(reader, &byte, 1);
        if (result != MEDIA_OK)
            return result;
        if (byte == '\n')
            comment = false;
        else if (byte == '#')
            comment = true;
        else if (!comment && !pnm_space(byte))
            break;
    }
    uint32_t value = 0;
    do {
        if (byte < '0' || byte > '9' || value > (UINT32_MAX - (byte - '0')) / 10)
            return MEDIA_INVALID;
        value = 10 * value + (byte - '0');
        MediaResult result = media_read(reader, &byte, 1);
        if (result != MEDIA_OK)
            return result;
    } while (!pnm_space(byte));
    if (last && byte == '\r') {
        MediaResult result = media_read(reader, &byte, 1);
        if (result != MEDIA_OK || byte != '\n')
            return result == MEDIA_OK ? MEDIA_INVALID : result;
    }
    if (value == 0)
        return MEDIA_INVALID;
    *out = value;
    return MEDIA_OK;
}

static MediaResult pnm_open(AssetReader *reader, AvpBitmap *bitmap, unsigned char kind)
{
    unsigned char separator;
    MediaResult result = media_read(reader, &separator, 1);
    if (result != MEDIA_OK || !pnm_space(separator))
        return result == MEDIA_OK ? MEDIA_INVALID : result;
    uint32_t width, height, maximum = 1;
    result = pnm_number(reader, &width, false);
    if (result == MEDIA_OK)
        result = pnm_number(reader, &height, kind == '4');
    if (result == MEDIA_OK && kind != '4')
        result = pnm_number(reader, &maximum, true);
    if (result != MEDIA_OK)
        return result;
    if (maximum > 255)
        return MEDIA_UNSUPPORTED;

    unsigned bits = kind == '4' ? 1 : kind == '5' ? 8 : 24;
    uint64_t stride = ((uint64_t)width * bits + 7) / 8;
    if (stride > (reader->size - reader->position) / height)
        return MEDIA_INVALID;
    bitmap->width = width;
    bitmap->height = height;
    bitmap->row_stride = (uint32_t)stride;
    bitmap->pixel_offset = reader->position;
    bitmap->bits = (uint16_t)bits;
    bitmap->top_down = true;
    if (kind == '6') {
        bitmap->rgb_maximum = (uint16_t)maximum;
    } else {
        bitmap->palette_size = (uint16_t)(maximum + 1);
        for (uint32_t i = 0; i <= maximum; ++i) {
            unsigned value = kind == '4' ? 255 * (1 - i)
                                        : (127 + i * (256 * 255 / maximum)) / 256;
            bitmap->palette[i][0] = (uint8_t)value;
            bitmap->palette[i][1] = (uint8_t)value;
            bitmap->palette[i][2] = (uint8_t)value;
            bitmap->palette[i][3] = 255;
        }
    }
    return MEDIA_OK;
}

MediaResult avp_bitmap_open(AssetReader *reader, AvpBitmap *bitmap)
{
    unsigned char header[18];
    unsigned char dib[60];
    *bitmap = (AvpBitmap){ 0 };
    if (avp_asset_seek(reader, 0) != ASSET_READ_OK)
        return MEDIA_IO;
    MediaResult result = media_read(reader, header, 2);
    if (result != MEDIA_OK)
        return result;
    if (header[0] == 'P' && header[1] >= '4' && header[1] <= '6')
        return pnm_open(reader, bitmap, header[1]);
    result = media_read(reader, header + 2, sizeof header - 2);
    if (result != MEDIA_OK)
        return result;
    if (memcmp(header, "BM", 2) != 0)
        return MEDIA_UNSUPPORTED;

    uint32_t dib_size = avp_read_le32(header + 14);
    if (dib_size != 12 && dib_size != 40 && dib_size != 64)
        return MEDIA_UNSUPPORTED;
    result = media_read(reader, dib, dib_size - 4);
    if (result != MEDIA_OK)
        return result;

    bool core = dib_size == 12;
    int32_t width = core ? avp_read_le16(dib) : avp_read_le_i32(dib);
    int32_t height = core ? avp_read_le16(dib + 2) : avp_read_le_i32(dib + 4);
    uint16_t planes = avp_read_le16(dib + (core ? 4 : 8));
    uint16_t bits = avp_read_le16(dib + (core ? 6 : 10));
    if (width <= 0 || height == 0 || height == INT32_MIN || planes != 1)
        return MEDIA_INVALID;
    if ((!core && avp_read_le32(dib + 12) != 0) ||
        (bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 24))
        return MEDIA_UNSUPPORTED;

    uint32_t pixel_offset = avp_read_le32(header + 10);
    uint32_t rows = (uint32_t)(height < 0 ? -height : height);
    uint64_t stride = (((uint64_t)width * bits + 31) / 32) * 4;
    uint32_t palette_size = core ? 0 : avp_read_le32(dib + 28);
    if (bits <= 8 && palette_size == 0)
        palette_size = 1u << bits;
    uint32_t entry_bytes = core ? 3 : 4;
    if (palette_size > 256 || (bits <= 8 && palette_size > (1u << bits)) ||
        pixel_offset < reader->position + palette_size * entry_bytes ||
        pixel_offset > reader->size || stride > (reader->size - pixel_offset) / rows)
        return MEDIA_INVALID;

    for (uint32_t i = 0; i < palette_size; ++i) {
        unsigned char color[4];
        result = media_read(reader, color, entry_bytes);
        if (result != MEDIA_OK)
            return result;
        bitmap->palette[i][0] = color[2];
        bitmap->palette[i][1] = color[1];
        bitmap->palette[i][2] = color[0];
        bitmap->palette[i][3] = 255;
    }
    bitmap->width = (uint32_t)width;
    bitmap->height = rows;
    bitmap->pixel_offset = pixel_offset;
    bitmap->row_stride = (uint32_t)stride;
    bitmap->palette_size = (uint16_t)palette_size;
    bitmap->bits = bits;
    bitmap->top_down = height < 0;
    return MEDIA_OK;
}

MediaResult avp_bitmap_row(AssetReader *reader, const AvpBitmap *bitmap, uint32_t row,
                            uint8_t *rgba, size_t capacity)
{
    if (row >= bitmap->height || bitmap->width > capacity / 4)
        return MEDIA_INVALID;
    uint32_t file_row = bitmap->top_down ? row : bitmap->height - 1 - row;
    if (avp_asset_seek(reader, bitmap->pixel_offset + file_row * bitmap->row_stride) != ASSET_READ_OK)
        return MEDIA_IO;

    unsigned char buffer[192];
    for (uint32_t pixel = 0; pixel < bitmap->width;) {
        uint32_t pixels = bitmap->width - pixel;
        if (pixels > 64)
            pixels = 64;
        uint32_t bytes = (pixels * bitmap->bits + 7) / 8;
        MediaResult result = media_read(reader, buffer, bytes);
        if (result != MEDIA_OK)
            return result;
        for (uint32_t i = 0; i < pixels; ++i, rgba += 4) {
            if (bitmap->bits == 24) {
                if (bitmap->rgb_maximum != 0) {
                    for (unsigned channel = 0; channel < 3; ++channel) {
                        unsigned value = buffer[3 * i + channel];
                        if (value > bitmap->rgb_maximum)
                            return MEDIA_INVALID;
                        rgba[channel] = (uint8_t)(value * 255 / bitmap->rgb_maximum);
                    }
                } else {
                    rgba[0] = buffer[3 * i + 2];
                    rgba[1] = buffer[3 * i + 1];
                    rgba[2] = buffer[3 * i];
                }
                rgba[3] = 255;
            } else {
                unsigned bit = i * bitmap->bits;
                unsigned index = (buffer[bit / 8] >> (8 - bitmap->bits - bit % 8)) &
                                 ((1u << bitmap->bits) - 1);
                if (index >= bitmap->palette_size)
                    return MEDIA_INVALID;
                memcpy(rgba, bitmap->palette[index], 4);
            }
        }
        pixel += pixels;
    }
    return MEDIA_OK;
}
