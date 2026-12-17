#include "rif_strategy.h"

#include <string.h>

#include "../../3dc/win95/md5.h"
#include "asset_bytes.h"

RifObjectId avp_rif_object_id(const char *environment, const char *object)
{
    size_t prefix = strlen(environment);
    size_t suffix = strlen(object);
    if (prefix == 0 || suffix == 0 || prefix >= RIF_OBJECT_NAME_BYTES || suffix >= RIF_OBJECT_NAME_BYTES)
        return (RifObjectId){ 0, 0 };

    _Alignas(md5_uint32) char name[2 * RIF_OBJECT_NAME_BYTES];
    _Alignas(md5_uint32) unsigned char digest[16];
    memcpy(name, environment, prefix);
    memcpy(name + prefix, object, suffix);
    md5_buffer(name, prefix + suffix, digest);
    digest[7] = 0;
    return (RifObjectId){ avp_read_le32(digest), avp_read_le32(digest + 4) };
}

static RifObjectId read_id(const unsigned char *bytes)
{
    return (RifObjectId){ avp_read_le32(bytes), avp_read_le32(bytes + 4) };
}

bool avp_rif_strategy_decode(RifStrategy *strategy, const unsigned char *bytes,
                             size_t captured, uint32_t payload)
{
    if (captured < RIF_STRATEGY_HEADER_BYTES || captured > payload)
        return false;

    RifStrategy decoded = {
        .index = avp_read_le32(bytes), .type = avp_read_le32(bytes + 8),
        .subtype = avp_read_le32(bytes + 12), .extra = avp_read_le32(bytes + 16)
    };
    const unsigned char *fields = bytes + RIF_STRATEGY_HEADER_BYTES;
    size_t field_bytes = captured - RIF_STRATEGY_HEADER_BYTES;
    switch (decoded.type) {
        case RIF_STRATEGY_DOOR:
            if (field_bytes < 8)
                return false;
            decoded.data.door.flags = avp_read_le32(fields);
            decoded.data.door.open_tenths = fields[4];
            decoded.data.door.close_tenths = fields[5];
            break;
        case RIF_STRATEGY_SWITCH_DOOR:
            if (field_bytes < 16)
                return false;
            decoded.data.switch_door.linked = read_id(fields);
            decoded.data.switch_door.spare[0] = avp_read_le32(fields + 8);
            decoded.data.switch_door.spare[1] = avp_read_le32(fields + 12);
            break;
        case RIF_STRATEGY_SIMPLE_OBJECT: {
            if (field_bytes < 32)
                return false;
            decoded.data.simple.kind = avp_read_le_i32(fields);
            uint32_t integrity = avp_read_le32(fields + 12);
            decoded.data.simple.integrity = (uint8_t)integrity;
            if ((integrity & UINT32_C(0x80000000)) != 0) {
                decoded.data.simple.flags = avp_read_le32(fields + 16);
                decoded.data.simple.target = read_id(fields + 24);
            }
            break;
        }
        case RIF_STRATEGY_BINARY_SWITCH:
        case RIF_STRATEGY_LINK_SWITCH:
            if (field_bytes < 28)
                return false;
            decoded.data.binary.flags = avp_read_le32(fields);
            decoded.data.binary.mode = avp_read_le_i32(fields + 4);
            decoded.data.binary.reset_time = avp_read_le_i32(fields + 8);
            decoded.data.binary.security = avp_read_le_i32(fields + 12);
            decoded.data.binary.target = read_id(fields + 16);
            decoded.data.binary.request = avp_read_le32(fields + 24);
            if (decoded.type == RIF_STRATEGY_LINK_SWITCH) {
                if (field_bytes < 32)
                    return false;
                uint32_t count = avp_read_le32(fields + 28);
                if (count > (payload - RIF_STRATEGY_HEADER_BYTES - 32) / 8)
                    return false;
                decoded.data.binary.linked_count = count;
            }
            break;
        case RIF_STRATEGY_DEATH_VOLUME:
            if (field_bytes < 36)
                return false;
            for (unsigned axis = 0; axis < 3; ++axis) {
                decoded.data.death_volume.minimum[axis] = avp_read_le_i32(fields + 4 * axis);
                decoded.data.death_volume.maximum[axis] = avp_read_le_i32(fields + 12 + 4 * axis);
                if (decoded.data.death_volume.minimum[axis] > decoded.data.death_volume.maximum[axis])
                    return false;
            }
            decoded.data.death_volume.flags = avp_read_le32(fields + 24);
            decoded.data.death_volume.damage_per_second = avp_read_le_i32(fields + 28);
            if (decoded.data.death_volume.damage_per_second < 0)
                return false;
            break;
        default:
            break;
    }
    *strategy = decoded;
    return true;
}
