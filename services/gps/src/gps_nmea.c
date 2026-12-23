// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// ISO/IEC 25000 | ISO/IEC/IEEE 15288:2023

#include <eos/gps_nmea.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#if EOS_ENABLE_GPS

#define NMEA_SENTENCE_MAX 128   /* longest sentence copied for parsing */
#define RMC_MAX_FIELDS    15
#define RMC_MIN_FIELDS    8     /* through the speed field */

/* $GPRMC field positions (field 0 is the "$GPRMC" tag). */
enum {
    RMC_STATUS   = 2,
    RMC_LAT      = 3,
    RMC_LAT_HEMI = 4,
    RMC_LON      = 5,
    RMC_LON_HEMI = 6,
    RMC_SPEED    = 7,
};

/* Raw DDMM.MMMM / DDDMM.MMMM upper bounds for eos_gps_coord_from_nmea(). */
#define NMEA_LAT_RAW_MAX  9000.0
#define NMEA_LON_RAW_MAX 18000.0

/* Split buf in place on commas, preserving empty fields, and store up
 * to max_fields field pointers. strtok() would collapse consecutive
 * delimiters, which shifts field indices when any NMEA field is empty --
 * a normal condition during a no-fix state. Returns the field count. */
static int split_nmea_fields(char *buf, char **fields, int max_fields) {
    int count = 0;
    char *p = buf;
    while (p && count < max_fields) {
        fields[count++] = p;
        char *comma = strchr(p, ',');
        if (comma) {
            *comma = '\0';
            p = comma + 1;
        } else {
            break;
        }
    }
    return count;
}

/* Parse standard NMEA $GPRMC sentence */
int eos_gps_parse_gprmc(const char *nmea, eos_gps_data_t *data) {
    if (!nmea || !data) return -1;
    if (strncmp(nmea, "$GPRMC", 6) != 0) return -1;
    
    char buf[NMEA_SENTENCE_MAX];
    strncpy(buf, nmea, sizeof(buf)-1);
    buf[sizeof(buf)-1] = '\0';
    
    char *tokens[RMC_MAX_FIELDS];
    if (split_nmea_fields(buf, tokens, RMC_MAX_FIELDS) < RMC_MIN_FIELDS)
        return -2;
    
    /* Check status (A=Active, V=Void) */
    if (strcmp(tokens[RMC_STATUS], "A") != 0) {
        data->fix_valid = false;
        return 0;
    }

    if (tokens[RMC_LAT][0] == '\0' || tokens[RMC_LON][0] == '\0') {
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
    if (!eos_gps_coord_from_nmea(atof(tokens[RMC_LAT]), NMEA_LAT_RAW_MAX, &latitude) ||
        !eos_gps_coord_from_nmea(atof(tokens[RMC_LON]), NMEA_LON_RAW_MAX, &longitude)) {
        data->fix_valid = false;
        return 0;
    }
    data->latitude = (strcmp(tokens[RMC_LAT_HEMI], "S") == 0) ? -latitude : latitude;
    data->longitude = (strcmp(tokens[RMC_LON_HEMI], "W") == 0) ? -longitude : longitude;
    
    data->speed_knots = (tokens[RMC_SPEED][0] != '\0')
                            ? (float)atof(tokens[RMC_SPEED]) : 0.0f;
    data->fix_valid = true;
    return 0;
}

#endif /* EOS_ENABLE_GPS */