/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cstring>
#include "protocols/M17/Golay.hpp"
#include "protocols/M17/LinkSetupFrame.hpp"
#include "core/utils.h"
#include "core/crc.h"

using namespace M17;

LinkSetupFrame::LinkSetupFrame()
{
    clear();
}

LinkSetupFrame::~LinkSetupFrame()
{

}

void LinkSetupFrame::clear()
{
    memset(&data, 0x00, sizeof(data));
    data.dst.fill(0xFF);
}

void LinkSetupFrame::setSource(const Callsign& callsign)
{
    data.src = callsign;
}

Callsign LinkSetupFrame::getSource()
{
    return Callsign(data.src);
}

void LinkSetupFrame::setDestination(const Callsign& callsign)
{
    data.dst = callsign;
}

Callsign LinkSetupFrame::getDestination()
{
    return Callsign(data.dst);
}

streamType_t LinkSetupFrame::getType()
{
    // NOTE: M17 fields are big-endian, we need to swap bytes
    streamType_t type = data.type;
    type.value = __builtin_bswap16(type.value);
    return type;
}

bool LinkSetupFrame::isVoiceStream() const
{
    streamType_t type = data.type;
    type.value = __builtin_bswap16(type.value);

    return (type.fields.dataType == DATATYPE_VOICE)
        && (type.fields.encType == ENCRYPTION_NONE);
}

bool LinkSetupFrame::isEncrypted() const
{
    streamType_t type = data.type;
    type.value = __builtin_bswap16(type.value);

    return type.fields.encType != ENCRYPTION_NONE;
}

void LinkSetupFrame::setType(streamType_t type)
{
    // NOTE: M17 fields are big-endian, we need to swap bytes
    type.value = __builtin_bswap16(type.value);
    data.type  = type;
}

meta_t& LinkSetupFrame::metadata()
{
    return data.meta;
}

void LinkSetupFrame::updateCrc()
{
    // Compute CRC over the first 28 bytes, then store it in big endian format.
    uint16_t crc = crc_m17(&data, 28);
    data.crc     = __builtin_bswap16(crc);
}

bool LinkSetupFrame::valid() const
{
    uint16_t crc = crc_m17(&data, 28);
    if(data.crc == __builtin_bswap16(crc)) return true;

    return false;
}

const uint8_t * LinkSetupFrame::getData()
{
    return reinterpret_cast < const uint8_t * >(&data);
}

void LinkSetupFrame::generateLichSegment(lich_t &segment,
                                            const uint8_t segmentNum)
{
    /*
     * The M17 protocol specification prescribes that the content of the
     * link setup frame is continuously transmitted alongside data frames
     * by partitioning it in 6 chunks of five bites each and cyclically
     * transmitting these chunks.
     * With a bit of pointer math, we extract the data for each of the
     * chunks by casting the a pointer lsf_t data structure to uint8_t
     * and adjusting it to make it point to the start of each block of
     * five bytes, as specified by the segmentNum parameter.
     */

    // Set up pointer to the beginning of the specified 5-byte chunk
    uint8_t num    = segmentNum % 6;
    uint8_t *chunk = reinterpret_cast< uint8_t* >(&data) + (num * 5);

    // Partition chunk data in 12-bit blocks for Golay(24,12) encoding.
    std::array< uint16_t, 4 > blocks;
    blocks[0] = chunk[0] << 4 | ((chunk[1] >> 4) & 0x0F);
    blocks[1] = ((chunk[1] & 0x0F) << 8) | chunk[2];
    blocks[2] = chunk[3] << 4 | ((chunk[4] >> 4) & 0x0F);
    blocks[3] = ((chunk[4] & 0x0F) << 8) | (num << 5);

    // Encode each block and assemble the final data block.
    // NOTE: shift and bitswap required to genereate big-endian data.
    for(size_t i = 0; i < blocks.size(); i++)
    {
        uint32_t encoded = golay24_encode(blocks[i]);
        encoded          = __builtin_bswap32(encoded << 8);
        memcpy(&segment[3*i], &encoded, 3);
    }
}

