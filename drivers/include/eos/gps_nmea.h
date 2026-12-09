#ifndef EOS_DRIVERS_GPS_NMEA_H
#define EOS_DRIVERS_GPS_NMEA_H

/*
 * Compatibility shim: the GPS NMEA API lives in exactly one place,
 * services/gps/include/eos/gps_nmea.h, which defines eos_gps_data_t and
 * declares eos_gps_parse_gga / eos_gps_parse_gprmc. This header used to
 * define its own incompatible eos_gps_data_t (PR-EOS-9), so including
 * both headers was a redefinition error; it now forwards to the
 * canonical header. The include is relative to this file, so it
 * resolves regardless of -I order.
 */
#include "../../../services/gps/include/eos/gps_nmea.h"

#endif /* EOS_DRIVERS_GPS_NMEA_H */
