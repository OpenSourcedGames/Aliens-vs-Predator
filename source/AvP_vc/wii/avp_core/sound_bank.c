#include "sound_bank.h"

#include "asset_bytes.h"

static FastFileResult bank_read(AssetReader *reader, void *dest, uint32_t bytes)
{
    switch (avp_asset_read(reader, dest, bytes)) {
        case ASSET_READ_OK: return FASTFILE_FOUND;
        case ASSET_READ_BOUNDS: return FASTFILE_INVALID;
        case ASSET_READ_IO: return FASTFILE_IO_ERROR;
    }
    return FASTFILE_IO_ERROR;
}

static FastFileResult skip_name(AssetReader *reader)
{
    enum { MAX_NAME_BYTES = 512 };
    for (unsigned i = 0; i < MAX_NAME_BYTES; ++i) {
        unsigned char c;
        FastFileResult result = bank_read(reader, &c, sizeof c);
        if (result != FASTFILE_FOUND)
            return result;
        if (c == '\0')
            return i == 0 ? FASTFILE_INVALID : FASTFILE_FOUND;
    }
    return FASTFILE_INVALID;
}

static FastFileResult index_bank(AvpSoundBank *bank)
{
    AssetReader *reader = &bank->source.reader;
    for (;;) {
        unsigned char keys[2];
        FastFileResult result = bank_read(reader, keys, sizeof keys);
        if (result != FASTFILE_FOUND)
            return result;
        if (keys[0] == 255 && keys[1] == 255)
            return FASTFILE_FOUND;
        AvpSoundBankEntry *entry = &bank->entries[keys[0]];
        if (entry->region.size != 0)
            return FASTFILE_INVALID;
        result = skip_name(reader);
        if (result != FASTFILE_FOUND)
            return result;

        uint32_t start = reader->position;
        unsigned char header[12];
        result = bank_read(reader, header, sizeof header);
        if (result != FASTFILE_FOUND)
            return result;
        uint32_t riff_length = avp_read_le32(header + 4);
        if (memcmp(header, "RIFF", 4) != 0 || memcmp(header + 8, "WAVE", 4) != 0 ||
            riff_length < 4 || riff_length > reader->size - start - 8)
            return FASTFILE_INVALID;

        uint32_t wave_size = riff_length + 8;
        *entry = (AvpSoundBankEntry){
            .region = { .offset = reader->origin + (long)start, .size = wave_size },
            .pitch = keys[1] <= INT8_MAX ? (int8_t)keys[1] : (int8_t)((int)keys[1] - 256)
        };
        if (avp_asset_seek(reader, start + wave_size) != ASSET_READ_OK)
            return FASTFILE_IO_ERROR;
    }
}

FastFileResult avp_sound_bank_open(const char *root, AvpSoundBank *bank)
{
    *bank = (AvpSoundBank){ 0 };
    FastFileResult result = avp_open_asset(root, "fastfile/common.ffl", &bank->source);
    if (result != FASTFILE_FOUND)
        return result;
    result = index_bank(bank);
    if (result != FASTFILE_FOUND)
        avp_sound_bank_close(bank);
    return result;
}

void avp_sound_bank_close(AvpSoundBank *bank)
{
    avp_close_asset(&bank->source);
    memset(bank->entries, 0, sizeof bank->entries);
}

FastFileResult avp_sound_bank_sample(AvpSoundBank *bank, uint8_t id, AssetReader *reader,
                                     int8_t *pitch)
{
    const AvpSoundBankEntry *entry = &bank->entries[id];
    if (entry->region.size == 0)
        return FASTFILE_MISSING;
    if (avp_asset_reader_open(reader, bank->source.reader.stream, &entry->region) != ASSET_READ_OK)
        return FASTFILE_IO_ERROR;
    *pitch = entry->pitch;
    return FASTFILE_FOUND;
}
