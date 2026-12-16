#include "../avp_core/audio.h"

#include <aesndlib.h>
#include <ogc/irq.h>
#include <malloc.h>
#include <math.h>
#include <string.h>

#include "../avp_core/media_decode.h"
#include "memory_wii.h"
#include "music_wii.h"

enum {
    DMA_ALIGNMENT = 32,
    MAX_SAMPLE_BYTES = 512 * 1024,
    MAX_TOTAL_SAMPLE_BYTES = 2 * 1024 * 1024,
    MAX_SAMPLE_RATE = 144000,
    /* AESND can mark a one-shot stopped before its last prefetched block plays. */
    ONE_SHOT_TAIL_BYTES = 2 * DSP_STREAMBUFFER_SIZE
};

struct AvpAudioSample {
    int16_t *pcm;
    uint32_t bytes;
    uint32_t padded_bytes;
    uint32_t rate;
    uint16_t channels;
};

static bool started;
static uint32_t sample_bytes;
typedef struct {
    AESNDPB *handle;
    AvpAudioSample *sample;
    bool finished;
    bool stopping;
    uint8_t left;
    uint8_t right;
} AvpAudioVoice;

static AvpAudioVoice voices[MAX_VOICES];
static const int16_t empty_sample;

static void voice_callback(AESNDPB *command, u32 state, void *arg)
{
    AvpAudioVoice *voice = arg;
    if (state == VOICE_STATE_RUNNING) {
        /* AESND mixes from a copy of the voice. Apply changes to that copy so
           a DSP completion cannot overwrite a change from the main thread. */
        AESND_SetVoiceVolume(command, voice->left, voice->right);
        if (voice->stopping) {
            AESND_SetVoiceVolume(command, 0, 0);
            AESND_SetVoiceStream(command, true);
            AESND_SetVoiceBuffer(command, &empty_sample, 0);
        }
    } else if (state == VOICE_STATE_STREAM && voice->stopping) {
        AESND_SetVoiceStop(command, true);
    } else if (state == VOICE_STATE_STOPPED) {
        voice->finished = true;
    }
}

void avp_audio_start(void)
{
    if (started)
        return;
    AESND_Init();
    AESND_Pause(false);
    started = true;
}

void avp_audio_end(void)
{
    if (!started)
        return;
    AESND_Reset();
    avp_music_dsp_reset();
    memset(voices, 0, sizeof voices);
    started = false;
}

void avp_audio_pause(bool paused)
{
    if (started)
        AESND_Pause(paused);
}

AvpAudioResult avp_audio_load(AssetReader *reader, AvpAudioSample **sample)
{
    AvpWave wave;
    MediaResult result = avp_wave_open(reader, &wave);
    switch (result) {
        case MEDIA_OK: break;
        case MEDIA_IO: return AVP_AUDIO_IO;
        case MEDIA_INVALID: return AVP_AUDIO_BAD_WAVE;
        case MEDIA_UNSUPPORTED: return AVP_AUDIO_UNSUPPORTED;
    }
    if (wave.frames == 0)
        return AVP_AUDIO_BAD_WAVE;
    if (wave.rate > MAX_SAMPLE_RATE)
        return AVP_AUDIO_UNSUPPORTED;

    uint32_t frame_bytes = wave.channels * sizeof(int16_t);
    if (wave.frames > MAX_SAMPLE_BYTES / frame_bytes)
        return AVP_AUDIO_MEMORY;
    uint32_t bytes = wave.frames * frame_bytes;
    uint32_t padded = (bytes + ONE_SHOT_TAIL_BYTES + DMA_ALIGNMENT - 1) & ~(DMA_ALIGNMENT - 1);
    if (padded > MAX_TOTAL_SAMPLE_BYTES - sample_bytes)
        return AVP_AUDIO_MEMORY;

    AvpAudioSample *loaded = malloc(sizeof *loaded);
    if (loaded == NULL)
        return AVP_AUDIO_MEMORY;
    int16_t *pcm = avp_memory_asset_alloc(padded);
    if (pcm == NULL) {
        free(loaded);
        return AVP_AUDIO_MEMORY;
    }

    uint32_t frames_read;
    if (avp_wave_read(reader, &wave, pcm, wave.frames, &frames_read) != MEDIA_OK ||
        frames_read != wave.frames) {
        avp_memory_asset_free(pcm);
        free(loaded);
        return AVP_AUDIO_IO;
    }
    memset((unsigned char *)pcm + bytes, 0, padded - bytes);
    *loaded = (AvpAudioSample){
        .pcm = pcm,
        .bytes = bytes,
        .padded_bytes = padded,
        .rate = wave.rate,
        .channels = wave.channels
    };
    sample_bytes += padded;
    *sample = loaded;
    return AVP_AUDIO_OK;
}

bool avp_audio_play(AvpAudioSample *sample, uint8_t left, uint8_t right)
{
    return avp_audio_play_voice(sample, left, right, 0, false) >= 0;
}

int avp_audio_play_voice(AvpAudioSample *sample, uint8_t left, uint8_t right, int pitch, bool loop)
{
    if (!started || sample == NULL)
        return -1;
    float frequency = sample->rate * exp2f(pitch / 1536.0f);
    float rate = fminf(MAX_SAMPLE_RATE, fmaxf(1.0f, frequency));
    u32 format = sample->channels == 1 ? VOICE_MONO16 : VOICE_STEREO16;
    u32 irq = IRQ_Disable();
    for (int i = 0; i < MAX_VOICES; ++i) {
        AvpAudioVoice *voice = &voices[i];
        if (voice->sample != NULL && !voice->finished)
            continue;
        AESND_FreeVoice(voice->handle);
        *voice = (AvpAudioVoice){ .sample = sample, .left = left, .right = right };
        voice->handle = AESND_AllocateVoiceWithArg(voice_callback, voice);
        if (voice->handle != NULL) {
            uint32_t bytes = sample->bytes + (loop ? 0 : ONE_SHOT_TAIL_BYTES);
            AESND_PlayVoice(voice->handle, format, sample->pcm, bytes, rate, 0, loop);
            IRQ_Restore(irq);
            return i;
        }
        voice->sample = NULL;
        break;
    }
    IRQ_Restore(irq);
    return -1;
}

void avp_audio_voice_volume(int voice, uint8_t left, uint8_t right)
{
    if (started && voice >= 0 && voice < MAX_VOICES) {
        u32 irq = IRQ_Disable();
        voices[voice].left = left;
        voices[voice].right = right;
        IRQ_Restore(irq);
    }
}

void avp_audio_stop_voice(int voice)
{
    if (started && voice >= 0 && voice < MAX_VOICES) {
        u32 irq = IRQ_Disable();
        voices[voice].stopping = true;
        IRQ_Restore(irq);
    }
}

bool avp_audio_release(AvpAudioSample **sample)
{
    if (*sample == NULL)
        return true;
    u32 irq = IRQ_Disable();
    for (int voice = 0; voice < MAX_VOICES; ++voice) {
        if (voices[voice].sample == *sample && !voices[voice].finished) {
            IRQ_Restore(irq);
            return false;
        }
    }
    for (int voice = 0; voice < MAX_VOICES; ++voice) {
        if (voices[voice].sample == *sample) {
            AESND_FreeVoice(voices[voice].handle);
            voices[voice] = (AvpAudioVoice){0};
        }
    }
    IRQ_Restore(irq);
    sample_bytes -= (*sample)->padded_bytes;
    avp_memory_asset_free((*sample)->pcm);
    free(*sample);
    *sample = NULL;
    return true;
}
