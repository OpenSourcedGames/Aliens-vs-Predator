#include "music_wii.h"

#include <aesndlib.h>
#include <errno.h>
#include <gccore.h>
#include <ogc/irq.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "../avp_core/audio.h"
#include "../avp_core/cd_tracks.h"
#include "../avp_core/media_decode.h"
#include "memory_wii.h"

enum {
    MUSIC_BLOCKS = 8,
    MUSIC_BLOCK_BYTES = 8 * DSP_STREAMBUFFER_SIZE,
    MUSIC_PREFILL = 2,
    MUSIC_STACK_BYTES = 16 * 1024,
    MUSIC_PRIORITY = 128
};

typedef enum {
    MUSIC_READING,
    MUSIC_EOF,
    MUSIC_CANCELLED,
    MUSIC_ABSENT,
    MUSIC_ERROR
} MusicState;

static struct {
    char path[512];
    const char *root;
    AvpLevelSelection selection;
    int16_t (*pcm)[MUSIC_BLOCK_BYTES / 2];
    lwp_t worker;
    AESNDPB *voice;
    uint32_t write, read;
    uint32_t sizes[MUSIC_BLOCKS];
    uint32_t rate;
    uint16_t channels;
    MusicState state;
    unsigned underruns;
    bool cancel;
    bool borrowed;
    bool draining;
    bool finished;
    bool advance;
    bool played;
} music;

static const uint8_t silence[2 * DSP_STREAMBUFFER_SIZE];

static MusicState fill_music(AssetReader *reader)
{
    AvpWave wave;
    if (avp_wave_open(reader, &wave) != MEDIA_OK ||
        wave.rate == 0 || wave.rate > 48000 || wave.frames == 0)
        return MUSIC_ERROR;

    u32 irq = IRQ_Disable();
    music.rate = wave.rate;
    music.channels = wave.channels;
    IRQ_Restore(irq);
    uint32_t frame_bytes = wave.channels * sizeof(int16_t);
    while (wave.cursor < wave.frames) {
        irq = IRQ_Disable();
        bool cancel = music.cancel;
        bool full = music.write - music.read == MUSIC_BLOCKS;
        unsigned slot = music.write % MUSIC_BLOCKS;
        IRQ_Restore(irq);
        if (cancel)
            return MUSIC_CANCELLED;
        if (full) {
            usleep(2000);
            continue;
        }
        uint32_t frames;
        if (avp_wave_read(reader, &wave, music.pcm[slot],
                          MUSIC_BLOCK_BYTES / frame_bytes, &frames) != MEDIA_OK || frames == 0)
            return MUSIC_ERROR;
        irq = IRQ_Disable();
        music.sizes[slot] = frames * frame_bytes;
        ++music.write;
        IRQ_Restore(irq);
    }
    return MUSIC_EOF;
}

static MusicState read_wave(FILE *file)
{
    AssetReader reader;
    MusicState state = avp_asset_reader_open(&reader, file, NULL) == ASSET_READ_OK
                       ? fill_music(&reader) : MUSIC_ERROR;
    fclose(file);
    return state;
}

static void publish_music_state(MusicState state)
{
    u32 irq = IRQ_Disable();
    music.state = state;
    IRQ_Restore(irq);
}

static bool wait_for_track_change(void)
{
    for (;;) {
        u32 irq = IRQ_Disable();
        bool advance = music.advance;
        bool cancel = music.cancel;
        if (advance && !cancel) {
            music.advance = false;
            music.draining = false;
            music.finished = false;
            music.state = MUSIC_READING;
        }
        IRQ_Restore(irq);
        if (cancel || advance)
            return !cancel;
        usleep(2000);
    }
}

static MusicState read_cd_playlist(void)
{
    char path[sizeof music.path];
    int len = snprintf(path, sizeof path, "%s/CD Tracks.txt", music.root);
    if (len < 0 || (size_t)len >= sizeof path)
        return MUSIC_ERROR;
    FILE *file = fopen(path, "rb");
    if (file == NULL)
        return errno == ENOENT ? MUSIC_ABSENT : MUSIC_ERROR;
    AvpCdTracks tracks;
    bool found = avp_cd_tracks_read(file, music.selection, &tracks);
    bool error = ferror(file);
    fclose(file);
    if (!found)
        return error ? MUSIC_ERROR : MUSIC_ABSENT;

    unsigned index = 0;
    bool had_error = false;
    unsigned unavailable = 0;
    while (unavailable < tracks.count) {
        u32 irq = IRQ_Disable();
        bool cancel = music.cancel;
        uint32_t before = music.write;
        IRQ_Restore(irq);
        if (cancel)
            return MUSIC_CANCELLED;
        unsigned track = tracks.track[index];
        index = (index + 1) % tracks.count;
        len = snprintf(path, sizeof path, "%s/music/track%02u.wav", music.root, track);
        if (len < 0 || (size_t)len >= sizeof path)
            return MUSIC_ERROR;
        file = fopen(path, "rb");
        if (file == NULL) {
            ++unavailable;
            had_error |= errno != ENOENT;
            continue;
        }
        SYS_Report("AVP musica: faixa CD %u, %s\n", track, path);
        MusicState state = read_wave(file);
        if (state == MUSIC_CANCELLED)
            return state;
        if (music.write == before) {
            ++unavailable;
            had_error |= state == MUSIC_ERROR;
            continue;
        }
        publish_music_state(state);
        if (!wait_for_track_change())
            return MUSIC_CANCELLED;
        unavailable = 0;
        had_error = false;
    }
    return had_error ? MUSIC_ERROR : MUSIC_ABSENT;
}

