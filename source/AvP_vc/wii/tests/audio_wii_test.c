#include <fat.h>
#include <gccore.h>
#include <ogc/lwp_watchdog.h>

#include "../asset_source.h"
#include "../audio_wii.h"
#include "../sound_bank.h"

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

int avp_run_audio_tests(void)
{
    static const char root[] = "sd:/apps/avp-audio-test/data";
    if (!fatInitDefault())
        return 0;
    FILE *marker = fopen("sd:/apps/avp-audio-test/data/audio.enabled", "rb");
    if (marker == NULL)
        return 0;
    fclose(marker);

    AvpAudioSample *mono = NULL;
    AvpAudioSample *stereo = NULL;
    AvpAudioSample *effect = NULL;
    if (load_sample(root, "sound/mono.wav", &mono) != AVP_AUDIO_OK ||
        load_sample(root, "sound/stereo.wav", &stereo) != AVP_AUDIO_OK ||
        !check_sound_bank(root, &effect)) {
        avp_audio_release(&mono);
        avp_audio_release(&stereo);
        return 1;
    }

    avp_audio_start();
    bool ok = avp_audio_play(stereo, 180, 180) && avp_audio_play(mono, 150, 0) &&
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

    avp_audio_end();
    avp_audio_release(&mono);
    avp_audio_release(&stereo);
    avp_audio_release(&effect);
    SYS_Report("AVP audio: %s tres vozes e liberacao ao termino\n", ok ? "OK" : "FALHOU");
    return ok ? 0 : 1;
}
