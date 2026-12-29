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
 * @param raw     Unsigned numeric coordinate field.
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

/**
 * Parse one unsigned decimal NMEA coordinate token. Require digits on
 * both sides of an optional decimal point and consume the whole field.
 * The hemisphere is separate. Zero is a valid coordinate.
 *
 * @param field   NUL-terminated latitude or longitude token.
 * @param max_raw 9000.0 for latitude, 18000.0 for longitude.
 * @param degrees Unsigned decimal degrees, unchanged on failure.
 * @return true for a complete coordinate in range.
 */
static inline bool eos_gps_parse_coord(const char *field, double max_raw,
                                       double *degrees) {
    if (!field || !degrees || *field < '0' || *field > '9') return false;

    double raw = 0.0;
    do {
        raw = raw * 10.0 + (*field++ - '0');
        if (raw > max_raw) return false;
    } while (*field >= '0' && *field <= '9');

    if (*field == '.') {
        ++field;
        if (*field < '0' || *field > '9') return false;
        double place = 0.1;
        do {
            /* Do not let a tiny fraction round back to 90 or 180 degrees. */
            if (raw == max_raw && *field != '0') return false;
            raw += (*field++ - '0') * place;
            place *= 0.1;
        } while (*field >= '0' && *field <= '9');
    }
    return *field == '\0' && eos_gps_coord_from_nmea(raw, max_raw, degrees);
}

#ifdef __cplusplus
}
#endif

#endif /* EOS_GPS_DATA_H */
