#ifndef AVP_WII_ENGINE_PLATFORM_H
#define AVP_WII_ENGINE_PLATFORM_H

#include <stdint.h>

typedef struct LONGLONGCH {
    uint32_t lo32;
    int32_t hi32;
} LONGLONGCH;

extern int sine[];
extern int cosine[];

#define GetSin(a) (sine[(a)])
#define GetCos(a) (cosine[(a)])

uint32_t GetTickCount(void);

#endif