void LinkSetupFrame::setGnssData(const gps_t *position,
                                    const GNSSStationType stationType)
{
    if(position->fix_type < FIX_TYPE_2D)
        return;

    setGnssCoords(position->latitude, position->longitude);

    data.meta.gnss_data.data_src = GNSS_SOURCE_OPENRTX;
    data.meta.gnss_data.station_type = stationType;

    data.meta.gnss_data.coords_valid = 1;
    data.meta.gnss_data.alt_valid = 1;
    data.meta.gnss_data.velocity_valid = 1;
    data.meta.gnss_data.radius_valid = 0;

    data.meta.gnss_data.radius = position->hdop;

    data.meta.gnss_data.bearing_1 = (position->tmg_true >> 8) & 0x01; // MSB (1 bit)
    data.meta.gnss_data.bearing_2 = position->tmg_true & 0xFF; // Lower 8 bits

    uint16_t speed = (uint16_t)position->speed * 2;
    data.meta.gnss_data.speed_1 = speed >> 4; // MBS
    data.meta.gnss_data.speed_2 = speed & 0x0F; // Lower 4 bits

    // Structure numeric fields that need offset and steps
    uint16_t alt = (uint16_t)1000 + position->altitude * 2;
    data.meta.gnss_data.altitude = __builtin_bswap16(alt);
}

void LinkSetupFrame::setGnssPosition(const int32_t lat, const int32_t lon,
                                     const GNSSStationType stationType)
{
    setGnssCoords(lat, lon);

    data.meta.gnss_data.data_src     = GNSS_SOURCE_OPENRTX;
    data.meta.gnss_data.station_type = stationType;
    data.meta.gnss_data.coords_valid = 1;
    data.meta.gnss_data.radius_valid = 1;
    data.meta.gnss_data.radius       = GNSS_RADIUS_MAX;
}

bool LinkSetupFrame::getGnssPosition(int32_t &lat, int32_t &lon) const
{
    // NOTE: M17 fields are big-endian, we need to swap bytes
    streamType_t type = data.type;
    type.value = __builtin_bswap16(type.value);

    if ((type.fields.encType != ENCRYPTION_NONE)
        || (type.fields.encSubType != META_GNSS)
        || (data.meta.gnss_data.coords_valid == 0))
        return false;

    // 24 bit, big endian, two's complement values
    const uint8_t *latBytes = (const uint8_t *)data.meta.gnss_data.latitude_bytes;
    const uint8_t *lonBytes = (const uint8_t *)data.meta.gnss_data.longitude_bytes;
    int32_t rawLat = (latBytes[0] << 16) | (latBytes[1] << 8) | latBytes[2];
    int32_t rawLon = (lonBytes[0] << 16) | (lonBytes[1] << 8) | lonBytes[2];
    if (rawLat & 0x800000)
        rawLat -= 0x1000000;
    if (rawLon & 0x800000)
        rawLon -= 0x1000000;

    lat = fixedPointToCoord(rawLat, 90);
    lon = fixedPointToCoord(rawLon, 180);
    return true;
}

void LinkSetupFrame::setGnssCoords(const int32_t lat, const int32_t lon)
{
    streamType_t streamType = getType();
    streamType.fields.encType = ENCRYPTION_NONE;
    streamType.fields.encSubType = META_GNSS;
    setType(streamType);

    memset(&data.meta.gnss_data, 0, sizeof(data.meta.gnss_data));

    // Encode the coordinates in Q1.24 format, swap the byte order to big
    // endian as required by M17 specification
    int32_t lat_encoded = coordToFixedPoint(lat, 90);
    int32_t lon_encoded = coordToFixedPoint(lon, 180);
    for(uint8_t i = 0; i < 3; i++) {
        data.meta.gnss_data.latitude_bytes[i] = *((uint8_t*)&lat_encoded + 2 - i);
        data.meta.gnss_data.longitude_bytes[i] = *((uint8_t*)&lon_encoded + 2 - i);
    }
}
