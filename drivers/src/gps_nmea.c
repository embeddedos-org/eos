#include <eos/gps_nmea.h>
#include <stdlib.h>
#include <string.h>

#define NMEA_SENTENCE_MAX 128   /* longest sentence copied for parsing */
#define GGA_MAX_FIELDS    20
#define GGA_MIN_FIELDS    10    /* through the altitude field */

/* $GPGGA field positions (field 0 is the "$GPGGA" tag). */
enum {
    GGA_LAT      = 2,
    GGA_LAT_HEMI = 3,
    GGA_LON      = 4,
    GGA_LON_HEMI = 5,
    GGA_QUALITY  = 6,
    GGA_SATS     = 7,
    GGA_ALTITUDE = 9,
};

/* Raw DDMM.MMMM / DDDMM.MMMM upper bounds for eos_gps_coord_from_nmea(). */
#define NMEA_LAT_RAW_MAX  9000.0
#define NMEA_LON_RAW_MAX 18000.0

/* Fix qualities 1 (GPS) through 5 (float RTK) are a fix; 0 is invalid
 * and 6 (estimated / dead reckoning) and above are not. */
#define GGA_QUALITY_FIX_MIN 1
#define GGA_QUALITY_FIX_MAX 5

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

// Parse standard GPGGA NMEA sentence
int eos_gps_parse_gga(const char *nmea, eos_gps_data_t *out_data) {
    if (!nmea || !out_data) return -1;
    if (strncmp(nmea, "$GPGGA", 6) != 0) return -2; // Not a GPGGA sentence

    char buf[NMEA_SENTENCE_MAX];
    strncpy(buf, nmea, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';

    char *tokens[GGA_MAX_FIELDS];
    if (split_nmea_fields(buf, tokens, GGA_MAX_FIELDS) < GGA_MIN_FIELDS)
        return -3; // Incomplete NMEA sentence

    /* Coordinates: both fields must be present and in range (raw
     * latitude 0..9000, longitude 0..18000, minutes < 60, NaN
     * rejected) before either is stored, so an out-of-range field
     * such as 9500.0000 or 1e20 is not a fix and never reaches a
     * float-to-int conversion. Same shared helper as the GPRMC
     * parser, so the two range checks cannot diverge. */
    double latitude = 0.0;
    double longitude = 0.0;
    bool coords_valid =
        tokens[GGA_LAT][0] != '\0' && tokens[GGA_LON][0] != '\0' &&
        eos_gps_coord_from_nmea(atof(tokens[GGA_LAT]), NMEA_LAT_RAW_MAX, &latitude) &&
        eos_gps_coord_from_nmea(atof(tokens[GGA_LON]), NMEA_LON_RAW_MAX, &longitude);
    if (coords_valid) {
        out_data->latitude =
            (strcmp(tokens[GGA_LAT_HEMI], "S") == 0) ? -latitude : latitude;
        out_data->longitude =
            (strcmp(tokens[GGA_LON_HEMI], "W") == 0) ? -longitude : longitude;
    }

    /* A valid quality with missing or out-of-range coordinates is not
     * a fix either. */
    int fix_quality = atoi(tokens[GGA_QUALITY]);
    out_data->fix_valid = coords_valid &&
                          fix_quality >= GGA_QUALITY_FIX_MIN &&
                          fix_quality <= GGA_QUALITY_FIX_MAX;

    out_data->satellites = atoi(tokens[GGA_SATS]);
    out_data->altitude = atof(tokens[GGA_ALTITUDE]);

    // GPGGA carries no speed.
    out_data->speed_knots = 0.0f;

    return 0;
}
