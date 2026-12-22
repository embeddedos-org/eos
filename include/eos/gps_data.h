// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file gps_data.h
 * @brief EoS GPS data contract shared by the driver and service tiers.
 *
 * This header is the single definition of eos_gps_data_t (PR-EOS-9).
 * It lives in the top-level include/eos/ tree so both
 * drivers/include/eos/gps_nmea.h (eos_gps_parse_gga) and
 * services/gps/include/eos/gps_nmea.h (eos_gps_parse_gprmc) include
 * it downward; neither tier includes into the other.
 */

#ifndef EOS_GPS_DATA_H
#define EOS_GPS_DATA_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    double latitude;
    double longitude;
    float altitude;
    float speed_knots;
    int satellites;
    bool fix_valid;
} eos_gps_data_t;

/**
 * Convert a raw NMEA coordinate field to decimal degrees.
 *
 * Latitude fields are DDMM.MMMM (raw range 0..9000) and longitude
 * fields DDDMM.MMMM (raw range 0..18000); @p max_raw is the matching
 * bound. The minutes part must be < 60, so e.g. 4860.0000 is not a
 * coordinate. Out-of-range values -- including NaN and magnitudes
 * whose degree part would not fit in an int, such as 1e20 -- are
 * rejected before any float-to-int conversion, so the conversion is
 * always defined. Both NMEA parsers use this one helper so their
 * range checks cannot diverge.
 *
 * @param raw     Parsed coordinate field (atof of the NMEA token).
 * @param max_raw 9000.0 for latitude, 18000.0 for longitude.
 * @param degrees Output decimal degrees (unsigned; the caller applies
 *                the N/S or E/W hemisphere sign).
 * @return true if @p raw is a valid coordinate, false otherwise
 *         (@p degrees is then left untouched).
 */
static inline bool eos_gps_coord_from_nmea(double raw, double max_raw,
                                           double *degrees) {
    /* Written so NaN fails the test. */
    if (!(raw >= 0.0 && raw <= max_raw)) return false;
    int deg = (int)(raw / 100);
    double minutes = raw - (deg * 100);
    if (!(minutes >= 0.0 && minutes < 60.0)) return false;
    *degrees = deg + (minutes / 60.0);
    return true;
}

static inline int eos_gps_hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/**
 * Check the "*hh" checksum of an NMEA 0183 sentence.
 *
 * The checksum is the XOR of every character between the leading '$'
 * and the '*', written as two hex digits; only a line terminator may
 * follow it. A sentence that carries no '*' has no checksum to check
 * and passes, so sources that omit it keep working; one that carries
 * a checksum must match it, so a sentence corrupted on the wire is not
 * taken as a fix. Both NMEA parsers use this one helper.
 *
 * @param s Sentence starting with '$'.
 * @return true if there is no checksum or it matches, false otherwise.
 */
static inline bool eos_gps_nmea_checksum_ok(const char *s) {
    unsigned char sum = 0;
    const char *p = s + 1;              /* after '$' */
    while (*p && *p != '*') sum ^= (unsigned char)*p++;
    if (*p != '*') return true;         /* no checksum carried */
    int hi = eos_gps_hex_nibble(p[1]);
    int lo = (hi < 0) ? -1 : eos_gps_hex_nibble(p[2]);
    if (lo < 0) return false;
    if (p[3] != '\0' && p[3] != '\r' && p[3] != '\n') return false;
    return sum == (unsigned char)((hi << 4) | lo);
}

#ifdef __cplusplus
}
#endif

#endif /* EOS_GPS_DATA_H */
