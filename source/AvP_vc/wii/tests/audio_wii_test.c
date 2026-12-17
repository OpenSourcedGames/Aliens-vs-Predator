#include <fat.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "../avp_core/asset_source.h"
#include "../avp_core/audio.h"
#include "../avp_core/cd_tracks.h"
#include "../backend_wii/memory_wii.h"
#include "../avp_core/sound_bank.h"

static AvpAudioResult load_sample(const char *root, const char *name, AvpAudioSample **sample)
{
    AssetSource source;
    if (avp_open_asset(root, name, &source) != FASTFILE_FOUND)
        return AVP_AUDIO_IO;
    AvpAudioResult result = avp_audio_load(&source.reader, sample);
    SYS_Report("AVP audio: %s %s resultado %d\n", name, source.archived ? "FastFile" : "solto", result);
    avp_close_asset(&source);
    return result;
}

static bool check_sound_bank(const char *root, AvpAudioSample **effect)
{
    AvpSoundBank bank;
    char bad_root[128];
    static const char *const corrupt[] = { "oversized", "duplicate", "truncated" };
    for (size_t i = 0; i < sizeof corrupt / sizeof corrupt[0]; ++i) {
        snprintf(bad_root, sizeof bad_root, "%s/%s", root, corrupt[i]);
        FastFileResult result = avp_sound_bank_open(bad_root, &bank);
        avp_sound_bank_close(&bank);
        if (result != FASTFILE_INVALID) {
            SYS_Report("AVP audio: FALHOU common.ffl %s resultado %d\n", corrupt[i], result);
            return false;
        }
    }

    if (avp_sound_bank_open(root, &bank) != FASTFILE_FOUND) {
        SYS_Report("AVP audio: FALHOU abrir common.ffl\n");
        return false;
    }
    AssetReader reader;
    int8_t pitch;
    bool ok = avp_sound_bank_sample(&bank, 7, &reader, &pitch) == FASTFILE_MISSING &&
              avp_sound_bank_sample(&bank, 255, &reader, &pitch) == FASTFILE_FOUND &&
              pitch == -2 && avp_asset_seek(&reader, reader.size) == ASSET_READ_OK &&
              avp_asset_read(&reader, &pitch, 1) == ASSET_READ_BOUNDS &&
              avp_sound_bank_sample(&bank, 6, &reader, &pitch) == FASTFILE_FOUND &&
              pitch == 0 && avp_audio_load(&reader, effect) == AVP_AUDIO_OK;
    avp_sound_bank_close(&bank);
    SYS_Report("AVP audio: %s indice, limites e carga de common.ffl\n", ok ? "OK" : "FALHOU");
    return ok;
}

static void wait_audio(unsigned milliseconds)
{
    uint64_t start = gettime();
    while (diff_msec(start, gettime()) < milliseconds)
        VIDEO_WaitVSync();
}

static bool check_voice_controls(const char *root)
{
    AvpAudioSample *sample = NULL;
    if (load_sample(root, "sound/mono.wav", &sample) != AVP_AUDIO_OK)
        return false;
    wait_audio(100);
    int voice = avp_audio_play_voice(sample, 180, 0, 1536, true);
    bool ok = voice >= 0;
    wait_audio(180);
    avp_audio_voice_volume(voice, 0, 180);
    wait_audio(180);
    avp_audio_pause(true);
    wait_audio(150);
    ok = !avp_audio_release(&sample) && ok;
    avp_audio_pause(false);
    wait_audio(180);
    avp_audio_stop_voice(voice);
    wait_audio(150);
    bool released = avp_audio_release(&sample);
    ok = released && ok;
    avp_audio_end();
    avp_audio_release(&sample);

    if (load_sample(root, "sound/mono.wav", &sample) != AVP_AUDIO_OK)
        return false;
    avp_audio_start();
    ok = avp_audio_play(sample, 180, 0) && ok;
    wait_audio(100);
    ok = !avp_audio_release(&sample) && ok;
    avp_audio_end();
    ok = avp_audio_release(&sample) && ok;
    SYS_Report("AVP audio: %s loop, pitch, volume, pausa, parada e reinicio\n", ok ? "OK" : "FALHOU");
    return ok;
}

