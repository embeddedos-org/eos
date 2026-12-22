#include <eos/gps_nmea.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Parse standard GPGGA NMEA sentence
int eos_gps_parse_gga(const char *nmea, eos_gps_data_t *out_data) {
    if (!nmea || !out_data) return -1;
    /* Any GNSS talker: GP (GPS), GN (multi-constellation, the default of
     * e.g. u-blox M8/M9 receivers), GL, GA, GB, ... */
    if (nmea[0] != '$' || nmea[1] != 'G' || nmea[2] < 'A' || nmea[2] > 'Z' ||
        strncmp(nmea + 3, "GGA", 3) != 0)
        return -2; // Not a GGA sentence

    char buf[128];
    strncpy(buf, nmea, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    /* Split on commas preserving empty fields.  strtok() collapses
     * consecutive delimiters, which shifts field indices when any NMEA
     * field is empty — a normal condition during a no-fix state. */
    char *tokens[20];
    int token_idx = 0;
    char *p = buf;
    while (p && token_idx < 20) {
        tokens[token_idx++] = p;
        char *comma = strchr(p, ',');
        if (comma) {
            *comma = '\0';
            p = comma + 1;
        } else {
            break;
        }
    }

    if (token_idx < 10) return -3; // Incomplete NMEA sentence

    /* Coordinates: both fields must be present and in range (raw
     * latitude 0..9000, longitude 0..18000, minutes < 60, NaN
     * rejected) before either is stored, so an out-of-range field
     * such as 9500.0000 or 1e20 is not a fix and never reaches a
     * float-to-int conversion. Same shared helper as the GPRMC
     * parser, so the two range checks cannot diverge. */
    double latitude = 0.0;
    double longitude = 0.0;
    bool coords_valid =
        tokens[2][0] != '\0' && tokens[4][0] != '\0' &&
        eos_gps_coord_from_nmea(atof(tokens[2]), 9000.0, &latitude) &&
        eos_gps_coord_from_nmea(atof(tokens[4]), 18000.0, &longitude);
    if (coords_valid) {
        out_data->latitude =
            (strcmp(tokens[3], "S") == 0) ? -latitude : latitude;
        out_data->longitude =
            (strcmp(tokens[5], "W") == 0) ? -longitude : longitude;
    }

    /* Fix Quality (0 = invalid, 1 = GPS fix, 2 = DGPS fix, 3 = PPS,
     * 4 = RTK, 5 = float RTK; 6 = estimated/dead-reckoning and above
     * are not a fix). A valid quality with missing or out-of-range
     * coordinates is not a fix either. */
    int fix_quality = atoi(tokens[6]);
    out_data->fix_valid =
        coords_valid && fix_quality >= 1 && fix_quality <= 5;

    // Number of satellites
    out_data->satellites = atoi(tokens[7]);

    // Altitude
    out_data->altitude = atof(tokens[9]);

    // GPGGA carries no speed.
    out_data->speed_knots = 0.0f;

    return 0;
}
