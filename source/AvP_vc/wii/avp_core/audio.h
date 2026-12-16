#ifndef AVP_CORE_AUDIO_H
#define AVP_CORE_AUDIO_H

#include "asset_reader.h"

typedef struct AvpAudioSample AvpAudioSample;

typedef enum {
    AVP_AUDIO_OK,
    AVP_AUDIO_BAD_WAVE,
    AVP_AUDIO_UNSUPPORTED,
    AVP_AUDIO_IO,
    AVP_AUDIO_MEMORY
} AvpAudioResult;

/* Call from the main thread. Each loaded sample has one owner. */
void avp_audio_start(void);
void avp_audio_end(void);
void avp_audio_pause(bool paused);
AvpAudioResult avp_audio_load(AssetReader *reader, AvpAudioSample **sample);
bool avp_audio_play(AvpAudioSample *sample, uint8_t left, uint8_t right);
/* Pitch is measured in 1/128 semitones. Returns -1 if no voice was started. */
int avp_audio_play_voice(AvpAudioSample *sample, uint8_t left, uint8_t right, int pitch, bool loop);
void avp_audio_voice_volume(int voice, uint8_t left, uint8_t right);
void avp_audio_stop_voice(int voice);
/* False while a voice uses the sample. Retry after playback or shut down audio. */
bool avp_audio_release(AvpAudioSample **sample);

#endif
