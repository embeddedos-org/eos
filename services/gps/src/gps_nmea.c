// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <eos/gps_nmea.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#if EOS_ENABLE_GPS

/* Parse standard NMEA $GPRMC sentence */
int eos_gps_parse_gprmc(const char *nmea, eos_gps_data_t *data) {
    if (!nmea || !data) return -1;
    if (strncmp(nmea, "$GPRMC", 6) != 0) return -1;
    
    char buf[128];
    strncpy(buf, nmea, sizeof(buf)-1);
    buf[sizeof(buf)-1] = '\0';
    
    char *tokens[15];
    int tok_cnt = 0;
    char *p = buf;
    while (p && tok_cnt < 15) {
        tokens[tok_cnt++] = p;
        char *comma = strchr(p, ',');
        if (comma) {
            *comma = '\0';
            p = comma + 1;
        } else {
            break;
        }
    }
    
    if (tok_cnt < 8) return -2;
    
    /* Check status (A=Active, V=Void) */
    if (strcmp(tokens[2], "A") != 0) {
        data->fix_valid = false;
        return 0;
    }

    if (tokens[3][0] == '\0' || tokens[5][0] == '\0') {
        data->fix_valid = false;
        return 0;
    }
    
    /* Parse Latitude: DDMM.MMMM */
    double raw_lat = (tokens[3][0] != '\0') ? atof(tokens[3]) : 0.0;
    double raw_lon = (tokens[5][0] != '\0') ? atof(tokens[5]) : 0.0;

    /* Out-of-range (or NaN) fields are not a fix; also keeps the (int)
     * degree conversions below defined. Written so NaN fails the test. */
    if (!(raw_lat >= 0.0 && raw_lat <= 9000.0) ||
        !(raw_lon >= 0.0 && raw_lon <= 18000.0)) {
        data->fix_valid = false;
        return 0;
    }

    int lat_deg = (int)(raw_lat / 100);
    double lat_min = raw_lat - (lat_deg * 100);
    data->latitude = lat_deg + (lat_min / 60.0);
    if (strcmp(tokens[4], "S") == 0) data->latitude = -data->latitude;
    
    /* Parse Longitude: DDDMM.MMMM */
    int lon_deg = (int)(raw_lon / 100);
    double lon_min = raw_lon - (lon_deg * 100);
    data->longitude = lon_deg + (lon_min / 60.0);
    if (strcmp(tokens[6], "W") == 0) data->longitude = -data->longitude;
    
    data->speed_knots = (tokens[7][0] != '\0') ? (float)atof(tokens[7]) : 0.0f;
    data->fix_valid = true;
    return 0;
}

#endif /* EOS_ENABLE_GPS */