static void *read_music(void *unused)
{
    (void)unused;
    FILE *file = fopen(music.path, "rb");
    if (file != NULL)
        publish_music_state(read_wave(file));
    else if (errno == ENOENT)
        publish_music_state(read_cd_playlist());
    else
        publish_music_state(MUSIC_ERROR);
    return NULL;
}

static void release_music_block(void)
{
    if (music.borrowed) {
        ++music.read;
        music.borrowed = false;
    }
}

/* Called with interrupts disabled from either the game thread or AESND. */
static void next_music_block(AESNDPB *command)
{
    release_music_block();
    if (music.read != music.write) {
        unsigned slot = music.read % MUSIC_BLOCKS;
        AESND_SetVoiceBuffer(command, music.pcm[slot], music.sizes[slot]);
        music.borrowed = true;
    } else if (music.draining) {
        AESND_SetVoiceStop(command, true);
        music.finished = true;
    } else {
        AESND_SetVoiceBuffer(command, silence, sizeof silence);
        if (music.state == MUSIC_READING)
            ++music.underruns;
        else
            music.draining = true;
    }
}

static void request_music_block(AESNDPB *command, u32 state, void *unused)
{
    (void)unused;
    if (state == VOICE_STATE_STREAM && !music.finished)
        next_music_block(command);
}

void avp_music_open(const char *root, AvpLevelSelection selection)
{
    const char *name = avp_campaigns[selection.campaign].levels[selection.level].rif_name;
    int len = snprintf(music.path, sizeof music.path, "%s/music/%s.wav", root, name);
    if (len < 0 || (size_t)len >= sizeof music.path)
        return;

    music.pcm = avp_memory_asset_alloc(MUSIC_BLOCKS * MUSIC_BLOCK_BYTES);
    if (music.pcm == NULL)
        return;
    music.root = root;
    music.selection = selection;
    if (LWP_CreateThread(&music.worker, read_music, NULL, NULL, MUSIC_STACK_BYTES, MUSIC_PRIORITY) < 0) {
        avp_memory_asset_free(music.pcm);
        music.pcm = NULL;
        SYS_Report("AVP musica: falha ao iniciar leitura\n");
    }
}

void avp_music_update(void)
{
    if (music.pcm == NULL)
        return;
    u32 irq = IRQ_Disable();
    if (music.finished && music.voice != NULL) {
        AESND_FreeVoice(music.voice);
        music.voice = NULL;
    }
    if (music.finished)
        music.advance = true;
    bool ready = !music.finished && music.voice == NULL &&
                 (music.write - music.read >= MUSIC_PREFILL ||
                  (music.state != MUSIC_READING && music.write != music.read));
    IRQ_Restore(irq);
    if (!ready)
        return;

    avp_audio_start();
    irq = IRQ_Disable();
    music.voice = AESND_AllocateVoiceWithArg(request_music_block, NULL);
    if (music.voice != NULL) {
        music.played = true;
        AESND_SetVoiceFormat(music.voice, music.channels == 1 ? VOICE_MONO16 : VOICE_STEREO16);
        AESND_SetVoiceFrequency(music.voice, music.rate);
        AESND_SetVoiceVolume(music.voice, 96, 96);
        AESND_SetVoiceStream(music.voice, true);
        next_music_block(music.voice);
        AESND_SetVoiceStop(music.voice, false);
    }
    IRQ_Restore(irq);
}

void avp_music_dsp_reset(void)
{
    release_music_block();
    music.voice = NULL;
    if (music.draining)
        music.finished = true;
}

void avp_music_close(void)
{
    if (music.pcm == NULL)
        return;
    u32 irq = IRQ_Disable();
    music.cancel = true;
    IRQ_Restore(irq);
    if (music.played)
        avp_audio_end();
    LWP_JoinThread(music.worker, NULL);
    if (music.state != MUSIC_ABSENT)
        SYS_Report("AVP musica: %s, blocos lidos %u, esvaziamentos %u, erro %u, cancelada %u\n",
                   music.path, music.write, music.underruns,
                   music.state == MUSIC_ERROR, music.state == MUSIC_CANCELLED);
    avp_memory_asset_free(music.pcm);
    memset(&music, 0, sizeof music);
}
