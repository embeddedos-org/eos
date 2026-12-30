// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

/**
 * @file gps_nmea.h
 * @brief EoS GPS Service — NMEA 0183 sentence parsing
 *
 * Provides parsing of NMEA RMC sentences into a
 * structured position/velocity fix usable by higher-level location
 * services.
 *
 * The shared eos_gps_data_t contract lives in include/eos/gps_data.h;
 * this header declares only the service-tier parser. The driver-tier
 * header drivers/include/eos/gps_nmea.h declares eos_gps_parse_gga
 * against the same struct, so a translation unit may include both
 * headers.
 */

#ifndef EOS_GPS_NMEA_H
#define EOS_GPS_NMEA_H

#include <eos/eos_config.h>
#include <eos/gps_data.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Parse an NMEA RMC sentence from any talker ($GPRMC, $GNRMC, $GLRMC, ...).
 *
 * The checksum is mandatory and is verified before any field is used; see
 * eos_nmea_frame() in eos/nmea0183.h. On a non-zero return @p data is left
 * untouched, including a fix_valid set by an earlier sentence.
 *
 * @param nmea NUL-terminated NMEA sentence, e.g.
 *             "$GPRMC,092750.000,A,3746.4949,N,12225.1644,W,0.00,0.00,270526,,,A*76"
 * @param data Output struct populated on success.
 * @return 0 on success (data->fix_valid indicates whether the fix is valid),
 *         -1 on invalid arguments or sentence type, -2 if the sentence has
 *         too few fields to parse, -3 if the checksum is missing or wrong, or
 *         the sentence is longer than 127 characters between '$' and '*'.
 */
int eos_gps_parse_gprmc(const char *nmea, eos_gps_data_t *data);

#ifdef __cplusplus
}
#endif

#endif /* EOS_GPS_NMEA_H */
