#ifndef AVP_WII_ASSET_BYTES_H
#define AVP_WII_ASSET_BYTES_H

#include <stdint.h>
#include <float.h>
#include <string.h>

static inline uint16_t avp_read_le16(const unsigned char *bytes)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    uint16_t value;
    memcpy(&value, bytes, sizeof value);
    return __builtin_bswap16(value);
#else
    return (uint16_t)(bytes[0] | ((uint16_t)bytes[1] << 8));
#endif
}

static inline uint32_t avp_read_le32(const unsigned char *bytes)
{
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    uint32_t value;
    memcpy(&value, bytes, sizeof value);
    return __builtin_bswap32(value);
#else
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
#endif
}

static inline int32_t avp_read_le_i32(const unsigned char *bytes)
{
    uint32_t value = avp_read_le32(bytes);
    return value <= INT32_MAX ? (int32_t)value : -1 - (int32_t)(UINT32_MAX - value);
}

static inline float avp_read_le_f32(const unsigned char *bytes)
{
    _Static_assert(sizeof(float) == 4 && FLT_RADIX == 2 && FLT_MANT_DIG == 24,
                   "RIF floats require IEEE binary32");
    uint32_t bits = avp_read_le32(bytes);
    float value;
    memcpy(&value, &bits, sizeof value);
    return value;
}

#endif