static bool check_cd_tracks(void)
{
    static const unsigned basic_tracks[AVP_CAMPAIGN_COUNT][6] = {
        {2, 1, 4, 3, 5, 5},
        {7, 6, 8, 10, 9, 9},
        {12, 14, 11, 13, 15}
    };
    FILE *file = fopen("sd:/apps/avp-audio-test/data/CD Tracks.txt", "rb");
    if (file == NULL)
        return false;
    bool ok = true;
    for (unsigned campaign = 0; campaign < AVP_CAMPAIGN_COUNT; ++campaign) {
        const AvpCampaign *data = &avp_campaigns[campaign];
        for (unsigned level = 0; level < data->count; ++level) {
            rewind(file);
            AvpCdTracks tracks;
            AvpLevelSelection selection = {campaign, level};
            if (!avp_cd_tracks_read(file, selection, &tracks)) {
                ok = false;
                continue;
            }
            if (level < data->basic_count) {
                ok &= tracks.count == 1 && tracks.track[0] == basic_tracks[campaign][level];
            } else {
                ok &= tracks.count == 5;
                for (unsigned i = 0; i < tracks.count; ++i)
                    ok &= tracks.track[i] == 1 + campaign * 5 + i;
            }
        }
    }
    fclose(file);
    SYS_Report("AVP audio: %s CD Tracks.txt, 32 fases e faixas alternativas por especie\n", ok ? "OK" : "FALHOU");
    return ok;
}

int avp_run_audio_tests(void)
{
    static const char root[] = "sd:/apps/avp-audio-test/data";
    if (!fatInitDefault())
        return 0;
    FILE *marker = fopen("sd:/apps/avp-audio-test/data/audio.enabled", "rb");
    if (marker == NULL)
        return 0;
    fclose(marker);
    size_t baseline = avp_memory_asset_used();

    AvpAudioSample *mono = NULL;
    AvpAudioSample *stereo = NULL;
    AvpAudioSample *effect = NULL;
    if (load_sample(root, "sound/mono.wav", &mono) != AVP_AUDIO_OK ||
        load_sample(root, "sound/stereo.wav", &stereo) != AVP_AUDIO_OK ||
        !check_sound_bank(root, &effect)) {
        avp_audio_release(&mono);
        avp_audio_release(&stereo);
        avp_audio_release(&effect);
        return 1;
    }

    avp_audio_start();
    bool ok = avp_memory_asset_used() > baseline &&
              avp_audio_play(stereo, 180, 180) && avp_audio_play(mono, 150, 0) &&
              avp_audio_play(effect, 0, 150) && !avp_audio_release(&mono) &&
              !avp_audio_release(&stereo) && !avp_audio_release(&effect);
    uint64_t start = gettime();
    while (ok && (mono != NULL || stereo != NULL || effect != NULL) &&
           diff_msec(start, gettime()) < 1500) {
        VIDEO_WaitVSync();
        avp_audio_release(&mono);
        avp_audio_release(&stereo);
        avp_audio_release(&effect);
    }
    ok = ok && mono == NULL && stereo == NULL && effect == NULL;

    ok = ok && avp_memory_asset_used() == baseline;
    SYS_Report("AVP audio: %s tres vozes e liberacao ao termino\n", ok ? "OK" : "FALHOU");
    ok = check_voice_controls(root) && ok;
    ok = check_cd_tracks() && ok;
    avp_audio_end();
    avp_audio_release(&mono);
    avp_audio_release(&stereo);
    avp_audio_release(&effect);
    ok = ok && avp_memory_asset_used() == baseline;
    return ok ? 0 : 1;
}
