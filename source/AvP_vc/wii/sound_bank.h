#ifndef AVP_WII_SOUND_BANK_H
#define AVP_WII_SOUND_BANK_H

#include "asset_source.h"

typedef struct {
    FastFileEntry region;
    int8_t pitch;
} AvpSoundBankEntry;

typedef struct {
    AssetSource source;
    AvpSoundBankEntry entries[256];
} AvpSoundBank;

/* Initialize an unopened bank. Close it after all borrowers finish reading. */
FastFileResult avp_sound_bank_open(const char *root, AvpSoundBank *bank);
void avp_sound_bank_close(AvpSoundBank *bank);
/* Only one sample reader may borrow the bank's stream at a time. */
FastFileResult avp_sound_bank_sample(AvpSoundBank *bank, uint8_t id, AssetReader *reader,
                                     int8_t *pitch);

#endif
