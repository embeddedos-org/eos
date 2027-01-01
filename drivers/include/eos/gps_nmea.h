// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file gps_nmea.h
 * @brief EoS GPS driver -- NMEA 0183 GGA sentence parsing.
 *
 * The shared eos_gps_data_t contract lives in include/eos/gps_data.h;
 * this header declares only the driver-tier parser. The service-tier
 * header services/gps/include/eos/gps_nmea.h declares
 * eos_gps_parse_gprmc against the same struct, so a translation unit
 * may include both headers.
 */

#ifndef EOS_DRIVERS_GPS_NMEA_H
#define EOS_DRIVERS_GPS_NMEA_H

#include <eos/gps_data.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Parse an NMEA GGA sentence from any talker ($GPGGA, $GNGGA, $GLGGA, ...).
 *
 * The checksum is mandatory and is verified before any field is used; see
 * eos_nmea_frame() in eos/nmea0183.h. On a non-zero return @p data is left
 * untouched, including a fix_valid set by an earlier sentence.
 *
 * @param nmea NUL-terminated NMEA sentence, e.g.
 *             "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47"
 * @param data Output struct populated on success.
 * @return 0 on success (data->fix_valid indicates whether the fix is
 *         valid: fix quality 1..5 with in-range coordinates),
 *         -1 on invalid arguments, -2 if the sentence is not GGA,
 *         -3 if the sentence has too few fields to parse,
 *         -4 if the checksum is missing or wrong, or the sentence is
 *         longer than 127 characters between '$' and '*'.
 *
 * @note GGA carries no speed, so data->speed_knots is set to 0.0f.
 *       GGA's UTC time field is not kept: the unified struct has no
 *       timestamp member (the former drivers-only timestamp[16] is
 *       dropped; the fix quality maps to data->fix_valid and the
 *       satellite count to data->satellites).
 */
int eos_gps_parse_gga(const char *nmea, eos_gps_data_t *data);

#ifdef __cplusplus
}
#endif

#endif /* EOS_DRIVERS_GPS_NMEA_H */
