// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file gps_nmea.h
 * @brief EoS GPS Service — NMEA 0183 sentence parsing
 *
 * Provides parsing of standard NMEA GPRMC and GPGGA sentences into a
 * structured position/velocity fix usable by higher-level location
 * services.
 *
 * This is the single definition of eos_gps_data_t. The driver header
 * drivers/include/eos/gps_nmea.h forwards here, so a translation unit
 * may include both headers.
 */

#ifndef EOS_GPS_NMEA_H
#define EOS_GPS_NMEA_H

#include <stdbool.h>
#include <eos/eos_config.h>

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
 * Parse a standard NMEA $GPRMC sentence.
 *
 * @param nmea NUL-terminated NMEA sentence, e.g.
 *             "$GPRMC,092750.000,A,3746.4949,N,12225.1644,W,0.00,0.00,270526,,,A*7B"
 * @param data Output struct populated on success.
 * @return 0 on success (data->fix_valid indicates whether the fix is valid),
 *         -1 on invalid arguments or sentence type, -2 if the sentence has
 *         too few fields to parse.
 */
int eos_gps_parse_gprmc(const char *nmea, eos_gps_data_t *data);

/**
 * Parse a standard NMEA $GPGGA sentence.
 *
 * @param nmea NUL-terminated NMEA sentence, e.g.
 *             "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47"
 * @param data Output struct populated on success.
 * @return 0 on success (data->fix_valid indicates whether the fix is valid),
 *         -1 on invalid arguments, -2 if the sentence is not GPGGA,
 *         -3 if the sentence has too few fields to parse.
 *
 * @note GPGGA carries no speed, so data->speed_knots is set to 0.0f.
 *       GPGGA's UTC time field is not kept: the unified struct has no
 *       timestamp member (the former drivers-only timestamp[16] is
 *       dropped; the fix quality maps to data->fix_valid and the
 *       satellite count to data->satellites).
 */
int eos_gps_parse_gga(const char *nmea, eos_gps_data_t *data);

#ifdef __cplusplus
}
#endif

#endif /* EOS_GPS_NMEA_H */
