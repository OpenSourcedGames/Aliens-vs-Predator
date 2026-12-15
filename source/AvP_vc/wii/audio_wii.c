#include "audio_wii.h"

#include <asndlib.h>
#include <malloc.h>
#include <math.h>
#include <string.h>

#include "media_decode.h"

enum {
    DMA_ALIGNMENT = 32,
    MAX_SAMPLE_BYTES = 512 * 1024,
    MAX_TOTAL_SAMPLE_BYTES = 2 * 1024 * 1024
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
static AvpAudioSample *voices[MAX_SND_VOICES];

void avp_audio_start(void)
{
    if (started)
        return;
    ASND_Init();
    ASND_Pause(0);
    started = true;
}

void avp_audio_end(void)
{
    if (!started)
        return;
    ASND_End();
    memset(voices, 0, sizeof voices);
    started = false;
}

void avp_audio_pause(bool paused)
{
    if (started)
        ASND_Pause(paused);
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
    if (wave.rate > MAX_PITCH)
        return AVP_AUDIO_UNSUPPORTED;

    uint32_t frame_bytes = wave.channels * sizeof(int16_t);
    if (wave.frames > MAX_SAMPLE_BYTES / frame_bytes)
        return AVP_AUDIO_MEMORY;
    uint32_t bytes = wave.frames * frame_bytes;
    uint32_t padded = (bytes + DMA_ALIGNMENT - 1) & ~(DMA_ALIGNMENT - 1);
    if (padded > MAX_TOTAL_SAMPLE_BYTES - sample_bytes)
        return AVP_AUDIO_MEMORY;

    AvpAudioSample *loaded = malloc(sizeof *loaded);
    if (loaded == NULL)
        return AVP_AUDIO_MEMORY;
    int16_t *pcm = memalign(DMA_ALIGNMENT, padded);
    if (pcm == NULL) {
        free(loaded);
        return AVP_AUDIO_MEMORY;
    }

    uint32_t frames_read;
    if (avp_wave_read(reader, &wave, pcm, wave.frames, &frames_read) != MEDIA_OK ||
        frames_read != wave.frames) {
        free(pcm);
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
    s32 voice = ASND_GetFirstUnusedVoice();
    if (voice < 0)
        return -1;
    float frequency = sample->rate * exp2f(pitch / 1536.0f);
    s32 rate = (s32)lroundf(fminf(MAX_PITCH, fmaxf(MIN_PITCH, frequency)));
    s32 format = sample->channels == 1 ? VOICE_MONO_16BIT_BE : VOICE_STEREO_16BIT_BE;
    s32 result = loop ? ASND_SetInfiniteVoice(voice, format, rate, 0, sample->pcm, sample->bytes, left, right)
                      : ASND_SetVoice(voice, format, rate, 0, sample->pcm, sample->bytes, left, right, NULL);
    if (result != SND_OK)
        return -1;
    voices[voice] = sample;
    return voice;
}

void avp_audio_voice_volume(int voice, uint8_t left, uint8_t right)
{
    if (started && voice >= 0 && voice < MAX_SND_VOICES)
        ASND_ChangeVolumeVoice(voice, left, right);
}

void avp_audio_stop_voice(int voice)
{
    if (started && voice >= 0 && voice < MAX_SND_VOICES)
        ASND_StopVoice(voice);
}

bool avp_audio_release(AvpAudioSample **sample)
{
    if (*sample == NULL)
        return true;
    for (s32 voice = 0; voice < MAX_SND_VOICES; ++voice) {
        if (voices[voice] == *sample && ASND_StatusVoice(voice) != SND_UNUSED)
            return false;
    }
    for (s32 voice = 0; voice < MAX_SND_VOICES; ++voice) {
        if (voices[voice] == *sample)
            voices[voice] = NULL;
    }
    sample_bytes -= (*sample)->padded_bytes;
    free((*sample)->pcm);
    free(*sample);
    *sample = NULL;
    return true;
}
