// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project

/*
 * GPS NMEA unification test (PR-EOS-9 remainder).
 *
 * Including both public GPS headers — services/gps/include/eos/gps_nmea.h
 * and drivers/include/eos/gps_nmea.h — used to be a redefinition error:
 * each defined its own incompatible eos_gps_data_t. The single
 * definition now lives in include/eos/gps_data.h, which both headers
 * include downward, so this translation unit includes both and drives
 * eos_gps_parse_gga and eos_gps_parse_gprmc through the same struct.
 */

#include <stdio.h>
#include <math.h>
#include <assert.h>
#include <stdbool.h>
#include <string.h>
#include "eos/gps_nmea.h"
#include "../drivers/include/eos/gps_nmea.h"
#include "eos/nmea0183.h"

/* Copy "$...*" and append the checksum computed here, independently of the
 * code under test, so a test about one field has a sentence that is otherwise
 * intact. */
static const char *seal(const char *text) {
    static char out[256];
    unsigned sum = 0;
    size_t n = strlen(text);
    assert(n + 3 < sizeof(out) && text[0] == '$' && text[n - 1] == '*');
    for (size_t i = 1; i < n - 1; i++) sum ^= (unsigned char)text[i];
    snprintf(out, sizeof(out), "%s%02X", text, sum);
    return out;
}

static void test_gga_valid_fix(void) {
    const char *nmea =
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47";
    eos_gps_data_t data = {0};

    assert(eos_gps_parse_gga(nmea, &data) == 0);
    assert(data.fix_valid);
    assert(fabs(data.latitude - 48.1173) < 0.01);
    assert(fabs(data.longitude - 11.5167) < 0.01);
    assert(fabs(data.altitude - 545.4f) < 0.01f);
    assert(data.satellites == 8);
    assert(data.speed_knots == 0.0f);
    printf("[PASS] gps gga valid fix\n");
}

static void test_gga_invalid_fix(void) {
    const char *nmea =
        "$GPGGA,123519,4807.038,N,01131.000,E,0,00,0.9,545.4,M,46.9,M,,*4E";
    eos_gps_data_t data = {0};

    assert(eos_gps_parse_gga(nmea, &data) == 0);
    assert(!data.fix_valid);
    assert(data.satellites == 0);
    printf("[PASS] gps gga invalid fix\n");
}

static void test_gga_rejects_wrong_sentence(void) {
    eos_gps_data_t data = {0};
    assert(eos_gps_parse_gga("$GPRMC,092750.000,A,3746.4949,N", &data) == -2);
    printf("[PASS] gps gga rejects non-GPGGA sentence\n");
}

static void test_gga_rejects_null_args(void) {
    eos_gps_data_t data = {0};
    assert(eos_gps_parse_gga(NULL, &data) == -1);
    assert(eos_gps_parse_gga("$GPGGA,123519,4807.038,N", NULL) == -1);
    printf("[PASS] gps gga rejects null args\n");
}

static void test_gga_rejects_short_sentence(void) {
    eos_gps_data_t data = {0};
    assert(eos_gps_parse_gga(seal("$GPGGA,123519,4807.038,N*"), &data) == -3);
    printf("[PASS] gps gga rejects short sentence\n");
}

static void test_both_parsers_share_one_struct(void) {
    /* One eos_gps_data_t serves both sentences: GPRMC fills speed,
     * GPGGA fills satellites/altitude. If the headers still defined
     * two types this would not compile. */
    const char *rmc =
        "$GPRMC,092750.000,A,3746.4949,N,12225.1644,W,0.00,0.00,270526,,,A*76";
    const char *gga =
        "$GPGGA,123519,3746.4949,N,12225.1644,W,1,08,0.9,545.4,M,46.9,M,,*50";
    eos_gps_data_t data = {0};

    assert(eos_gps_parse_gprmc(rmc, &data) == 0);
    assert(data.fix_valid);
    assert(fabs(data.latitude - 37.7749) < 0.01);
    assert(fabs(data.longitude - (-122.4194)) < 0.01);

    assert(eos_gps_parse_gga(gga, &data) == 0);
    assert(data.fix_valid);
    assert(data.satellites == 8);
    assert(fabs(data.altitude - 545.4f) < 0.01f);
    printf("[PASS] gps gga and gprmc share one struct\n");
}

