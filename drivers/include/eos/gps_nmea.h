// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/**
 * @file gps_nmea.h
 * @brief EoS GPS driver -- NMEA 0183 GPGGA sentence parsing.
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
 * Parse a standard NMEA $GPGGA sentence.
 *
 * @param nmea NUL-terminated NMEA sentence, e.g.
 *             "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47"
 * @param data Output struct populated on success.
 * @return 0 on success (data->fix_valid indicates whether the fix is
 *         valid: fix quality 1..5 with in-range coordinates),
 *         -1 on invalid arguments, -2 if the sentence is not GPGGA,
 *         -3 if the sentence has too few fields to parse, -4 if it
 *         carries a "*hh" checksum that does not match (data is then
 *         left untouched).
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

#endif /* EOS_DRIVERS_GPS_NMEA_H */
