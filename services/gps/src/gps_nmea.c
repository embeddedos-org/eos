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

    /* Each coordinate needs its hemisphere: an empty or unknown N/S or
     * E/W field is not a position, and must not default to N or E. */
    if (tokens[3][0] == '\0' || tokens[5][0] == '\0' ||
        (strcmp(tokens[4], "N") != 0 && strcmp(tokens[4], "S") != 0) ||
        (strcmp(tokens[6], "E") != 0 && strcmp(tokens[6], "W") != 0)) {
        data->fix_valid = false;
        return 0;
    }
    
    /* Parse Latitude DDMM.MMMM / Longitude DDDMM.MMMM. Both fields
     * must be in range (raw latitude 0..9000, longitude 0..18000,
     * minutes < 60, NaN rejected) before either is stored, so an
     * out-of-range field such as 9500.0000 or 1e20 is not a fix and
     * never reaches a float-to-int conversion. Same shared helper
     * as the GPGGA parser, so the two range checks cannot diverge. */
    double latitude = 0.0;
    double longitude = 0.0;
    if (!eos_gps_coord_from_nmea(atof(tokens[3]), 9000.0, &latitude) ||
        !eos_gps_coord_from_nmea(atof(tokens[5]), 18000.0, &longitude)) {
        data->fix_valid = false;
        return 0;
    }
    data->latitude = (strcmp(tokens[4], "S") == 0) ? -latitude : latitude;
    data->longitude = (strcmp(tokens[6], "W") == 0) ? -longitude : longitude;
    
    data->speed_knots = (tokens[7][0] != '\0') ? (float)atof(tokens[7]) : 0.0f;
    data->fix_valid = true;
    return 0;
}

#endif /* EOS_ENABLE_GPS */