static void test_gga_rejects_out_of_range_coordinates(void) {
    /* 95 deg latitude, 181 deg longitude, minutes >= 60, NaN, and a
     * value whose degree part does not fit in an int (converting it
     * was undefined behaviour) are not a fix, whatever the quality
     * field says. Missing coordinates with a valid quality are not
     * a fix either, and quality 6 (estimated/dead-reckoning) is not
     * a fix. */
    const char *bad[] = {
        "$GPGGA,123519,9500.0000,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*",
        "$GPGGA,123519,4807.038,N,18100.0000,E,1,08,0.9,545.4,M,46.9,M,,*",
        "$GPGGA,123519,4860.000,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*",
        "$GPGGA,123519,4807.038,N,01160.000,E,1,08,0.9,545.4,M,46.9,M,,*",
        "$GPGGA,123519,1e20,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*",
        "$GPGGA,123519,4807.038,N,1e20,E,1,08,0.9,545.4,M,46.9,M,,*",
        "$GPGGA,123519,nan,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*",
        "$GPGGA,123519,,N,,E,1,08,0.9,545.4,M,46.9,M,,*",
        "$GPGGA,123519,4807.038,N,01131.000,E,6,08,0.9,545.4,M,46.9,M,,*",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        eos_gps_data_t data = {0};
        data.latitude = 12.5;
        data.longitude = -34.5;
        assert(eos_gps_parse_gga(seal(bad[i]), &data) == 0);
        assert(!data.fix_valid);
        if (i < 8) {
            /* Rejected coordinates never overwrite the stored ones. */
            assert(data.latitude == 12.5);
            assert(data.longitude == -34.5);
        }
    }
    printf("[PASS] gps gga rejects out-of-range coordinates\n");
}

static void test_gprmc_rejects_out_of_range_coordinates(void) {
    /* Same shared range helper as GPGGA: 95 deg latitude, 181 deg
     * longitude, minutes >= 60, and 1e20 are not an active fix. */
    const char *bad[] = {
        "$GPRMC,092750.000,A,9500.0000,N,12225.1644,W,0.00*",
        "$GPRMC,092750.000,A,3746.4949,N,18100.0000,W,0.00*",
        "$GPRMC,092750.000,A,3760.0000,N,12225.1644,W,0.00*",
        "$GPRMC,092750.000,A,1e20,N,12225.1644,W,0.00*",
        "$GPRMC,092750.000,A,nan,N,12225.1644,W,0.00*",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        eos_gps_data_t data = {0};
        assert(eos_gps_parse_gprmc(seal(bad[i]), &data) == 0);
        assert(!data.fix_valid);
    }
    printf("[PASS] gps gprmc rejects out-of-range coordinates\n");
}

/* Every field, one by one: memcmp would also compare padding bytes. */
static bool same_data(const eos_gps_data_t *a, const eos_gps_data_t *b) {
    return a->latitude == b->latitude && a->longitude == b->longitude &&
           a->altitude == b->altitude && a->speed_knots == b->speed_knots &&
           a->satellites == b->satellites && a->fix_valid == b->fix_valid;
}

static void test_checksum_is_verified(void) {
    /* The good sentences are the ones in the two headers. Each damaged copy
     * would still give an in-range position if the checksum were ignored. */
    const char *gga_bad[] = {
        /* one latitude digit changed: 48 deg becomes 49 deg */
        "$GPGGA,123519,4907.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47",
        /* checksum itself wrong, not hex, one digit, absent, cut before '*' */
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*46",
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*G7",
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*4",
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*",
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,",
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4\r\n",
        /* something other than a line end after the checksum */
        "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*470",
    };
    const char *rmc_bad[] = {
        "$GPRMC,092750.000,A,3846.4949,N,12225.1644,W,0.00,0.00,270526,,,A*76",
        "$GPRMC,092750.000,A,3746.4949,N,12225.1644,W,0.00,0.00,270526,,,A*7B",
        "$GPRMC,092750.000,A,3746.4949,N,12225.1644,W,0.00,0.00,270526,,,A",
    };
    const eos_gps_data_t before = { 12.5, -34.5, 7.0f, 3.0f, 4, true };
    eos_gps_data_t data;

    for (size_t i = 0; i < sizeof(gga_bad) / sizeof(gga_bad[0]); i++) {
        data = before;
        assert(eos_gps_parse_gga(gga_bad[i], &data) == -4);
        assert(same_data(&data, &before));
    }
    for (size_t i = 0; i < sizeof(rmc_bad) / sizeof(rmc_bad[0]); i++) {
        data = before;
        assert(eos_gps_parse_gprmc(rmc_bad[i], &data) == -3);
        assert(same_data(&data, &before));
    }

    /* A line cut off before its '*' must not borrow the next line's, even
     * when the checksum over both happens to match. */
    data = before;
    assert(eos_gps_parse_gga(
        seal("$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,5\r\n45.4,M,,M,,*"),
        &data) == -4);
    assert(same_data(&data, &before));

    /* Line endings, and lower-case hex digits, are not damage. */
    data = before;
    assert(eos_gps_parse_gga(
        "$GPGGA,123519,4807.038,N,01131.000,E,0,00,0.9,545.4,M,46.9,M,,*4e\r\n",
        &data) == 0);
    assert(!data.fix_valid && data.satellites == 0);
    printf("[PASS] gps checksum is verified\n");
}

