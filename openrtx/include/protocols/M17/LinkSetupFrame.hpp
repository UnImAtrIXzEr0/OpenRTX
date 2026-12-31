/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LINKSETUPFRAME_H
#define LINKSETUPFRAME_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <string>
#include <array>
#include "protocols/M17/Datatypes.hpp"
#include "protocols/M17/Callsign.hpp"
#include "core/gps.h"

namespace M17
{

class FrameDecoder;

/**
 * This class describes and handles an M17 Link Setup Frame.
 * By default the frame contains a broadcast destination address, unless a
 * specific address is set by calling the corresponding function.
 */
class LinkSetupFrame
{
public:

    /**
     * Constructor.
     */
    LinkSetupFrame();

    /**
     * Destructor.
     */
    ~LinkSetupFrame();

    /**
     * Clear the frame content, filling it with zeroes and resetting the
     * destination address to broadcast.
     */
    void clear();

    /**
     * Set source callsign.
     *
     * @param callsign: string containing the source callsign.
     */
    void setSource(const Callsign& callsign);

    /**
     * Get source callsign.
     *
     * @return: string containing the source callsign.
     */
    Callsign getSource();

    /**
     * Set destination callsign.
     *
     * @param callsign: string containing the destination callsign.
     */
    void setDestination(const Callsign& callsign);

    /**
     * Get destination callsign.
     *
     * @return: string containing the destination callsign.
     */
    Callsign getDestination();

    /**
     * Get stream type field.
     *
     * @return a copy of the frame's tream type field.
     */
    streamType_t getType();

    /**
     * Check whether the stream carries Codec 2 voice at 3200 bit/s, the only
     * payload played as voice: that is the Voice data type. Voice+Data
     * (Codec 2 at 1600 bit/s) and Data are not played. The reserved bits of
     * the TYPE field are ignored, as the M17 spec asks receivers to do: some
     * transmitters, such as the voice announcements of M17Gateway, leave
     * them at random values. An encrypted stream is not played either: no
     * decryption is supported, and its payload would be heard as noise.
     *
     * @return true if the stream payload is plain 3200 bit/s Codec 2 voice.
     */
    bool isVoiceStream() const;

    /**
     * Check the encryption type in the TYPE field. The META field of an
     * encrypted stream holds cryptographic data instead of a META type, and
     * a packet with an encryption type set is to be discarded (M17 spec).
     *
     * @return true if the encryption type is not "none".
     */
    bool isEncrypted() const;

    /**
     * Set stream type field.
     *
     * @param type: stream type field to be written.
     */
    void setType(streamType_t type);

    /**
     * Get metadata field.
     *
     * @return a reference to frame's metadata field, allowing for both read and
     * write access.
     */
    meta_t& metadata();

    /**
     * Compute a new CRC over the frame content and update the corresponding
     * field.
     */
    void updateCrc();

    /**
     * Check if frame data is valid that is, if the CRC computed over the LSF
     * fields matches the one carried by the LSF itself.
     *
     * @return true if CRC of LSF data matches the one stored in the LSF itself,
     * false otherwise.
     */
    bool valid() const;

    /**
     * Get underlying data.
     *
     * @return a pointer to const uint8_t allowing direct access to LSF data.
     */
    const uint8_t *getData();

    /**
     * Generate one of the six possible LSF chunks for embedding in data frame's
     * LICH field. Output is the Golay (24,12) encoded LSF chunk.
     *
     * @param segment: LSF chunk to be filled
     * @param segmentNum: segment number, between 0 and 5.
     */
    void generateLichSegment(lich_t &segment, const uint8_t segmentNum);

    /**
     * @brief Set the GNSS data for the LSF's meta feature. This method not only
     * handles converting the datatypes, but it also handles the byte swapping
     * necessary since M17 is big endian but the runtime is little endian.
     *
     * @param position
     * @param stationType
     */
    void setGnssData(const gps_t *position, const GNSSStationType stationType);

    /**
     * Set a GNSS position without altitude and velocity in the LSF's meta
     * field, e.g. one taken from a Maidenhead locator. The position is marked
     * with the largest radius of uncertainty.
     *
     * @param lat: latitude, micro degrees, positive north.
     * @param lon: longitude, micro degrees, positive east.
     * @param stationType: type of station sending the position.
     */
    void setGnssPosition(const int32_t lat, const int32_t lon,
                         const GNSSStationType stationType);

    /**
     * Get the GNSS position carried in the LSF's meta field.
     *
     * @param lat: latitude, micro degrees, positive north.
     * @param lon: longitude, micro degrees, positive east.
     * @return true if the meta field holds a valid, unencrypted position.
     */
    bool getGnssPosition(int32_t &lat, int32_t &lon) const;

private:

    /**
     * Set the stream type for GNSS meta data and encode latitude and
     * longitude.
     *
     * @param lat: latitude, micro degrees.
     * @param lon: longitude, micro degrees.
     */
    void setGnssCoords(const int32_t lat, const int32_t lon);

    static constexpr uint8_t GNSS_RADIUS_MAX = 7; ///< Radius code, > 128 m

    struct __attribute__((packed))
    {
        call_t       dst;    ///< Destination callsign
        call_t       src;    ///< Source callsign
        streamType_t type;   ///< Stream type information
        meta_t       meta;   ///< Metadata
        uint16_t     crc;    ///< CRC
    }
    data;                    ///< Frame data.

    // Frame decoder class needs to access raw frame data
    friend class FrameDecoder;
};

}      // namespace M17

#endif // LINKSETUPFRAME_H
