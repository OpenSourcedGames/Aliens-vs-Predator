#include "frame_profile.h"

#include <gccore.h>
#include <inttypes.h>
#include <ogc/lwp_watchdog.h>
#include <stdio.h>
#include <stdlib.h>

enum { MAX_SAMPLES = 4096 };

struct AvpFrameProfile {
    uint32_t budget_us;
    uint32_t frames;
    uint32_t draws;
    uint32_t work_samples;
    uint32_t diagnostics;
    uint32_t simulation[MAX_SAMPLES];
    uint32_t submission[MAX_SAMPLES];
    uint32_t gx_wait[MAX_SAMPLES];
    uint32_t work[MAX_SAMPLES];
};

AvpFrameProfile *avp_frame_profile_open(const char *root, uint32_t budget_us)
{
    char path[256];
    int length = snprintf(path, sizeof path, "%s/wii-profile", root);
    if (length < 0 || (size_t)length >= sizeof path)
        return NULL;
    FILE *marker = fopen(path, "rb");
    if (marker == NULL)
        return NULL;
    fclose(marker);

    AvpFrameProfile *profile = malloc(sizeof *profile);
    if (profile == NULL) {
        SYS_Report("AVP perfil: memoria insuficiente\n");
        return NULL;
    }
    profile->budget_us = budget_us;
    profile->frames = 0;
    profile->draws = 0;
    profile->work_samples = 0;
    profile->diagnostics = 0;
    SYS_Report("AVP perfil: orcamento %" PRIu32 " us, limite %u quadros\n", budget_us, MAX_SAMPLES);
    return profile;
}

bool avp_frame_profile_recording(const AvpFrameProfile *profile)
{
    return profile != NULL && profile->frames < MAX_SAMPLES;
}

static uint32_t duration_us(uint64_t ticks)
{
    uint64_t micros = ticks_to_microsecs(ticks);
    return micros > UINT32_MAX ? UINT32_MAX : (uint32_t)micros;
}

void avp_frame_profile_record(AvpFrameProfile *profile, const AvpFrameTiming *timing)
{
    profile->simulation[profile->frames++] = duration_us(timing->simulation);
    if (timing->diagnostic) {
        ++profile->diagnostics;
        return;
    }
    profile->work[profile->work_samples++] = duration_us(timing->work);
    if (timing->drew) {
        profile->submission[profile->draws] = duration_us(timing->submission);
        profile->gx_wait[profile->draws++] = duration_us(timing->gx_wait);
    }
}

static int compare_samples(const void *left, const void *right)
{
    uint32_t first = *(const uint32_t *)left, second = *(const uint32_t *)right;
    return (first > second) - (first < second);
}

static void report_samples(const char *name, uint32_t *samples, uint32_t count, uint32_t budget_us)
{
    if (count == 0)
        return;
    qsort(samples, count, sizeof samples[0], compare_samples);
    uint32_t median = (uint32_t)(((uint64_t)samples[(count - 1) / 2] + samples[count / 2]) / 2);
    uint32_t p95 = samples[(95 * count + 99) / 100 - 1];
    uint32_t within = count;
    while (within > 0 && samples[within - 1] > budget_us)
        --within;
    SYS_Report("AVP perfil: %s n=%" PRIu32 " p50=%" PRIu32 " p95=%" PRIu32
               " max=%" PRIu32 " acima=%" PRIu32 " us\n",
               name, count, median, p95, samples[count - 1], count - within);
}

void avp_frame_profile_close(AvpFrameProfile *profile)
{
    if (profile == NULL)
        return;
    SYS_Report("AVP perfil: %" PRIu32 " quadros, %" PRIu32 " desenhos, %" PRIu32
               " com leitura EFB, limite %d\n",
               profile->frames, profile->draws, profile->diagnostics, profile->frames == MAX_SAMPLES);
    report_samples("simulacao", profile->simulation, profile->frames, profile->budget_us);
    report_samples("submissao", profile->submission, profile->draws, profile->budget_us);
    report_samples("espera_gx", profile->gx_wait, profile->draws, profile->budget_us);
    report_samples("trabalho", profile->work, profile->work_samples, profile->budget_us);
    free(profile);
}