static void test_any_talker_is_accepted(void) {
    const char *talkers[] = { "GP", "GN", "GL", "GA", "GB" };
    char text[128];
    eos_gps_data_t data;

    for (size_t i = 0; i < sizeof(talkers) / sizeof(talkers[0]); i++) {
        data = (eos_gps_data_t){0};
        snprintf(text, sizeof(text),
                 "$%sGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*",
                 talkers[i]);
        assert(eos_gps_parse_gga(seal(text), &data) == 0);
        assert(data.fix_valid && fabs(data.latitude - 48.1173) < 0.01);

        data = (eos_gps_data_t){0};
        snprintf(text, sizeof(text),
                 "$%sRMC,092750.000,A,3746.4949,N,12225.1644,W,0.00,0.00,270526,,,A*",
                 talkers[i]);
        assert(eos_gps_parse_gprmc(seal(text), &data) == 0);
        assert(data.fix_valid && fabs(data.latitude - 37.7749) < 0.01);
    }

    /* Other sentences, a proprietary one, and a longer address that only
     * begins like GGA are "not this sentence", not damage. */
    const char *other[] = {
        "$GPGSV,3,1,11,03,03,111,00*", "$PXGGA,1,2,3,4,5,6,7,8,9*",
        "$GPGGAX,1,2,3,4,5,6,7,8,9*", "$gpGGA,1,2,3,4,5,6,7,8,9*",
    };
    for (size_t i = 0; i < sizeof(other) / sizeof(other[0]); i++) {
        assert(eos_gps_parse_gga(seal(other[i]), &data) == -2);
        assert(eos_gps_parse_gprmc(seal(other[i]), &data) == -1);
    }
    const char *cut[] = { "", "$", "$G", "$GN", "$GNGG", "$GNGGA" };
    for (size_t i = 0; i < sizeof(cut) / sizeof(cut[0]); i++) {
        assert(eos_gps_parse_gga(cut[i], &data) == -2);
    }
    printf("[PASS] gps any talker is accepted\n");
}

static void test_frame_copies_the_body(void) {
    /* The example in nmea0183.h. */
    char body[12];
    const char *s = "$GNGGA,12345*55\r\n";

    /* "GNGGA,12345" is 11 characters: 12 bytes hold it, 11 do not. */
    assert(eos_nmea_frame(s, "GGA", body, sizeof(body)) == EOS_NMEA_OK);
    assert(strcmp(body, "GNGGA,12345") == 0);
    assert(eos_nmea_frame(s, "GGA", body, sizeof(body) - 1) ==
           EOS_NMEA_BAD_FRAME);
    assert(eos_nmea_frame(s, "RMC", body, sizeof(body)) ==
           EOS_NMEA_OTHER_SENTENCE);

    /* Too long for the parser's buffer: refused whole, not truncated. */
    char text[200] = "$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,";
    size_t n = strlen(text);
    memset(text + n, '0', 140 - n);
    text[140] = '*';
    text[141] = '\0';
    eos_gps_data_t data = {0};
    assert(eos_gps_parse_gga(seal(text), &data) == -4);
    printf("[PASS] nmea frame copies the body\n");
}

int main(void) {
    test_gga_valid_fix();
    test_gga_invalid_fix();
    test_gga_rejects_wrong_sentence();
    test_gga_rejects_null_args();
    test_gga_rejects_short_sentence();
    test_both_parsers_share_one_struct();
    test_gga_rejects_out_of_range_coordinates();
    test_gprmc_rejects_out_of_range_coordinates();
    test_checksum_is_verified();
    test_any_talker_is_accepted();
    test_frame_copies_the_body();
    printf("All GPS NMEA unification tests passed.\n");
    return 0;
}
