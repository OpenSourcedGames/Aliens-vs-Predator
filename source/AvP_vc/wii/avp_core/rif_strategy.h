#ifndef AVP_WII_RIF_STRATEGY_H
#define AVP_WII_RIF_STRATEGY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    RIF_OBJECT_NAME_BYTES = 64,
    RIF_STRATEGY_DOOR = 50,
    RIF_STRATEGY_BINARY_SWITCH = 52,
    RIF_STRATEGY_SWITCH_DOOR = 59,
    RIF_STRATEGY_LINK_SWITCH = 61,
    RIF_STRATEGY_SIMPLE_OBJECT = 62,
    RIF_STRATEGY_DEATH_VOLUME = 77,
    RIF_STRATEGY_HEADER_BYTES = 20,
    RIF_STRATEGY_CAPTURE_BYTES = 56,
    RIF_DEATH_VOLUME_STARTS_ON = 1,
    RIF_DEATH_VOLUME_NO_CONTACT = 2
};

typedef struct {
    uint32_t low;
    uint32_t high;
} RifObjectId;

typedef struct {
    int32_t minimum[3];
    int32_t maximum[3];
    uint32_t flags;
    int32_t damage_per_second;
} RifDeathVolume;

typedef struct {
    uint32_t type;
    uint32_t subtype;
    uint32_t extra;
    uint32_t index;
    union {
        RifDeathVolume death_volume;
        struct {
            uint32_t flags;
            uint8_t open_tenths;
            uint8_t close_tenths;
        } door;
        struct {
            RifObjectId linked;
            uint32_t spare[2];
        } switch_door;
        struct {
            int32_t kind;
            uint8_t integrity;
            uint32_t flags;
            RifObjectId target;
        } simple;
        struct {
            uint32_t flags;
            int32_t mode;
            int32_t reset_time;
            int32_t security;
            RifObjectId target;
            uint32_t request;
            uint32_t linked_count;
        } binary;
    } data;
} RifStrategy;

RifObjectId avp_rif_object_id(const char *environment, const char *object);
bool avp_rif_strategy_decode(RifStrategy *strategy, const unsigned char *bytes,
                             size_t captured, uint32_t payload);

#endif
